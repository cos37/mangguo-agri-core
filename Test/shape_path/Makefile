ROOT := ../..
CC ?= gcc
CFLAGS ?= -O2 -std=c99 -Wall -Wextra -Werror

.PHONY: run run_path run_run clean

run: run_path run_run

run_path: test_shape_path.exe
	./test_shape_path.exe

run_run: test_shape_run.exe
	./test_shape_run.exe

test_shape_path.exe: test_shape_path.c $(ROOT)/BSP/Src/Board_ShapePath.c $(ROOT)/BSP/Inc/Board_ShapePath.h
	$(CC) $(CFLAGS) -I$(ROOT)/BSP/Inc test_shape_path.c $(ROOT)/BSP/Src/Board_ShapePath.c -lm -o $@

test_shape_run.exe: test_shape_run.c $(ROOT)/BSP/Src/Board_ControlTest.c \
                    $(ROOT)/BSP/Src/Board_ShapePath.c $(ROOT)/BSP/Inc/Board_ControlTest.h \
                    $(ROOT)/BSP/Inc/Board_ShapePath.h
	$(CC) $(CFLAGS) -I$(ROOT)/BSP/Inc -I$(ROOT)/Drivers/Emm42/inc -I../control_trace/mock \
		test_shape_run.c $(ROOT)/BSP/Src/Board_ControlTest.c $(ROOT)/BSP/Src/Board_ShapePath.c \
		-lm -o $@

clean:
	-rm -f test_shape_path.exe test_shape_run.exe
