CC ?= gcc
CFLAGS ?= -O2 -std=c99 -Wall -Wextra -Werror
INCLUDES = -I../../BSP/Inc
TARGET = test_chassis.exe

all: run

$(TARGET): test_chassis.c ../../BSP/Src/Board_Chassis.c
	$(CC) $(CFLAGS) $(INCLUDES) $^ -lm -o $@

run: $(TARGET)
	./$(TARGET)

clean:
	-rm -f $(TARGET)

.PHONY: all run clean
