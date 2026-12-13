# Звіт з практичної роботи № 4

---

<div align="center">

**Практична робота № 4:** Аналіз TLS/HTTPS і сертифікатів за допомогою браузера, OpenSSL та Wireshark

**Виконав:** Данилов Артем  
**Група:** 80  
**Варіант:** 6

</div>

---

## 1. Тема, мета та перелік завдань

**Тема:** Аналіз TLS/HTTPS і сертифікатів за допомогою браузера, OpenSSL та Wireshark.

Метою цієї практичної роботи є опанування методів дослідження параметрів HTTPS, структури сертифікатів X.509, механізмів довіри PKI, процесу узгодження TLS та захисту прикладних даних. У ході виконання завдань ми аналізуємо перенаправлення HTTP → HTTPS і HSTS для `wikipedia.org`, досліджуємо поля та ланцюг довіри сертифіката `*.wikipedia.org`, перевіряємо підтримку версій TLS 1.0–1.3, відтворюємо помилку невідповідності імені на `wrong.host.badssl.com`, а наприкінці захоплюємо й порівнюємо повні рукостискання TLS 1.2 і TLS 1.3.

---

## 2. Індивідуальне завдання

| Параметр | Значення |
| :--- | :--- |
| **Номер варіанта** | `6` |
| **Основний домен** | `wikipedia.org` (перенаправляє на `www.wikipedia.org`) |
| **Піддомен `badssl.com` (завдання 7)** | `wrong.host.badssl.com` |
| **Дата проведення експерименту** | `2026-12-13` (`11:12 UTC`) |
| **Середовище та інструменти** | macOS, `OpenSSL 4.1.1 (1 Dec 2026)`, `TShark (Wireshark) 5.0.0`, `curl 8.7.1 (nghttp2/1.64.0)` |
| **Робочий каталог артефактів** | [tls-lab-06/](tls-lab-06/) |

Усі експерименти відтворюються автоматично за допомогою скрипта [run_lab.sh](run_lab.sh). Експортовані сертифікати ([leaf.pem](tls-lab-06/leaf.pem), [intermediates.pem](tls-lab-06/intermediates.pem)) та відфільтровані захоплення одного тестового TCP-потоку ([08-handshake.pcapng](tls-lab-06/08-handshake.pcapng), [09-tls12.pcapng](tls-lab-06/09-tls12.pcapng), [09-tls13.pcapng](tls-lab-06/09-tls13.pcapng)) збережено в каталозі `tls-lab-06/`.

---

## 3. Хід виконання завдань

### Завдання 1. Аналіз HTTPS, перенаправлень та HSTS

#### Виконані команди

```bash
curl -sS -I --http2 https://wikipedia.org
curl -sS -L -o /dev/null --http2 \
  -w "final_url=%{url_effective}\nhttp_code=%{http_code}\nhttp_version=%{http_version}\nssl_verify_result=%{ssl_verify_result}\nremote_ip=%{remote_ip}\n" \
  https://wikipedia.org
curl -sS -I http://wikipedia.org
curl -sS -I -L --http2 http://wikipedia.org | grep -iE '^(HTTP/|location:|strict-transport-security:|alt-svc:)'
```

#### Результати у терміналі

```text
--- http://wikipedia.org (single hop) ---
HTTP/1.1 301 Moved Permanently
content-length: 0
location: https://wikipedia.org/
server: HAProxy
x-cache: cp3073 int
x-cache-status: int-tls
connection: close

--- http://wikipedia.org (full redirect chain) ---
HTTP/1.1 301 Moved Permanently
location: https://wikipedia.org/
HTTP/2 301
location: https://www.wikipedia.org/
strict-transport-security: max-age=106384710; includeSubDomains; preload
HTTP/2 200
strict-transport-security: max-age=106384710; includeSubDomains; preload

--- final metrics ---
final_url=https://www.wikipedia.org/
http_code=200
http_version=2
ssl_verify_result=0
remote_ip=185.15.59.224
```

#### Зведена таблиця параметрів

| Параметр | Значення | Джерело |
| :--- | :--- | :--- |
| **Початковий URL** | `https://wikipedia.org` / `http://wikipedia.org` | Умова варіанта 6 |
| **Остаточний URL** | `https://www.wikipedia.org/` | `curl -L -w %{url_effective}` |
| **IP-адреса сервера** | `185.15.59.224` (вузол кешування Wikimedia `cp3069`) | `curl -w %{remote_ip}` |
| **Версія HTTP** | `HTTP/2` (`h2`) | `curl --http2`, ALPN у завданні 4 |
| **Версія TLS** | `TLSv1.3` | Уточнено в завданні 4 (`openssl s_client`) |
| **Шифр (Cipher Suite)** | `TLS_AES_128_GCM_SHA256` (`0x1301`) | Уточнено в завданні 4 (`openssl s_client`) |
| **Група обміну ключами** | `X25519MLKEM768` (гібридний постквантовий обмін; `x25519` для клієнтів без ML-KEM) | Уточнено в завданні 4 (`openssl s_client`) |
| **Спосіб переходу з `http://`** | Серверне перенаправлення `HTTP/1.1 301 Moved Permanently` (`HAProxy`) → `https://wikipedia.org/` → `HTTP/2 301` → `https://www.wikipedia.org/`; додатково сервер віддає `Strict-Transport-Security: max-age=106384710; includeSubDomains; preload`, тому сучасні браузери (Chrome/Firefox) зі списком HSTS Preload виконують локальний внутрішній редирект (`307 Internal Redirect` / HTTPS-upgrade) ще до відправлення HTTP-запиту | `curl -I http://wikipedia.org` та заголовок `strict-transport-security` |

#### Відмінність TLS і HTTP

**HTTP** — це протокол прикладного рівня (запити `GET`/`POST`, заголовки, коди стану `200`/`301`, версії `HTTP/1.1`, `HTTP/2`, `HTTP/3`), який визначає структуру веб-обміну, але сам по собі не шифрує трафік і не автентифікує сервер. **TLS** — криптографічний протокол транспортного рівня захисту (поверх TCP для `HTTP/1.1` і `HTTP/2`, або інтегрований у QUIC для `HTTP/3`), який забезпечує автентифікацію сервера за сертифікатом X.509, узгодження сеансових ключів, конфіденційність і цілісність каналу. Версія TLS (`1.2`/`1.3`) і версія HTTP (`1.1`/`2`/`3`) є незалежними параметрами: наприклад, поверх TLS 1.3 можуть працювати і `HTTP/1.1`, і `HTTP/2` (вибір відбувається через розширення ALPN).

