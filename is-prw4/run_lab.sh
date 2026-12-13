#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="$SCRIPT_DIR/tls-lab-06"

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR"
cd "$WORK_DIR"

DOMAIN="wikipedia.org"
BADSSL_HOST="wrong.host.badssl.com"
IFACE="$(route -n get "$DOMAIN" 2>/dev/null | awk '/interface:/{print $2; exit}')"
IFACE="${IFACE:-en0}"

echo "=== ENVIRONMENT ==="
date -u "+%Y-%m-%dT%H:%M:%SZ"
openssl version
tshark -v 2>/dev/null | head -n 1
curl --version | head -n 1
echo "Capture interface: $IFACE"

echo ""
echo "=== TASK 1: HTTPS / HTTP Redirect & Headers (curl) ==="
echo "--- 1a. https://$DOMAIN (initial response) ---"
curl -sS -I --http2 "https://$DOMAIN"
echo "--- 1b. https://$DOMAIN (final URL & negotiated HTTP/TLS info) ---"
FINAL_URL="$(curl -sS -L -o /dev/null -w '%{url_effective}' --http2 "https://$DOMAIN")"
HOST="$(python3 -c 'import urllib.parse, sys; print(urllib.parse.urlparse(sys.argv[1]).hostname)' "$FINAL_URL")"
curl -sS -L -o /dev/null --http2 \
    -w "final_url=%{url_effective}\nhttp_code=%{http_code}\nhttp_version=%{http_version}\nssl_verify_result=%{ssl_verify_result}\nremote_ip=%{remote_ip}\n" \
    "https://$DOMAIN"
echo "Resolved analysis host: $HOST"
echo "--- 1c. https://$HOST (headers on final host) ---"
curl -sS -I --http2 "https://$HOST"
echo "--- 1d. http://$DOMAIN (single hop, no follow) ---"
curl -sS -I "http://$DOMAIN"
echo "--- 1e. http://$DOMAIN (follow redirects) ---"
curl -sS -I -L --http2 "http://$DOMAIN" | grep -iE '^(HTTP/|location:|strict-transport-security:|alt-svc:)' || true

echo ""
echo "=== TASK 4: TLS via OpenSSL (s_client) ==="
openssl s_client -connect "$HOST:443" -servername "$HOST" \
    -verify_hostname "$HOST" -verify_return_error -alpn h2,http/1.1 </dev/null 2>&1

echo ""
echo "=== TASK 5: Export & Verify Certificates ==="
openssl s_client -connect "$HOST:443" -servername "$HOST" -showcerts </dev/null > showcerts.out 2>&1

python3 - <<'PY'
import re

with open("showcerts.out", "r", encoding="utf-8", errors="replace") as f:
    text = f.read()

certs = re.findall(
    r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----",
    text,
    flags=re.DOTALL,
)
if not certs:
    raise SystemExit("ERROR: no certificates found in showcerts.out")

with open("leaf.pem", "w", encoding="utf-8") as f:
    f.write(certs[0].strip() + "\n")

with open("intermediates.pem", "w", encoding="utf-8") as f:
    for c in certs[1:]:
        f.write(c.strip() + "\n")

print(f"Exported {len(certs)} certificates: 1 leaf.pem, {len(certs) - 1} in intermediates.pem")
PY

echo "--- 5a. Leaf certificate full text ---"
openssl x509 -in leaf.pem -text -noout
echo "--- 5b. Leaf SHA-256 fingerprint ---"
openssl x509 -in leaf.pem -noout -fingerprint -sha256
echo "--- 5c. Leaf checkhost ($HOST) ---"
openssl x509 -in leaf.pem -noout -checkhost "$HOST"
echo "--- 5d. Leaf checkhost ($DOMAIN) ---"
openssl x509 -in leaf.pem -noout -checkhost "$DOMAIN"

echo "--- 5e. Intermediates details ---"
python3 - <<'PY'
import re, subprocess

with open("intermediates.pem", "r", encoding="utf-8") as f:
    certs = re.findall(
        r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----",
        f.read(),
        flags=re.DOTALL,
    )
for idx, cert in enumerate(certs, 1):
    print(f"=== Intermediate #{idx} ===")
    p = subprocess.run(
        ["openssl", "x509", "-text", "-noout"],
        input=cert.encode(),
        capture_output=True,
        check=True,
    )
    print(p.stdout.decode())
PY

echo "--- 5f. Verify chain with valid hostname ($HOST) ---"
openssl verify -purpose sslserver -verify_hostname "$HOST" -untrusted intermediates.pem leaf.pem
echo "--- 5g. Verify chain with invalid hostname (invalid.example) ---"
openssl verify -purpose sslserver -verify_hostname invalid.example -untrusted intermediates.pem leaf.pem || true
echo "--- 5h. Verify chain with -show_chain (to identify local trust anchor) ---"
openssl verify -purpose sslserver -show_chain -verify_hostname "$HOST" -untrusted intermediates.pem leaf.pem

