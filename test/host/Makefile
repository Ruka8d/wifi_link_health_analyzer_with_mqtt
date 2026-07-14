# Host unit tests for the pure logic modules (no ESP32 toolchain needed).
# Compiles the real source (../../main) against the stub headers in ./stubs.
CC       ?= cc
CFLAGS   ?= -std=c11 -Wall -Wextra -O0 -g
INCLUDES  = -I../../main -Istubs

TESTS = test_network_stats

all: $(TESTS)

test_network_stats: test_network_stats.c ../../main/network_stats.c
	$(CC) $(CFLAGS) $(INCLUDES) $^ -o $@

.PHONY: run clean
run: all
	@for t in $(TESTS); do echo "== $$t =="; ./$$t; done

clean:
	rm -f $(TESTS)