---

### Завдання 2. Дослідження сертифіката X.509

Оскільки `https://wikipedia.org` перенаправляє на `https://www.wikipedia.org/`, аналіз сертифіката виконано для хоста `www.wikipedia.org` на основі експортованого [leaf.pem](tls-lab-06/leaf.pem) (завдання 5).

#### Таблиця полів сертифіката X.509

| Поле / розширення | Значення | Призначення |
| :--- | :--- | :--- |
| **Version** | `3 (0x2)` | Версія формату X.509 (v3 підтримує розширення SAN, KU, EKU, Basic Constraints тощо) |
| **Subject** | `CN=*.wikipedia.org` | Суб’єкт (власник), якому видано сертифікат |
| **Issuer** | `C=US, O=Let's Encrypt, CN=YE1` | Проміжний центр сертифікації (CA), який підписав сертифікат |
| **Serial Number** | `05:8c:52:17:a9:b8:8e:47:3e:01:f9:aa:29:f8:8f:18:28:c7` | Унікальний серійний номер сертифіката в межах видавця `YE1` |
| **Not Before** | `Dec  3 18:11:16 2026 GMT` | Початок строку дії сертифіката |
| **Not After** | `Mar  3 18:11:15 2027 GMT` | Кінець строку дії сертифіката (90 днів, стандартний термін Let’s Encrypt) |
| **SAN (Subject Alternative Name)** | 41 DNS-запис, зокрема `DNS:*.wikipedia.org`, `DNS:wikipedia.org`, `DNS:*.m.wikipedia.org`, `DNS:*.wikimedia.org`, `DNS:*.wikidata.org`, `DNS:w.wiki` та інші проєкти Wikimedia | Авторитетний перелік DNS-імен, для яких дійсний сертифікат |
| **Signature Algorithm** | `ecdsa-with-SHA384` | Алгоритм, яким видавець (`YE1`) підписав цей сертифікат |
| **Subject Public Key Info** | `id-ecPublicKey`, крива `prime256v1` (`NIST P-256`), 256-бітне поле (128-бітний рівень безпеки) | Публічний ключ сервера, який використовується для автентифікації (перевірки підпису в `CertificateVerify` / `ServerKeyExchange`) |
| **SHA-256 Fingerprint** | `2E:A2:B6:29:B1:11:AB:2D:0D:B4:27:18:BA:2D:76:04:EE:0B:5D:AA:F8:20:75:0C:B5:C3:75:82:8C:F5:68:E1` | Криптографічний хеш DER-представлення сертифіката для точної ідентифікації (не є цифровим підписом CA) |
| **Key Usage (critical)** | `Digital Signature` | Допустимі криптографічні операції з ключем (тільки цифровий підпис; шифрування ключів заборонено) |
| **Extended Key Usage (EKU)** | `TLS Web Server Authentication` | Призначення сертифіката — автентифікація веб-сервера TLS |
| **Basic Constraints (critical)** | `CA:FALSE` | Забороняє використовувати цей кінцевий сертифікат для підпису інших сертифікатів |
| **SKI / AKI** | SKI: `62:DF:39:93:4B:51:72:53:08:76:C8:8C:1B:16:75:3D:06:63:0B:F0`<br>AKI: `BB:20:CA:47:0B:FE:D7:E5:9C:F9:8F:09:2A:A3:8C:37:45:B1:BC:D8` | Ідентифікатори ключів суб’єкта та видавця для однозначного зв’язування ланцюга |
| **AIA / CRL DP** | AIA (CA Issuers): `http://ye1.i.lencr.org/`<br>CRL DP: `http://ye1.c.lencr.org/72.crl` | Адреси завантаження сертифіката видавця та списку відкликаних сертифікатів (CRL) |

*Джерело усіх значень:* `openssl x509 -in tls-lab-06/leaf.pem -text -noout` та `openssl x509 -in tls-lab-06/leaf.pem -noout -fingerprint -sha256`.

#### Аналіз SAN та wildcard-імен

Фактичне ім’я хоста `www.wikipedia.org` покривається wildcard-записом **`DNS:*.wikipedia.org`**, а кореневий домен `wikipedia.org` — окремим точним записом **`DNS:wikipedia.org`**. За правилами RFC 6125 / RFC 9525 символ `*` у wildcard-сертифікаті відповідає **рівно одній** лівій DNS-мітці:
- `DNS:*.wikipedia.org` покриває `www.wikipedia.org`, `en.wikipedia.org`, `uk.wikipedia.org`;
- він **не** покриває голий домен `wikipedia.org` (тому `DNS:wikipedia.org` додано окремо) і **не** покриває багаторівневі піддомени на кшталт `en.m.wikipedia.org` (для мобільних версій у SAN окремо прописано `DNS:*.m.wikipedia.org`).

#### Різниця між алгоритмом підпису сертифіката, типом публічного ключа й алгоритмом шифрування TLS

1. **Алгоритм підпису сертифіката (`ecdsa-with-SHA384`)** — алгоритм, яким **видавець (`Let's Encrypt YE1`)** підписав поля сертифіката своїм приватним ключем P-384, щоб клієнт міг перевірити справжність самого сертифіката.
2. **Тип публічного ключа сертифіката (`EC prime256v1 / P-256`)** — асиметричний ключ **самого сервера `www.wikipedia.org`**, за допомогою якого сервер під час TLS Handshake підписує транскрипт (`CertificateVerify` у TLS 1.3 або `ServerKeyExchange` у TLS 1.2) для доказу володіння приватним ключем. Цей ключ **не** є сеансовим ключем шифрування даних.
3. **Алгоритм шифрування TLS (`TLS_AES_128_GCM_SHA256`)** — симетричний AEAD-шифр, який використовує ефемерні сеансові ключі, виведені через HKDF зі спільного секрету `X25519MLKEM768`, для шифрування та перевірки цілісності прикладних даних протягом конкретної сесії.

