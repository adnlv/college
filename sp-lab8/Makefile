CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Wconversion -O2 -g
PTHREAD_FLAGS = -pthread
ASAN_FLAGS = -fsanitize=address,undefined
TSAN_FLAGS = -fsanitize=thread

TARGETS = lab8_1 lab8_2 lab8_3
DEBUG_TARGETS = lab8_1_debug lab8_2_debug lab8_3_debug
TSAN_TARGETS = lab8_2_tsan lab8_3_tsan

.PHONY: all debug tsan clean

all: $(TARGETS)

lab8_1: lab8_1.c
	$(CC) $(CFLAGS) $< -o $@

lab8_2: lab8_2.c
	$(CC) $(CFLAGS) $(PTHREAD_FLAGS) $< -o $@

lab8_3: lab8_3.c
	$(CC) $(CFLAGS) $(PTHREAD_FLAGS) $< -o $@

debug: $(DEBUG_TARGETS)

lab8_1_debug: lab8_1.c
	$(CC) $(CFLAGS) $(ASAN_FLAGS) $< -o $@

lab8_2_debug: lab8_2.c
	$(CC) $(CFLAGS) $(ASAN_FLAGS) $(PTHREAD_FLAGS) $< -o $@

lab8_3_debug: lab8_3.c
	$(CC) $(CFLAGS) $(ASAN_FLAGS) $(PTHREAD_FLAGS) $< -o $@

tsan: $(TSAN_TARGETS)

lab8_2_tsan: lab8_2.c
	$(CC) $(CFLAGS) $(TSAN_FLAGS) $(PTHREAD_FLAGS) $< -o $@

lab8_3_tsan: lab8_3.c
	$(CC) $(CFLAGS) $(TSAN_FLAGS) $(PTHREAD_FLAGS) $< -o $@

clean:
	rm -f $(TARGETS) $(DEBUG_TARGETS) $(TSAN_TARGETS)
