# GNU make predefines CC=cc; prefer gcc unless the caller overrides CC.
ifeq ($(origin CC),default)
CC := gcc
endif
CFLAGS ?= -O2 -Wall -Wextra
INCLUDES = -I../inc -I../../KF/inc
SRCS = test_mecanum_lqr.c ../src/mecanum_lqr.c
LDLIBS = -lm

ifeq ($(OS),Windows_NT)
EXE := .exe
RM_CMD = cmd /C "if exist test_lqr.exe del /Q test_lqr.exe & if exist test_lqr del /Q test_lqr"
else
EXE :=
RM_CMD = rm -f test_lqr
endif

TARGET := test_lqr$(EXE)

.PHONY: all run clean

all: $(TARGET)

$(TARGET): $(SRCS) ../inc/mecanum_lqr.h ../../KF/inc/mecanum_ekf.h
	$(CC) $(CFLAGS) $(INCLUDES) $(SRCS) $(LDLIBS) -o $@

run: $(TARGET)
	./$(TARGET)

clean:
	-$(RM_CMD)