---

### Завдання 3. Ланцюг довіри

#### Схема ланцюга довіри

```text
[Кінцевий сертифікат (Leaf)]
  Subject: CN=*.wikipedia.org  (CA:FALSE, EC P-256)
  Issuer : C=US, O=Let's Encrypt, CN=YE1
        │  підписаний приватним ключем YE1 (ecdsa-with-SHA384)
        ▼
[Проміжний CA #1]
  Subject: C=US, O=Let's Encrypt, CN=YE1  (CA:TRUE, pathlen:0, EC P-384)
  Issuer : C=US, O=ISRG, CN=Root YE
        │  підписаний приватним ключем Root YE (ecdsa-with-SHA384)
        ▼
[Проміжний CA #2]
  Subject: C=US, O=ISRG, CN=Root YE  (CA:TRUE, EC P-384)
  Issuer : C=US, O=Internet Security Research Group, CN=ISRG Root X2
        │  підписаний приватним ключем ISRG Root X2 (ecdsa-with-SHA384)
        ▼
[Точка довіри (Trust Anchor у локальному сховищі ОС/OpenSSL)]
  Subject: C=US, O=Internet Security Research Group, CN=ISRG Root X2  (CA:TRUE, самопідписаний)
  (Примітка: сервер додатково надсилає крос-підписаний сертифікат
   ISRG Root X2 -> Issuer: ISRG Root X1 для сумісності зі старими клієнтами,
   які не мають ISRG Root X2 у локальному сховищі.)
```

#### Таблиця елементів ланцюга

| Роль | Subject | Issuer | Строк дії (GMT) | Basic Constraints |
| :--- | :--- | :--- | :--- | :--- |
| **Кінцевий (Leaf)** | `CN=*.wikipedia.org` | `C=US, O=Let's Encrypt, CN=YE1` | `2026-12-03` – `2027-03-03` | `CA:FALSE` |
| **Проміжний CA #1** | `C=US, O=Let's Encrypt, CN=YE1` | `C=US, O=ISRG, CN=Root YE` | `2025-09-03` – `2028-09-02` | `CA:TRUE, pathlen:0` |
| **Проміжний CA #2** | `C=US, O=ISRG, CN=Root YE` | `C=US, O=Internet Security Research Group, CN=ISRG Root X2` | `2026-05-13` – `2032-09-02` | `CA:TRUE` |
| **Крос-підписаний CA #3 (надіслано сервером)** | `C=US, O=Internet Security Research Group, CN=ISRG Root X2` | `C=US, O=Internet Security Research Group, CN=ISRG Root X1` | `2026-05-13` – `2032-09-02` | `CA:TRUE` |
| **Кореневий CA (Точка довіри)** | `C=US, O=Internet Security Research Group, CN=ISRG Root X2` | `C=US, O=Internet Security Research Group, CN=ISRG Root X2` | Локальне сховище ОС/OpenSSL | `CA:TRUE` |

#### Порівняння ланцюга сервера та шляху перевірки клієнта

Команда `openssl s_client -showcerts` зафіксувала **4 сертифікати**, які надсилає сервер: `*.wikipedia.org`, `YE1`, `Root YE` та крос-підписаний `ISRG Root X2` (підписаний `ISRG Root X1` алгоритмом `sha256WithRSAEncryption`). Водночас команда `openssl verify -show_chain` показала, що клієнт зупиняє побудову шляху на `depth=3`:
```text
depth=0: CN=*.wikipedia.org (untrusted)
depth=1: C=US, O=Let's Encrypt, CN=YE1 (untrusted)
depth=2: C=US, O=ISRG, CN=Root YE (untrusted)
depth=3: C=US, O=Internet Security Research Group, CN=ISRG Root X2
```
Оскільки сучасне локальне сховище CA вже містить самопідписаний `ISRG Root X2` як точку довіри, клієнт використовує коротший шлях до `ISRG Root X2` і не потребує переходу на `ISRG Root X1`. Старіші клієнти без `ISRG Root X2` використали б 4-й надісланий сертифікат і побудували довший шлях до локального `ISRG Root X1`.

#### Чому сам факт самопідпису кореня не створює довіри

Будь-хто може згенерувати пару ключів і підписати власний сертифікат власним приватним ключем (самопідпис підтверджує лише математичну узгодженість публічного ключа і підпису в межах одного файла). Довіра виникає **виключно** тому, що кореневий сертифікат заздалегідь включено до локального захищеного сховища довірених центрів сертифікації (ОС або браузера) після проходження аудитів і політик безпеки (WebTrust/ETSI, програм кореневих сертифікатів Chrome/Mozilla/Apple).

---

### Завдання 4. TLS через OpenSSL

#### Виконана команда

```bash
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org \
  -verify_hostname www.wikipedia.org -verify_return_error -alpn h2,http/1.1 </dev/null
```

#### Фрагмент виводу OpenSSL

```text
Connecting to 185.15.59.224
depth=3 C=US, O=Internet Security Research Group, CN=ISRG Root X2
verify return:1
depth=2 C=US, O=ISRG, CN=Root YE
verify return:1
depth=1 C=US, O=Let's Encrypt, CN=YE1
verify return:1
depth=0 CN=*.wikipedia.org
verify return:1
CONNECTED(00000006)
---
Peer signing digest: SHA256
Peer signature type: ecdsa_secp256r1_sha256
Negotiated TLS1.3 group: X25519MLKEM768
---
SSL handshake has read 5584 bytes and written 1662 bytes
Verification: OK
Verified peername: *.wikipedia.org
---
New, TLSv1.3, Cipher is TLS_AES_128_GCM_SHA256
Protocol: TLSv1.3
Server public key is 256 bit
ALPN protocol: h2
Verify return code: 0 (ok)
```

З’єднання завершилося **успішно** (`Verification: OK`, `Verify return code: 0 (ok)`, `Verified peername: *.wikipedia.org`).

#### Порівняльна таблиця параметрів

