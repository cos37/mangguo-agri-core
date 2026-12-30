# Host-side tests for BSP/Src/Board_ShellFs.c (FatFs shell commands + editor).
# Uses an in-memory FatFs stub; no SD card, STM32 or FatFs source needed.
#   mingw32-make -C Test/shell_fs run
#   (or: gcc -std=c99 -O2 -Wall -Wextra -Werror -Istubs -I. -I../../BSP/Inc \
#          ../../BSP/Src/Board_ShellFs.c stub_fs.c stub_platform.c \
#          test_shell_fs.c -o test_shell_fs.exe && ./test_shell_fs.exe)
ROOT := ../..
CC ?= gcc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Werror
CPPFLAGS += -Istubs -I. -I$(ROOT)/BSP/Inc
SRCS := $(ROOT)/BSP/Src/Board_ShellFs.c \
        $(ROOT)/BSP/Inc/Board_ShellFs.h \
        $(ROOT)/BSP/Inc/Board_Shell.h \
        $(ROOT)/BSP/Inc/Board_Storage.h \
        $(ROOT)/BSP/Inc/Board_Sd.h \
        stubs/ff.h stubs/shell.h stub_fs.h stub_console.h \
        stub_fs.c stub_platform.c test_shell_fs.c

.PHONY: all run clean

all: test_shell_fs.exe

test_shell_fs.exe: $(SRCS)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(ROOT)/BSP/Src/Board_ShellFs.c stub_fs.c stub_platform.c test_shell_fs.c -o $@

run: test_shell_fs.exe
	./test_shell_fs.exe

clean:
	-rm -f test_shell_fs test_shell_fs.exe
