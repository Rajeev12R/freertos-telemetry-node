CC ?= gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -O2 -Imain/include
TEST_CFLAGS = $(CFLAGS) -DUNIT_TEST
LDFLAGS = -pthread

SRCS = main/src/freertos_posix_sim.c main/src/telemetry_tasks.c

.PHONY: all test clean

all: build/telemetry_demo

build:
	mkdir -p build

build/telemetry_demo: $(SRCS) main/src/main.c | build
	$(CC) $(CFLAGS) $(SRCS) main/src/main.c $(LDFLAGS) -o $@

build/test_telemetry: $(SRCS) tests/test_telemetry.c | build
	$(CC) $(TEST_CFLAGS) $(SRCS) tests/test_telemetry.c $(LDFLAGS) -o $@

test: build/test_telemetry
	./build/test_telemetry

clean:
	rm -rf build