echo ""
echo "=== TASK 6: TLS Versions (1.0 / 1.1 / 1.2 / 1.3) ==="
for flag in -tls1 -tls1_1 -tls1_2 -tls1_3; do
    echo "--- openssl s_client $flag ---"
    openssl s_client -connect "$HOST:443" -servername "$HOST" "$flag" </dev/null 2>&1 || true
done

echo ""
echo "=== TASK 7: Certificate Error ($BADSSL_HOST) ==="
for attempt in 1 2 3; do
    BADSSL_OUT="$(openssl s_client -connect "$BADSSL_HOST:443" -servername "$BADSSL_HOST" \
        -verify_hostname "$BADSSL_HOST" -verify_return_error </dev/null 2>&1 || true)"
    if grep -q "verify error:" <<<"$BADSSL_OUT"; then
        printf "%s\n" "$BADSSL_OUT"
        break
    fi
    sleep 1
    if [[ "$attempt" -eq 3 ]]; then
        printf "%s\n" "$BADSSL_OUT"
    fi
done
echo "--- badssl leaf subject & SAN ---"
for attempt in 1 2 3; do
    if openssl s_client -connect "$BADSSL_HOST:443" -servername "$BADSSL_HOST" </dev/null 2>/dev/null \
        | openssl x509 -noout -subject -issuer -dates -ext subjectAltName 2>/dev/null; then
        break
    fi
    sleep 1
done

capture_tls_stream() {
    local raw_file="$1"
    local out_file="$2"
    shift 2

    rm -f "$raw_file" "$out_file"
    tshark -i "$IFACE" -f "tcp port 443" -w "$raw_file" >/dev/null 2>&1 &
    local pid=$!
    sleep 2

    "$@" </dev/null >/dev/null 2>&1 || true
    sleep 1

    kill -INT "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true

    local stream
    stream="$(tshark -r "$raw_file" \
        -Y "tls.handshake.type == 1 && tls.handshake.extensions_server_name == \"$HOST\"" \
        -T fields -e tcp.stream 2>/dev/null | head -n 1)"

    if [[ -z "$stream" ]]; then
        echo "ERROR: could not find TLS ClientHello stream for $HOST in $raw_file" >&2
        exit 1
    fi

    tshark -r "$raw_file" -Y "tcp.stream == $stream" -w "$out_file" 2>/dev/null
    echo "Captured $out_file (tcp.stream == $stream)"
}

echo ""
echo "=== TASK 8: TLS Handshake Capture (08-handshake.pcapng) ==="
capture_tls_stream "raw-08.pcapng" "08-handshake.pcapng" \
    openssl s_client -connect "$HOST:443" -servername "$HOST" -alpn h2,http/1.1

echo "--- 08-handshake frame summary ---"
tshark -r 08-handshake.pcapng 2>/dev/null
echo "--- 08-handshake ClientHello & ServerHello details ---"
tshark -r 08-handshake.pcapng -Y "tls.handshake.type == 1 || tls.handshake.type == 2" -O tls 2>/dev/null

echo ""
echo "=== TASK 9: TLS 1.2 vs TLS 1.3 Capture ==="
capture_tls_stream "raw-09-tls12.pcapng" "09-tls12.pcapng" \
    openssl s_client -connect "$HOST:443" -servername "$HOST" -tls1_2

capture_tls_stream "raw-09-tls13.pcapng" "09-tls13.pcapng" \
    openssl s_client -connect "$HOST:443" -servername "$HOST" -tls1_3

echo "--- 09-tls12 frame summary ---"
tshark -r 09-tls12.pcapng 2>/dev/null
echo "--- 09-tls12 TLS details (CH, SH, Cert, SKE) ---"
tshark -r 09-tls12.pcapng -Y "tls.handshake.type == 1 || tls.handshake.type == 2 || tls.handshake.type == 11 || tls.handshake.type == 12" \
    -T fields -e frame.number -e frame.time_relative -e ip.src -e ip.dst \
    -e tls.handshake.type -e tls.handshake.version -e tls.handshake.ciphersuite \
    -e tls.handshake.sig_hash_alg 2>/dev/null || true
tshark -r 09-tls12.pcapng -Y "tls.handshake.type == 12" -O tls 2>/dev/null \
    | grep -E "Handshake Type|Named Curve|Pubkey Length|Signature Algorithm" || true

echo "--- 09-tls13 frame summary ---"
tshark -r 09-tls13.pcapng 2>/dev/null
echo "--- 09-tls13 TLS details (CH, SH) ---"
tshark -r 09-tls13.pcapng -Y "tls.handshake.type == 1 || tls.handshake.type == 2" \
    -T fields -e frame.number -e frame.time_relative -e ip.src -e ip.dst \
    -e tls.handshake.type -e tls.handshake.version -e tls.handshake.ciphersuite \
    -e tls.handshake.extensions.supported_version -e tls.handshake.extensions_key_share_group 2>/dev/null || true

echo ""
echo "=== DONE ==="
if [[ -n "${SUDO_USER:-}" ]]; then
    chown -R "$SUDO_USER:staff" "$WORK_DIR"
fi
ls -lh leaf.pem intermediates.pem 08-handshake.pcapng 09-tls12.pcapng 09-tls13.pcapng