| Параметр | `curl` / браузер (Chrome) | OpenSSL 4.1.1 (`s_client`) | Пояснення |
| :--- | :--- | :--- | :--- |
| **Хост (SNI)** | `www.wikipedia.org` (після `301` з `wikipedia.org`) | `www.wikipedia.org` | Використано остаточний хост після перенаправлення |
| **Протокол TLS** | `TLSv1.3` | `TLSv1.3` | Обидва клієнти та сервер підтримують TLS 1.3 |
| **Cipher Suite** | `TLS_AES_128_GCM_SHA256` | `TLS_AES_128_GCM_SHA256` | Сервер Wikimedia надає перевагу `AES-128-GCM` (швидкий апаратний AES-NI) |
| **Група обміну ключами** | `X25519MLKEM768` (Chrome 131+) або `x25519` | `X25519MLKEM768` | Сучасні OpenSSL 4.1.1 та Chrome пропонують гібридний постквантовий `X25519MLKEM768` першим у `key_share`; старіші клієнти узгоджують `x25519` |
| **Підпис сервера** | `ecdsa_secp256r1_sha256` | `ecdsa_secp256r1_sha256` | Відповідає P-256 ключу сертифіката `*.wikipedia.org` |
| **ALPN / HTTP** | `h2` (`HTTP/2`) | `h2` | Узгоджено через `-alpn h2,http/1.1`; `HTTP/3` не заявлено, бо працюємо поверх TCP |
| **Verify return code** | `0` (`ssl_verify_result=0`) | `0 (ok)` | Локальне сховище CA довіряє `ISRG Root X2` |

Можливі відмінності між браузером і `openssl s_client` (інший порядок шифрів або груп у `ClientHello`, підтримка HTTP/3/QUIC у браузері, інший edge-вузол CDN чи інше локальне сховище кореневих CA) є нормальною поведінкою протоколу і самі по собі **не** свідчать про атаку.

---

### Завдання 5. Експорт та перевірка сертифікатів

#### Виконані команди

```bash
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -showcerts </dev/null
# Перший блок BEGIN/END CERTIFICATE -> tls-lab-06/leaf.pem
# Наступні 3 блоки -> tls-lab-06/intermediates.pem

openssl x509 -in leaf.pem -noout -fingerprint -sha256
openssl x509 -in leaf.pem -noout -checkhost www.wikipedia.org
openssl verify -purpose sslserver -verify_hostname www.wikipedia.org -untrusted intermediates.pem leaf.pem
openssl verify -purpose sslserver -verify_hostname invalid.example -untrusted intermediates.pem leaf.pem
```

Артефакти: [leaf.pem](tls-lab-06/leaf.pem) (1 сертифікат), [intermediates.pem](tls-lab-06/intermediates.pem) (3 проміжні/крос-підписані сертифікати). Кореневий сертифікат із мережевого виводу до локального сховища довірених CA не додавався.

#### Таблиця результатів перевірки

| Перевірка | Результат / повідомлення |
| :--- | :--- |
| **SHA-256 fingerprint** | `2E:A2:B6:29:B1:11:AB:2D:0D:B4:27:18:BA:2D:76:04:EE:0B:5D:AA:F8:20:75:0C:B5:C3:75:82:8C:F5:68:E1` |
| **Правильне ім’я (`-checkhost www.wikipedia.org`)** | `Hostname www.wikipedia.org does match certificate` (також збігається для `wikipedia.org`) |
| **Перевірка ланцюга (`openssl verify ... www.wikipedia.org`)** | `leaf.pem: OK` (ланцюг побудовано до локального довіреного `ISRG Root X2`) |
| **Неправильне ім’я (`openssl verify ... invalid.example`)** | `CN=*.wikipedia.org` / `error 62 at 0 depth lookup: hostname mismatch` / `error leaf.pem: verification failed` |

#### Різниця між перевіркою hostname і перевіркою повного шляху довіри

Команда `openssl x509 -checkhost` виконує лише **синтаксичне зіставлення** запитаного доменного імені з полями `SAN` (або `CN`) усередині одного файла `leaf.pem` — вона не перевіряє ні криптографічний підпис видавця, ні строк дії, ні обмеження `Basic Constraints`/`EKU`, ні наявність довіреного кореневого CA. Натомість `openssl verify -purpose sslserver -verify_hostname ...` перевіряє **повний шлях довіри**: криптографічні підписи на кожному кроці ланцюга до локальної точки довіри, актуальність дат `Not Before`/`Not After`, прапори `CA:TRUE`/`pathlen` та `EKU`, а також відповідність імені хоста.

---

### Завдання 6. Версії TLS

#### Виконані команди

```bash
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -tls1 </dev/null
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -tls1_1 </dev/null
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -tls1_2 </dev/null
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -tls1_3 </dev/null
```

#### Таблиця результатів

| Версія | Успіх / відмова | Cipher / помилка | Причина або гіпотеза |
| :--- | :--- | :--- | :--- |
| **1.0** | Відмова | `error:0A0000BF:SSL routines:tls_setup_handshake:no protocols available` (`read 0 bytes`) | **Локальна помилка клієнта:** у OpenSSL 4.1.1 підтримка застарілого TLS 1.0 вимкнена на рівні політики безпеки клієнта, тому навіть `ClientHello` не було надіслано; серверну підтримку TLS 1.0 цим експериментом не перевірено («серверну причину не встановлено») |
| **1.1** | Відмова | `error:0A0000BF:SSL routines:tls_setup_handshake:no protocols available` (`read 0 bytes`) | **Локальна помилка клієнта:** аналогічно TLS 1.0, клієнт OpenSSL 4.1.1 відхиляє TLS 1.1 локально до початку рукостискання |
| **1.2** | Успіх | `ECDHE-ECDSA-AES256-GCM-SHA384` (ефемерний ключ `ECDH secp384r1`, `Verify return code: 0 (ok)`) | Сервер і клієнт підтримують TLS 1.2 із сучасним AEAD-шифром та PFS |
| **1.3** | Успіх | `TLS_AES_128_GCM_SHA256` (група `X25519MLKEM768`, `Verify return code: 0 (ok)`) | Основна сучасна версія протоколу, пріоритетна для `www.wikipedia.org` |

#### Висновок про застарілі версії та обмеження експерименту

