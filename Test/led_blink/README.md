# LED 闪烁测试（核心板 bring-up）

最小裸机测试：只配置 **PC13 = LED2**（高电平点亮），以 **1 Hz（亮 500ms / 灭 500ms）**
循环闪烁；用来确认核心板供电、复位、时钟（HSI 16 MHz）、GPIO 和 LED 本身正常。

- 不依赖 HAL、FreeRTOS、LVGL、SD、CAN；不初始化其它外设。
- 运行在复位默认时钟（HSI 16 MHz），用 SysTick 做 500ms 延时。
- 板级依据：[Docs/HardwarePinout.md](../../Docs/HardwarePinout.md)：
  `PC13 -> R13 -> LED2 -> GND`，高电平点亮。
- 这是独立固件，烧录后会**覆盖主固件**；测完用 `./flash.sh` 重新烧回 `build/Mangguo.elf`。

## 编译

```sh
# 在工程根目录，使用 CLion 自带 mingw32-make 或 Git Bash 的 make
mingw32-make -C Test/led_blink
```

产物：

- `Test/led_blink/build/led_blink.elf`
- `Test/led_blink/build/led_blink.hex`
- `Test/led_blink/build/led_blink.bin`

需要 `arm-none-eabi-gcc` 在 PATH 中。

## 烧录

### 方式 A：仓库自带 OpenOCD 脚本（ST-Link / CMSIS-DAP）

在 Git Bash 中：

```sh
./flash.sh --no-build -f Test/led_blink/build/led_blink.elf
```

或从 PowerShell 调用 Git Bash：

```powershell
& 'C:\Program Files\Git\bin\bash.exe' flash.sh --no-build -f Test/led_blink/build/led_blink.elf
```

或使用 Makefile 目标（`BASH` 按本机路径覆盖）：

```powershell
mingw32-make -C Test/led_blink flash BASH="C:/Program Files/Git/bin/bash.exe"
```

CMSIS-DAP / DAP-Link：`./flash.sh -i cmsis-dap --no-build -f Test/led_blink/build/led_blink.elf`。

### 方式 B：STM32CubeProgrammer

```sh
STM32_Programmer_CLI -c port=SWD -w Test/led_blink/build/led_blink.hex -v -rst
```

## 预期现象

- 上电后 **PC13 的 LED2 以约 1 Hz 闪烁**（亮 0.5s、灭 0.5s，持续循环）。
- 若 LED 不亮：先确认探针连接/烧录校验通过、核心板 3.3V 供电正常、LED2 方向（高有效）；
  也可用 SWD 看 `GPIOC->ODR` 的第 13 位是否在 0/1 之间变化。

## 备注

- 本测试的 PC13 配置与主固件 `Core/Src/gpio.c` 中的 `LED2` 一致（输出、初值低）。
- **2026-12-25 已上板验证**：使用 ST-Link（V2J37S7，`VID_0483:PID_3748`）通过
  `./flash.sh --no-build -f Test/led_blink/build/led_blink.elf` 烧录，`Verified OK`、
  返回 0；随后用 SWD 读 `GPIOC->ODR`（`0x40020814`），多次采样在 `0x00000000` 与
  `0x00002000`（bit13）之间变化，确认 PC13 在翻转；目标已复位运行，LED2 按约 1Hz 闪烁。
