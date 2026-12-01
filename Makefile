CC     ?= gcc
CFLAGS ?= -Wall -Wextra -std=gnu99 -O2

OBJS = main.o fs.o io.o

fs: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c fs.h io.h
	$(CC) $(CFLAGS) -c $< -o $@

test: fs
	sh tests/run_tests.sh ./fs

clean:
	rm -f fs $(OBJS) *.img

.PHONY: test clean