TLS 1.0 та TLS 1.1 офіційно визнані застарілими (RFC 8996): вони покладаються на слабкі конструкції (CBC без AEAD, вразливі до BEAST/POODLE/Lucky13, використання SHA-1/MD5 у PRF та підписах, відсутність обов’язкового PFS). Важливе обмеження експерименту: оскільки сучасний клієнт OpenSSL 4.1.1 блокує `-tls1` та `-tls1_1` локально ще до відправлення мережевих пакетів (`read 0 bytes`), без зниження рівня безпеки клієнта ми підтверджуємо захищеність клієнтської політики, але не отримуємо серверного TLS Alert (`protocol_version`), тож на основі лише цього тесту не можна стверджувати, як саме відповів би сервер.

---

### Завдання 7. Помилки сертифікатів (`wrong.host.badssl.com`)

#### Виконані команди

```bash
openssl s_client -connect wrong.host.badssl.com:443 -servername wrong.host.badssl.com \
  -verify_hostname wrong.host.badssl.com -verify_return_error </dev/null
openssl s_client -connect wrong.host.badssl.com:443 -servername wrong.host.badssl.com </dev/null 2>/dev/null \
  | openssl x509 -noout -subject -issuer -dates -ext subjectAltName
```

#### Результати у терміналі

```text
Connecting to 104.154.89.105
depth=0 CN=*.badssl.com
verify error:num=62:hostname mismatch
C0E0B5F301000000:error:0A000086:SSL routines:tls_post_process_server_certificate:certificate verify failed:ssl/statem/statem_clnt.c:2733:
...
Verification error: hostname mismatch

--- badssl leaf subject & SAN ---
subject=CN=*.badssl.com
issuer=C=US, O=Let's Encrypt, CN=YR2
notBefore=Dec  1 20:02:53 2026 GMT
notAfter=Mar  1 20:02:52 2027 GMT
X509v3 Subject Alternative Name:
    DNS:*.badssl.com, DNS:badssl.com
```

#### Аналіз помилки

- **Поведінка браузера (Chromium / Chrome):** під час переходу на `https://wrong.host.badssl.com` браузер блокує з’єднання з мережевою помилкою **`net::ERR_CERT_COMMON_NAME_INVALID`** (екран «Your connection is not private» у Chrome), оскільки ім’я хоста не збігається із SAN сертифіката.
- **Повідомлення OpenSSL:** `verify error:num=62:hostname mismatch` (`certificate verify failed`), з’єднання розірвано через `-verify_return_error`.
- **Причина:** сам ланцюг сертифіката криптографічно валідний (`Let's Encrypt YR2 -> Root YR -> ISRG Root X1`, строк дії актуальний), але в SAN вказано лише `DNS:*.badssl.com` та `DNS:badssl.com`. Оскільки wildcard `*` покриває лише **один** рівень піддомену, `*.badssl.com` покриває `host.badssl.com`, але **не** покриває дворівневий піддомен `wrong.host.badssl.com`.
- **Ризик безпеки:** ігнорування помилки `hostname mismatch` дозволяє атаку «людина посередині» (MITM) або перенаправлення трафіку на чужий легітимно підписаний сервер, унаслідок чого клієнт передасть облікові дані чи cookies зловмиснику.
- **Коректне виправлення на сервері:** перевипустити сертифікат у довіреного CA з явним включенням `DNS:wrong.host.badssl.com` (або `DNS:*.host.badssl.com`) у розширення `SAN` і налаштувати коректний вибір сертифіката за SNI на веб-сервері. Вимкнення перевірки імені на клієнті неприпустиме.

---

### Завдання 8. Аналіз TLS Handshake у `tshark` / Wireshark

#### Виконана команда та захоплення

```bash
# Захоплення на інтерфейсі en0 (tcp port 443) + фільтрація одного потоку tcp.stream == 0
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -alpn h2,http/1.1 </dev/null
```

Файл захоплення одного тестового потоку (23 кадри, без секретів): [08-handshake.pcapng](tls-lab-06/08-handshake.pcapng).

#### Таблиця «Кадр – напрямок – повідомлення – ключові поля»

| Кадр | Час (с) | Напрямок | Повідомлення | Ключові поля |
| :---: | :---: | :---: | :--- | :--- |
| **1** | `0.000000` | `C → S` | TCP `SYN` | `62385 → 443`, `MSS=1460`, `SACK_PERM` |
| **2** | `0.044041` | `S → C` | TCP `SYN, ACK` | `443 → 62385`, `MSS=1440` (TCP RTT ≈ 44.0 мс) |
| **3** | `0.044318` | `C → S` | TCP `ACK` | Завершення 3-way TCP handshake |
| **4–5** | `0.044743`–`0.044755` | `C → S` | TLS `ClientHello` (розбито на 2 TCP-сегменти: `1428 B + 170 B = 1598 B`) | Record `0x0301`, `legacy_version=0x0303`, `Random`, 30 Cipher Suites, `supported_versions=[TLS 1.3, TLS 1.2]`, `supported_groups` (11 груп, перша `X25519MLKEM768`), `key_share=[X25519MLKEM768 (1216 B), x25519 (32 B)]`, `SNI=www.wikipedia.org`, `ALPN=[h2, http/1.1]` |
| **7** | `0.089912` | `S → C` | TLS `ServerHello`, `ChangeCipherSpec`, `Application Data` (початок) | `legacy_version=0x0303`, `supported_versions=TLS 1.3 (0x0304)`, `Cipher=TLS_AES_128_GCM_SHA256 (0x1301)`, `key_share=X25519MLKEM768 (1120 B)`, сумісний `ChangeCipherSpec` (1 B), далі зашифровані записи (`EncryptedExtensions` із ALPN `h2`, `Certificate`, `CertificateVerify`, `Finished`) |
| **8, 10–12** | `0.089918`–`0.090612` | `S → C` | TCP-сегменти + TLS `Application Data` | Продовження зашифрованих повідомлень серверного Handshake (включно з ланцюгом сертифікатів ~4.1 КБ) |
| **15** | `0.093606` | `C → S` | TLS `ChangeCipherSpec`, `Application Data` | Клієнтський сумісний `ChangeCipherSpec` + зашифроване `Finished` |
| **16–23** | `0.093740`–`0.141463` | `C ↔ S` | `Application Data` + TCP `FIN/ACK` | Зашифровані `NewSessionTicket` від сервера (`#18–19`), `close_notify` (`#16, #20`) та закриття TCP-з’єднання |

