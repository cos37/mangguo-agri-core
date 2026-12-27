CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
INCLUDES = -I../inc
SRCS = test_mecanum_ekf.c ../src/mecanum_ekf.c

.PHONY: all run clean

all: test_ekf

test_ekf: $(SRCS) ../inc/mecanum_ekf.h
	$(CC) $(CFLAGS) $(INCLUDES) $(SRCS) -lm -o $@

run: test_ekf
	./test_ekf

clean:
	-rm -f test_ekf test_ekf.exe
