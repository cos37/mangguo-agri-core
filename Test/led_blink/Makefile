# Standalone LED blink test for the Mangguo core board.
# Build:  mingw32-make -C Test/led_blink
# Flash:  bash flash.sh --no-build -f Test/led_blink/build/led_blink.elf
#         (or: mingw32-make -C Test/led_blink flash)

PROJECT_ROOT := ../..

BUILD_DIR := build
TARGET    := led_blink

PREFIX    ?= arm-none-eabi-
CC        := $(PREFIX)gcc
AS        := $(PREFIX)gcc -x assembler-with-cpp
OBJCOPY   := $(PREFIX)objcopy
SIZE      := $(PREFIX)size
# On Windows, `bash` may resolve to the WSL stub. Override with:
#   BASH="C:/Program Files/Git/bin/bash.exe"
BASH      ?= bash

MCU       := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
DEFS      := -DSTM32F407xx
INCLUDES  := -I$(PROJECT_ROOT)/Core/Inc \
             -I$(PROJECT_ROOT)/Drivers/CMSIS/Device/ST/STM32F4xx/Include \
             -I$(PROJECT_ROOT)/Drivers/CMSIS/Include

CFLAGS    := $(MCU) $(DEFS) $(INCLUDES) -O2 -Wall -Wextra \
             -fdata-sections -ffunction-sections -g -gdwarf-2
ASFLAGS   := $(MCU) $(DEFS) $(INCLUDES) -O2 -Wall \
             -fdata-sections -ffunction-sections
LDFLAGS   := $(MCU) -specs=nano.specs -T$(PROJECT_ROOT)/STM32F407VETx_FLASH.ld \
             -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref -Wl,--gc-sections
LIBS      := -lc -lm -lnosys

OBJECTS   := $(BUILD_DIR)/main.o \
             $(BUILD_DIR)/system_stm32f4xx.o \
             $(BUILD_DIR)/startup_stm32f407xx.o

.PHONY: all clean flash

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).hex $(BUILD_DIR)/$(TARGET).bin

$(BUILD_DIR):
	mkdir $@

$(BUILD_DIR)/main.o: main.c | $(BUILD_DIR)
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/system_stm32f4xx.o: $(PROJECT_ROOT)/Core/Src/system_stm32f4xx.c | $(BUILD_DIR)
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/startup_stm32f407xx.o: $(PROJECT_ROOT)/startup_stm32f407xx.s | $(BUILD_DIR)
	$(AS) -c $(ASFLAGS) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) $(PROJECT_ROOT)/STM32F407VETx_FLASH.ld
	$(CC) $(OBJECTS) $(LDFLAGS) $(LIBS) -o $@
	$(SIZE) $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O binary -S $< $@

# Uses the repository's flash.sh (OpenOCD, auto-detects ST-Link/CMSIS-DAP).
# From Git Bash the default `bash` works; from PowerShell use:
#   BASH="C:/Program Files/Git/bin/bash.exe" mingw32-make -C Test/led_blink flash
flash: $(BUILD_DIR)/$(TARGET).elf
	$(BASH) $(PROJECT_ROOT)/flash.sh --no-build -f $(abspath $(BUILD_DIR)/$(TARGET).elf)

clean:
	powershell -NoProfile -Command "if (Test-Path '$(BUILD_DIR)') { Remove-Item -Recurse -Force '$(BUILD_DIR)' }"
