# Host test for the controller firmware: compiles src/main.c natively against
# the stand-in headers in shim/ and runs the scenarios in test_main.c.
CC     ?= cc
CFLAGS ?= -std=gnu11 -Wall -Wno-unused-function -O1 \
         -Wno-unknown-warning-option -Wno-initializer-overrides -Wno-override-init

test_main: test_main.c ../src/main.c ../src/keymap.h ../src/protocol.h shim/*.h shim/*/*.h
	$(CC) $(CFLAGS) -Ishim -I../src -o $@ test_main.c

.PHONY: test clean
test: test_main
	./test_main

clean:
	rm -f test_main

.DEFAULT_GOAL := test
