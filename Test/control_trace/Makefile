ROOT := ../..
CFLAGS ?= -O2 -std=c99 -Wall -Wextra -Werror
CPPFLAGS += -Imock -I$(ROOT)/BSP/Inc -I$(ROOT)/Drivers/Emm42/inc \
            -I$(ROOT)/Drivers/LC307/inc -I$(ROOT)/Model/KF/inc -I$(ROOT)/Model/Lqr/inc
EKF := $(ROOT)/Model/KF/src/mecanum_ekf.c
CTRL := $(ROOT)/BSP/Src/Board_Control.c $(ROOT)/BSP/Src/Board_ControlTest.c \
        $(ROOT)/BSP/Src/Board_ShapePath.c

.PHONY: run
run:
	$(CC) $(CFLAGS) $(CPPFLAGS) test_control.c $(CTRL) $(EKF) $(ROOT)/Model/Lqr/src/mecanum_lqr.c -lm -o test_control.exe
	./test_control.exe
	$(CC) $(CFLAGS) $(CPPFLAGS) test_localization.c $(ROOT)/BSP/Src/Board_Localization.c $(EKF) $(ROOT)/Model/KF/src/mecanum_pos_ekf.c -lm -o test_localization.exe
	./test_localization.exe