#### Скриншоти `ClientHello` та `ServerHello` (`tshark -O tls`)

![ClientHello — кадр #5 (08-handshake.pcapng)](screenshots/task8-clienthello.png)

![ServerHello — кадр #7 (08-handshake.pcapng)](screenshots/task8-serverhello.png)

#### Декодовані поля `ClientHello` та `ServerHello` (`tshark -O tls`)

```text
--- Frame 5: ClientHello (Reassembled #4 + #5, 1598 bytes) ---
Record Version: TLS 1.0 (0x0301) | Handshake legacy_version: TLS 1.2 (0x0303)
Random: 83a42e68a8fb1494a9a2eae0703a86aa829ce335f5b6ce85c0f2512fea355061
Cipher Suites (30): TLS_AES_256_GCM_SHA384 (0x1302), TLS_CHACHA20_POLY1305_SHA256 (0x1303),
                    TLS_AES_128_GCM_SHA256 (0x1301), ... (27 TLS 1.2 suites)
Extension supported_versions (43): TLS 1.3 (0x0304), TLS 1.2 (0x0303)
Extension supported_groups (10): X25519MLKEM768 (0x11ec), SecP256r1MLKEM768 (0x11eb), x25519 (0x001d), secp256r1, ...
Extension signature_algorithms (13): 39 algorithms (mldsa65/87/44, ecdsa_secp256r1_sha256, rsa_pss_*, ...)
Extension key_share (51): X25519MLKEM768 (1216 B), x25519 (32 B)
Extension server_name (0): www.wikipedia.org
Extension ALPN (16): h2, http/1.1

--- Frame 7: ServerHello ---
Record Version: TLS 1.2 (0x0303) | Handshake legacy_version: TLS 1.2 (0x0303)
Random: 09e31a49897246c321560694dd94df4d3eded7f151f1658f866a0b265ffb3390
Cipher Suite: TLS_AES_128_GCM_SHA256 (0x1301)
Extension supported_versions (43): TLS 1.3 (0x0304)
Extension key_share (51): X25519MLKEM768 (1120 B)
```

#### Схема послідовності (TLS 1.3, `08-handshake.pcapng`)

```text
Клієнт (192.168.0.105:62385)                       Сервер (185.15.59.224:443)
  │ ─── #1 TCP SYN ───────────────────────────────────────────────────▶ │
  │ ◀── #2 TCP SYN, ACK ─────────────────────────────────────────────── │
  │ ─── #3 TCP ACK ───────────────────────────────────────────────────▶ │
  │ ─── #4–5 ClientHello (SNI=www.wikipedia.org, ALPN=h2,http/1.1, ───▶ │
  │          key_share=X25519MLKEM768 + x25519)                         │
  │ ◀── #7 ServerHello (TLS 1.3, 0x1301, key_share=X25519MLKEM768) ──── │
  │        + ChangeCipherSpec (compat)                                  │
  │        + [Encrypted: EncryptedExtensions(ALPN=h2), Certificate,     │
  │           CertificateVerify, Finished] (#7, #8, #10–12)             │
  │ ─── #15 ChangeCipherSpec (compat) + [Encrypted: Finished] ────────▶ │
  │ ◀── #18–19 [Encrypted: NewSessionTicket] ────────────────────────── │
  │ ─── #16–23 [Encrypted: close_notify] + TCP FIN/ACK ───────────────▶ │
```

#### Порівняння параметрів та що бачить пасивний спостерігач

- Клієнт запропонував 30 наборів шифрів (починаючи з `AES-256-GCM`), версії `TLS 1.3` та `1.2`, частки ключів `X25519MLKEM768` і `x25519` та `ALPN: h2, http/1.1`. Сервер обрав **`TLS 1.3` (`0x0304` у `supported_versions`, а не `legacy_version=0x0303`)**, **`TLS_AES_128_GCM_SHA256`** та **`X25519MLKEM768`**. Через великий розмір постквантової частки ключа (`1216 B`) `ClientHello` не вмістився в один TCP-сегмент і був розбитий між кадрами `#4` та `#5`.
- Поле **ALPN** відсутнє у відкритому `ServerHello`, оскільки у TLS 1.3 узгоджений протокол передається в зашифрованому повідомленні **`EncryptedExtensions`**.
- **Пасивному спостерігачу доступні:** IP-адреси та порти сторін, час і розміри пакетів, ім’я хоста `SNI` (`www.wikipedia.org`), список запропонованих клієнтом параметрів (`ClientHello`, включно з `ALPN`, `supported_groups`, `JA3`/`JA4`-відбитками), обраний `Cipher Suite` і публічні `key_share`. **Недоступні:** сертифікат сервера, узгоджений `ALPN`, HTTP-заголовки, URL-шлях та вміст прикладних даних — усе після `ServerHello` зашифровано.

---

### Завдання 9. Порівняння TLS 1.2 та TLS 1.3

#### Виконані команди та файли захоплення

```bash
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -tls1_2 </dev/null
openssl s_client -connect www.wikipedia.org:443 -servername www.wikipedia.org -tls1_3 </dev/null
```

Окремо захоплені й відфільтровані потоки:
- TLS 1.2: [09-tls12.pcapng](tls-lab-06/09-tls12.pcapng) (20 кадрів, `tcp.stream == 0`)
- TLS 1.3: [09-tls13.pcapng](tls-lab-06/09-tls13.pcapng) (24 кадри, `tcp.stream == 0`)

#### Схема обміну повідомленнями TLS 1.2 (`09-tls12.pcapng`)

```text
Клієнт (62386)                                     Сервер (185.15.59.224:443)
  │ ─── #1–3 TCP 3-way Handshake (0.000–0.044 с) ─────────────────────▶ │
  │ ─── #4 ClientHello (SNI=www.wikipedia.org, 0.0446 с) ─────────────▶ │  ┐
  │ ◀── #5 ServerHello (TLS 1.2, ECDHE-ECDSA-AES256-GCM-SHA384, 0.0901) │  │ RTT 1
  │ ◀── #6–8 Certificate (відкритий!), ServerKeyExchange (secp384r1,    │  │
  │          ecdsa_secp256r1_sha256), ServerHelloDone (0.0902 с) ────── │  ┘
  │ ─── #12 ClientKeyExchange, ChangeCipherSpec, [Finished] (0.0953) ─▶ │  ┐
  │ ◀── #13 NewSessionTicket, ChangeCipherSpec, [Finished] (0.1411 с) ─ │  │ RTT 2
  │ ─── #15–20 Encrypted Alert + TCP FIN/ACK ─────────────────────────▶ │  ┘
```

#### Схема обміну повідомленнями TLS 1.3 (`09-tls13.pcapng`)

```text
Клієнт (62387)                                     Сервер (185.15.59.224:443)
  │ ─── #1–3 TCP 3-way Handshake (0.000–0.047 с) ─────────────────────▶ │
  │ ─── #4–5 ClientHello + key_share (X25519MLKEM768, x25519, 0.0472) ▶ │  ┐
  │ ◀── #7 ServerHello + key_share (X25519MLKEM768, 0.0916 с) ───────── │  │ RTT 1
  │        + ChangeCipherSpec (compat)                                  │  │ (серверний
  │        + [Encrypted: EncryptedExtensions, Certificate,              │  │  Finished
  │           CertificateVerify, Finished] (#7, #8, #10–12)             │  ┘  вже тут)
  │ ─── #15 ChangeCipherSpec (compat) + [Encrypted: Finished] (0.0952)▶ │  (клієнт може
  │ ◀── #18–24 [Encrypted: NewSessionTicket, close_notify] + FIN/ACK ── │   слати дані)
```

#### Порівняльна таблиця TLS 1.2 та TLS 1.3

| Ознака | TLS 1.2 (`09-tls12.pcapng`) | TLS 1.3 (`09-tls13.pcapng`) |
| :--- | :--- | :--- |
| **Cipher Suite** | `TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384` (`0xc02c`) | `TLS_AES_128_GCM_SHA256` (`0x1301`) |
| **Обмін ключами** | `ECDHE` на кривій `secp384r1` (`ServerKeyExchange` + `ClientKeyExchange`) | Гібридний `X25519MLKEM768` у розширенні `key_share` (`ClientHello` + `ServerHello`) |
| **Видимі повідомлення Handshake** | `ClientHello`, `ServerHello`, `Certificate`, `ServerKeyExchange`, `ServerHelloDone`, `ClientKeyExchange`, `ChangeCipherSpec`, `NewSessionTicket` | Лише `ClientHello`, `ServerHello` та сумісний `ChangeCipherSpec` |
| **Видимість `Certificate`** | **Видно у відкритому вигляді** (кадри `#6–8`, повний ланцюг із 4 сертифікатів) | **Приховано (зашифровано)** всередині записів із зовнішнім типом `Application Data` (кадри `#7–12`) |
| **Початок шифрування** | Після `ChangeCipherSpec` (кадри `#12` від клієнта і `#13` від сервера — на 2-му раунді) | Одразу після `ServerHello` (кадр `#7` — ще на 1-му раунді) |
| **Логічні раунди (RTT, без TCP)** | **2 RTT** до завершення handshake | **1 RTT** до отримання серверного `Finished` і можливості надсилати прикладні дані клієнта |
| **Виміряний час `CH → SH`** | `0.090100 - 0.044600 = 0.045500 с` (`45.50 мс`) | `0.091572 - 0.047175 = 0.044397 с` (`44.40 мс`) |

#### Висновок

TLS 1.3 суттєво покращує як швидкодію, так і приватність порівняно з TLS 1.2. Скорочення повного handshake з **2 RTT до 1 RTT** досягається завдяки надсиланню `key_share` уже в `ClientHello` та відмові від окремого обміну `ServerKeyExchange`/`ClientKeyExchange`. Шифрування всіх повідомлень одразу після `ServerHello` приховує сертифікат сервера (`Certificate`), підпис (`CertificateVerify`) та узгоджені розширення (`EncryptedExtensions`, зокрема ALPN) від пасивного спостерігача — у Wireshark ці записи мають зовнішній тип `Application Data (23)`, що не означає передавання відкритого або навіть HTTP-вмісту. Зафіксована різниця `CH → SH` (`45.50 мс` проти `44.40 мс`) відповідає одному мережевому RTT до вузла Wikimedia (~44–45 мс), однак робити загальний висновок про статистичну перевагу швидкості за одним одиничним виміром не можна (перевага TLS 1.3 полягає саме у зменшенні кількості логічних раундів до початку передавання прикладних даних: ~95 мс до клієнтського `Finished` у TLS 1.3 проти ~141 мс до серверного `Finished` у TLS 1.2).

---

## 4. Відповіді на контрольні запитання

### 1. Які властивості інформаційної безпеки забезпечує TLS?
TLS забезпечує три базові властивості: **конфіденційність** (симетричне шифрування каналу сеансовими ключами), **цілісність** (криптографічні теги автентифікації AEAD або HMAC виявляють будь-яку зміну/вставку/видалення байтів) та **автентифікацію** (обов’язкову автентифікацію сервера за сертифікатом X.509 і, за потреби, взаємну автентифікацію клієнта — mTLS).

### 2. Чим HTTPS відрізняється від HTTP?
HTTP передає запити, заголовки, cookies і тіло відповідей у відкритому тексті без перевірки справжності сервера. HTTPS — це той самий протокол HTTP, інкапсульований усередині захищеного каналу TLS (поверх TCP для HTTP/1.1 і HTTP/2 або поверх QUIC для HTTP/3), завдяки чому трафік захищено від прослуховування, підміни та спуфінгу сервера.

### 3. Яке призначення сертифіката X.509?
Сертифікат X.509 криптографічно пов’язує публічний ключ із ідентифікаторами суб’єкта (доменними іменами в `SAN`, організацією тощо), строком дії та допустимими операціями (`Key Usage` / `EKU`), засвідчуючи цей зв’язок цифровим підписом довіреного центру сертифікації (CA).

### 4. Як перевіряється справжність сертифіката сервера?
Клієнт перевіряє: (1) побудову ланцюга довіри до локально довіреного кореневого CA та криптографічну коректність підпису на кожній ланці; (2) актуальність строку дії (`Not Before ≤ now ≤ Not After`); (3) відповідність запитаного доменного імені записам у `SAN`; (4) обмеження `Basic Constraints` (`CA:TRUE`/`pathlen` для CA, `CA:FALSE` для leaf), `Key Usage` і `EKU` (`TLS Web Server Authentication`); (5) статус відкликання (CRL / OCSP / CRLSets) залежно від політики клієнта; (6) володіння сервером приватним ключем через перевірку підпису в `CertificateVerify` (TLS 1.3) або `ServerKeyExchange` (TLS 1.2).

### 5. Що таке ланцюг довіри?
Це ієрархічна послідовність сертифікатів від кінцевого сертифіката сервера через один або кілька проміжних центрів сертифікації (Intermediate CA) до довіреного кореневого центру сертифікації (Root CA / Trust Anchor), де кожен нижчий сертифікат підписаний приватним ключем вищого.

### 6. Чим кореневий CA відрізняється від проміжного?
Кореневий CA (Root CA) є самопідписаною точкою довіри, що зберігається локально у сховищі ОС/браузера; його приватний ключ тримають в ізольованому офлайн-середовищі (HSM) і використовують лише для підпису проміжних CA. Проміжний CA (Intermediate CA) підписаний кореневим (або іншим проміжним) CA, працює в онлайн-інфраструктурі та безпосередньо видає кінцеві сертифікати серверам — у разі його компрометації його можна відкликати без заміни кореневого сертифіката на мільярдах пристроїв.

### 7. Яке призначення SAN?
Розширення **Subject Alternative Name (SAN)** містить структурований перелік усіх DNS-імен, wildcard-шаблонів та IP-адрес, для яких дійсний сертифікат. Сучасні клієнти (браузери та OpenSSL) перевіряють ім’я хоста саме за SAN, ігноруючи застаріле поле `CN` за наявності SAN (а Chrome — взагалі вимагає SAN).

### 8. Чому самопідписаний сертифікат може не викликати довіри?
Оскільки будь-який зловмисник може створити самопідписаний сертифікат для будь-якого домену (наприклад, `wikipedia.org`), сам підпис не доводить, що власник ключа справді контролює домен. Доки такий сертифікат не додано явно як локальну точку довіри клієнта, побудувати ланцюг до довіреного CA неможливо.

### 9. Що таке Cipher Suite?
Це ідентифікатор узгодженого набору криптографічних алгоритмів для TLS-з’єднання. У TLS 1.2 він визначає обмін ключами, автентифікацію, шифрування та PRF/MAC (наприклад, `ECDHE-ECDSA-AES256-GCM-SHA384`). У TLS 1.3 він визначає лише AEAD-шифр та хеш для HKDF (наприклад, `TLS_AES_128_GCM_SHA256`), тоді як група обміну ключами та алгоритми підпису узгоджуються окремими розширеннями.

### 10. Яке призначення `ClientHello` та `ServerHello`?
`ClientHello` ініціює TLS Handshake і передає серверу пропозиції клієнта: підтримувані версії (`supported_versions`), набори шифрів, групи обміну ключами (та `key_share` у TLS 1.3), алгоритми підпису, випадкове число `ClientRandom`, ім’я хоста (`SNI`) і список протоколів (`ALPN`). `ServerHello` фіксує обрані сервером параметри з’єднання, `ServerRandom` та (у TLS 1.3) серверну частку ключа `key_share`.

### 11. Які основні відмінності TLS 1.2 і TLS 1.3?
TLS 1.3 скорочує повний handshake з 2 RTT до 1 RTT (та підтримує 0-RTT для відновлення), шифрує всі повідомлення Handshake після `ServerHello` (включно з `Certificate`), прибирає застарілі й вразливі алгоритми (статичний RSA key exchange без PFS, CBC-режими, SHA-1, RC4, 3DES, стиснення, renegotiation) та робить ефемерний обмін ключами (PFS) обов’язковим.

### 12. Чому `Certificate` у TLS 1.3 не видно без сеансових секретів?
У TLS 1.3 клієнт і сервер обмінюються частками ключів `key_share` уже в `ClientHello` та `ServerHello`, тому спільний секрет і ключі шифрування етапу Handshake (`handshake_traffic_secret`) обчислюються одразу після `ServerHello`. Усі наступні повідомлення, включно з `EncryptedExtensions`, `Certificate`, `CertificateVerify` та `Finished`, шифруються цими ключами і передаються в записах із зовнішнім типом `Application Data`.

### 13. Яке призначення SNI та ALPN?
**SNI (Server Name Indication)** передає в `ClientHello` ім’я запитаного хоста, щоб один сервер/IP-адреса з віртуальним хостингом міг обрати правильний сертифікат X.509 до завершення handshake (SNI не замінює перевірку SAN). **ALPN (Application-Layer Protocol Negotiation)** дозволяє клієнту й серверу узгодити прикладний протокол (наприклад, `h2` або `http/1.1`) прямо під час TLS Handshake без додаткових мережевих раундів.

### 14. За яких умов Wireshark може розшифрувати TLS?
За використання сучасного ефемерного обміну ключами (ECDHE / `X25519MLKEM768` із PFS) приватний ключ сервера не дає змоги розшифрувати перехоплений трафік. Wireshark може розшифрувати таке з’єднання лише за наявності файлу сеансових секретів у форматі **SSLKEYLOGFILE** (згенерованого клієнтом або сервером, наприклад через `openssl s_client -keylogfile ...` чи змінну середовища `SSLKEYLOGFILE` у браузері), підключеного в налаштуваннях `Preferences → Protocols → TLS → (Pre)-Master-Secret log filename`.

### 15. Як PFS захищає раніше встановлені з’єднання?
**Perfect Forward Secrecy (PFS)** забезпечується генерацією унікальних ефемерних (одноразових) ключів обміну (ECDHE / ML-KEM) для кожної сесії, які знищуються одразу після обчислення сеансових ключів. Довгостроковий приватний ключ сертифіката використовується лише для цифрового підпису (автентифікації), а не для виведення сеансового секрету. Тому навіть якщо зловмисник записував зашифрований трафік і згодом скомпрометував приватний ключ сервера, він не зможе відновити ефемерні секрети й розшифрувати минулі сесії.
