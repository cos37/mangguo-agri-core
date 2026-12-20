# 智慧农装 核心板 / 底板 引脚映射（STM32F407VET6）

> **给写代码的 Agent：先读第 0、1、4 节，再按第 2 节查实现。**
>
> 数据来源：嘉立创 EDA 专业版工程「智慧农装」，2026-12-21 从 **原理图网表**
> 读取（核心板 = `核心板/Schematic1_1`，图页 P1、P2、P3；底板 = `底板/Schematic1`，
> 图页 CON、PWR）。读取依据是网表，不是猜引脚。若之后原理图改动，本表需要重新导出。
>
> 本文中的“核心板网络”= 核心板原理图上的网络名，“底板网络”= 底板原理图上的网络名。
> 两块板的设计位号会重复，引用时请带板名，例如“核心板 U3”“底板 U10”。
>
> **同步状态（2026-12-21）**：本文第 4.3 节和第 5 节中“当前 `.ioc` 仍是 PA12 / 旧 BSP 用
> PD3+PD4 / PB0 输出”等描述是**同步前**的差异记录，已按本表修复（CAN1_TX→PD1、LCD
> DC/RST/BL→PC4/PC5/PA6、PB0 输出移除、补齐 SPI1_TX DMA 等）。修复结果、CubeMX 生成方法与
> 仍待确认项见 [CubeMX_Sync_2026-12-21.md](CubeMX_Sync_2026-12-21.md)；以该同步说明和当前
> `Mangguo.ioc` 为准。

## 0. 先看结论（省时间）

1. **MCU**：核心板 `U3` = **STM32F407VET6**（LQFP-100）。核心板与底板用
   **J1 260P DDR4 SO-DIMM 金手指** 对插底板 **CN1 260P DDR4 SO-DIMM 座**
   （Foxconn AS0A826-H2SB-7H）。这是拿 DDR4 SO-DIMM 连接器当板对板连接器用，
   **不是 DDR4 内存总线**；核心板上没有 DDR4 内存。
2. **跨板接口**：260 针里实际只用了 **56 根信号 + 7 根 +5V + 7 根 GND**，
   其余针未连接。完整逐针表见第 1 节；MCU 100 针全表见第 2 节。
3. **核心板自带**：U5 LCD（SPI1）、SDCARD1 TF 卡（SDIO 4-bit）、SW1~SW3 三个按键、
   LED2（PC13，用户灯）、U4 CH340N（USB-C → USART1）、H1 6P 调试排针（SWD + USART1）、
   X1 8MHz 晶振、U1 HT7333（3.3V LDO）、U2 LM66200（USB VBUS / 底板 5V 自动选源）。
4. **底板提供**：HWT101（USART2）、3 路 4P 串口端子、2 路 CAN、3 个 I2C2 4P 排母
   （H1/H2/H3）、3 个 I2C1 6P 排母（H4/H5/H6；按用户说明 pin5=INT、pin6=SHUT
   用于 TOF050C，实际插哪个口待确认）、
   4 路舵机接口（TIM1 CH1~CH4）、4 路 12V 低边开关（CN5~CN8）、电源输入与降压。
5. **命名陷阱（必读）**：
   - 核心板网络 `TX1/RX1` = **USART1**（PA9/PA10，去 CH340N 和核心板 H1）；
   - 底板网络 `TXD1/RXD1` = **CAN1 收发器 U10**（PD1/PD0），**不是 USART1**；
   - 核心板/底板网络 `RXD2/TXD2` = **CAN2 收发器 U11**（PB12/PB13），**不是 USART2**；
   - 网络 `TX2/RX2` = **USART2**（PA2/PA3，去 HWT101）；
   - 核心板 `PD8/PD9` → 底板改名为 **`TX3/RX3`**（USART3，去 CN10）；
   - 底板 `PB10_I2C2_SCL` / `PB11_I2C2_SDA` 对应核心板 `PB10` / `PB11`；
   - 底板 `PB6_I2C1_SCL` / `PB7_I2C1_SDA` 对应核心板 `PB6` / `PB7`；
   - 核心板 `J1` 是 DDR4 金手指；底板的 `J1~J4` 是 **舵机接口**；
   - 核心板 `H1` 是 **SWD/调试排针**；底板的 `H1~H3` 是 **I2C2 4P 排母**；
   - 核心板 `U3` 是 MCU；底板 `U3` 是 12V 电源拨动开关；
   - 核心板 `R7/R8` 与底板 `R7/R8` 是不同器件（见各自章节）。

## 1. 核心板 J1 ↔ 底板 CN1（DDR4 260P）接口映射

只列实际有连接的针。两边同一针号的网络必须成对看。**底板网络列是底板上的实际网络名**，
与核心板不同名时就是“跨板改名”。没有列出的针在原理图中未连接（NC），不要使用。

| J1/CN1 针 | 核心板网络 | 底板网络 | MCU 引脚 / 端口 | 底板上接到 |
| --- | --- | --- | --- | --- |
| 86 | TX4 | TX4 | 23 / PA0 | CN2-4（UART4 TX） |
| 88 | RX4 | RX4 | 24 / PA1 | CN2-3（UART4 RX） |
| 90 | TX2 | TX2 | 25 / PA2 | U14-9（HWT101 RX） |
| 92 | RX2 | RX2 | 26 / PA3 | U14-10（HWT101 TX） |
| 108 | PE6 | PE6 | 5 / PE6 | CN1 引出，底板未用 |
| 109 | PB0 | PB0 | 35 / PB0 | H6-5（6P 排针 pin5） |
| 110 | PE5 | PE5 | 4 / PE5 | CN1 引出，底板未用 |
| 111 | PB1/TIM3_C4 | PB1/TIM3_C4 | 36 / PB1 | H5-5（6P 排针 pin5） |
| 112 | PE4 | PE4 | 3 / PE4 | CN1 引出，底板未用 |
| 113 | BOOT1 | BOOT1 | 37 / PB2-BOOT1 | H5-6（6P 排针 pin6） |
| 114 | PE3 | PE3 | 2 / PE3 | CN1 引出，底板未用 |
| 115 | PE7 | PE7 | 38 / PE7 | H4-6（6P 排针 pin6） |
| 116 | PE2 | PE2 | 1 / PE2 | CN1 引出，底板未用 |
| 117 | PE8 | PE8 | 39 / PE8 | H4-5（6P 排针 pin5） |
| 119 | PE9 | PE9 | 40 / PE9 | J1-1（舵机 1） |
| 121 | PE10 | PE10 | 41 / PE10 | H6-6（6P 排针 pin6） |
| 123 | PE11 | PE11 | 42 / PE11 | J2-1（舵机 2） |
| 125 | PE12 | PE12 | 43 / PE12 | CN1 引出，底板未用 |
| 127 | PE13 | PE13 | 44 / PE13 | J3-1（舵机 3） |
| 129 | PE14 | PE14 | 45 / PE14 | J4-1（舵机 4） |
| 131 | PE15 | PE15 | 46 / PE15 | CN1 引出，底板未用 |
| 133 | PB10 | PB10_I2C2_SCL | 47 / PB10 | H1/H2/H3-4（I2C2 SCL） |
| 135 | PB11 | PB11_I2C2_SDA | 48 / PB11 | H1/H2/H3-3（I2C2 SDA） |
| 173 | RXD2 | RXD2 | 51 / PB12 | U11-4（CAN2 收发器 RXD） |
| 175 | TXD2 | TXD2 | 52 / PB13 | U11-1（CAN2 收发器 TXD） |
| 177 | PB14 | PB14 | 53 / PB14 | CN1 引出，底板未用 |
| 179 | PB15 | PB15 | 54 / PB15 | CN1 引出，底板未用 |
| 181 | PD8 | TX3 | 55 / PD8 | CN10-4（USART3 TX） |
| 183 | PD9 | RX3 | 56 / PD9 | CN10-3（USART3 RX） |
| 185 | PD10 | PD10 | 57 / PD10 | CN1 引出，底板未用 |
| 187 | PD11 | PD11 | 58 / PD11 | CN1 引出，底板未用 |
| 189 | PD12 | PD12 | 59 / PD12 | CN1 引出，底板未用 |
| 191 | PD13 | PD13 | 60 / PD13 | CN1 引出，底板未用 |
| 193 | PD14 | PD14 | 61 / PD14 | CN1 引出，底板未用 |
| 195 | PD15 | PD15 | 62 / PD15 | CN1 引出，底板未用 |
| 197 | TX6 | TX6 | 63 / PC6 | CN9-4（USART6 TX） |
| 199 | RX6 | RX6 | 64 / PC7 | CN9-3（USART6 RX） |
| 201 | PA8 | PA8 | 67 / PA8 | CN1 引出，底板未用 |
| 205 | PA11 | PA11 | 70 / PA11 | CN1 引出，底板未用 |
| 207 | PA12 | PA12 | 71 / PA12 | CN1 引出，底板未用 |
| 209 | PD3 | PD3 | 84 / PD3 | CN1 引出，底板未用 |
| 211 | PD4 | PD4 | 85 / PD4 | CN1 引出，底板未用 |
| 212 | RXD1 | RXD1 | 81 / PD0 | U10-4（CAN1 收发器 RXD） |
| 213 | PD5 | PD5 | 86 / PD5 | CN1 引出，底板未用 |
| 214 | TXD1 | TXD1 | 82 / PD1 | U10-1（CAN1 收发器 TXD） |
| 215 | PD6 | PD6 | 87 / PD6 | CN1 引出，底板未用 |
| 216 | PB8 | PB8 | 95 / PB8 | R9→Q3 栅极→CN7-2（12V 低边开关） |
| 217 | PD7 | PD7 | 88 / PD7 | CN1 引出，底板未用 |
| 218 | PB9 | PB9 | 96 / PB9 | R10→Q4 栅极→CN8-2（12V 低边开关） |
| 219 | PB3 | PB3 | 89 / PB3 | CN1 引出，底板未用 |
| 220 | PE0 | PE0 | 97 / PE0 | R8→Q2 栅极→CN6-2（12V 低边开关） |
| 221 | PB4 | PB4 | 90 / PB4 | CN1 引出，底板未用 |
| 222 | PE1 | PE1 | 98 / PE1 | R7→Q1 栅极→CN5-2（12V 低边开关） |
| 223 | PB5 | PB5 | 91 / PB5 | CN1 引出，底板未用 |
| 225 | PB6 | PB6_I2C1_SCL | 92 / PB6 | H4/H5/H6-4（I2C1 SCL） |
| 227 | PB7 | PB7_I2C1_SDA | 93 / PB7 | H4/H5/H6-3（I2C1 SDA） |
| 229,231,...,241 | +5V_IN | +5V | — | 底板 +5V 轨，经 7 针给核心板供电 |
| 230,232,...,242 | GND | GND | — | 公共地，7 针 |

补充：

- **J1-2** 在核心板上是单端网络 `$2N2`，底板 CN1-2 未连接，不属于跨板接口。
- 7 根 +5V 是 **底板 +5V 轨 → 核心板 `+5V_IN`**（供 LM66200，再给核心板 3.3V LDO）。
  核心板的 +3.3V 不经过连接器反送底板；底板自己的 +3.3V（AMS1117）也不给核心板。
- **181/183 正是用户举的例子**：核心板 `PD8/PD9` → 底板 `TX3/RX3`（USART3，CN10）。
- `CN1`/`J1` 的 260 针编号按 SO-DIMM 定义；底板 7 根 +5V 在 229~241 的奇数针，
  7 根 GND 在 230~242 的偶数针。

## 2. STM32F407VET6（核心板 U3）100 针全映射

列含义：

- **引脚**：LQFP-100 封装引脚号（1~100）。
- **端口**：MCU 端口名。`PA0`…`PE15` 之外的 `VDD/VSS/VBAT/NRST/BOOT0/VCAP_x` 是电源/系统脚。
- **核心板网络**：核心板原理图网络名（`U3-x` 的 net）。空白 = 没有网络（NC）。
- **经 DDR4 针**：该网络经过 J1/CN1 的针号；空白 = 只存在核心板内部。
- **底板网络**：经连接器后在底板上的网络名；空白 = 没有跨板。
- **底板去向**：该网络在底板上最终接到的器件/端子。
- **代码用途 / 备注**：外设、复用功能、方向、特殊注意点。

> 引脚号与端口名的对应按 STM32F407VET6 LQFP-100；图页符号的可见引脚列表未返回
> 1~5、38~46 等部分 I/O，但网表有连接，已按数据手册补全。VCAP_1/VCAP_2 的 2.2µF
> 电容在 C9/C24；BOOT0(94) 在核心板接地；VBAT(6) 见第 5 节风险。

| 引脚 | 端口 | 核心板网络 | 经 DDR4 针 | 底板网络 | 底板去向 | 代码用途 / 备注 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | PE2 | PE2 | 116 | PE2 | CN1 引出，底板未用 | PE2，仅经 DDR4 引出 |
| 2 | PE3 | PE3 | 114 | PE3 | CN1 引出，底板未用 | PE3，仅经 DDR4 引出 |
| 3 | PE4 | PE4 | 112 | PE4 | CN1 引出，底板未用 | PE4，仅经 DDR4 引出 |
| 4 | PE5 | PE5 | 110 | PE5 | CN1 引出，底板未用 | PE5，仅经 DDR4 引出 |
| 5 | PE6 | PE6 | 108 | PE6 | CN1 引出，底板未用 | PE6，仅经 DDR4 引出 |
| 6 | VBAT | VBAT |  |  |  | VBAT 网络只有 U3-6，未见接 3.3V/电池/去耦（需硬件确认） |
| 7 | PC13 | PC13 |  |  |  | PC13 → R13 → LED2 → GND（核心板用户灯，按原理图为高有效） |
| 8 | PC14-OSC32_IN | OSC32_IN |  |  |  | OSC32_IN，未接 32.768kHz 晶振，未引到底板 |
| 9 | PC15-OSC32_OUT | OSC32_OUT |  |  |  | OSC32_OUT，同上 |
| 10 | VSS | GND |  | GND | 底板 GND | VSS |
| 11 | VDD | +3.3V |  |  |  | VDD |
| 12 | PH0-OSC_IN | OSC_IN |  |  |  | OSC_IN → X1（8MHz）+ C14 负载电容 |
| 13 | PH1-OSC_OUT | OSC_OUT |  |  |  | OSC_OUT → X1 + C15 |
| 14 | NRST | NRST |  |  |  | NRST：SW5 复位键 + R1 上拉 + C13 电容 |
| 15 | PC0 | KEY1 |  |  |  | KEY1：SW1 + R9 上拉 + C25（低有效） |
| 16 | PC1 | KEY2 |  |  |  | KEY2：SW2 + R10 上拉 + C26（低有效） |
| 17 | PC2 | KEY3 |  |  |  | KEY3：SW3 + R11 上拉 + C30（低有效） |
| 18 | PC3 |  |  |  |  | PC3 未连接 |
| 19 | VDD | +3.3V |  |  |  | VDD |
| 20 | VSSA | GND |  | GND | 底板 GND | VSSA/GND |
| 21 | VREF+ | VDDA |  |  |  | VREF+ 与 VDDA 直接相连 |
| 22 | VDDA | VDDA |  |  |  | VDDA：+3.3V 经 L1 磁珠，C17/C7 去耦 |
| 23 | PA0 | TX4 | 86 | TX4 | CN2-4（UART4 TX） | UART4_TX（AF8） |
| 24 | PA1 | RX4 | 88 | RX4 | CN2-3（UART4 RX） | UART4_RX（AF8） |
| 25 | PA2 | TX2 | 90 | TX2 | U14-9（HWT101 RX） | USART2_TX（AF7） |
| 26 | PA3 | RX2 | 92 | RX2 | U14-10（HWT101 TX） | USART2_RX（AF7） |
| 27 | VSS | GND |  | GND | 底板 GND | VSS |
| 28 | VDD | +3.3V |  |  |  | VDD |
| 29 | PA4 | SPI_CS |  |  |  | SPI1_NSS，LCD CS（U5-7） |
| 30 | PA5 | SPI_SCK |  |  |  | SPI1_SCK，LCD SCL（U5-4） |
| 31 | PA6 | PA6 |  |  |  | GPIO：经 Q1 低边开关控制 LCD 背光 LEDK（U5-11） |
| 32 | PA7 | SPI_SDA |  |  |  | SPI1_MOSI，LCD SDA（U5-3） |
| 33 | PC4 | PC4/LCD_DC |  |  |  | GPIO：LCD DC/RS（U5-5） |
| 34 | PC5 | PC5/LCD_RST |  |  |  | GPIO：LCD RST/RES（U5-6） |
| 35 | PB0 | PB0 | 109 | PB0 | H6-5（6P 排针 pin5） | 经 DDR4 到 H6-5（6P 排针 pin5） |
| 36 | PB1 | PB1/TIM3_C4 | 111 | PB1/TIM3_C4 | H5-5（6P 排针 pin5） | 经 DDR4 到 H5-5（6P 排针 pin5），可复用 TIM3_CH4 |
| 37 | PB2-BOOT1 | BOOT1 | 113 | BOOT1 | H5-6（6P 排针 pin6） | BOOT1（PB2），经 DDR4 到 H5-6；BOOT0 已接地，故复位后作 GPIO 用 |
| 38 | PE7 | PE7 | 115 | PE7 | H4-6（6P 排针 pin6） | 经 DDR4 到 H4-6（6P 排针 pin6） |
| 39 | PE8 | PE8 | 117 | PE8 | H4-5（6P 排针 pin5） | 经 DDR4 到 H4-5（6P 排针 pin5） |
| 40 | PE9 | PE9 | 119 | PE9 | J1-1（舵机 1） | TIM1_CH1，经 DDR4 到底板 J1-1（舵机 1） |
| 41 | PE10 | PE10 | 121 | PE10 | H6-6（6P 排针 pin6） | 经 DDR4 到 H6-6（6P 排针 pin6） |
| 42 | PE11 | PE11 | 123 | PE11 | J2-1（舵机 2） | TIM1_CH2，经 DDR4 到底板 J2-1（舵机 2） |
| 43 | PE12 | PE12 | 125 | PE12 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用；可复用 TIM1_CH3N |
| 44 | PE13 | PE13 | 127 | PE13 | J3-1（舵机 3） | TIM1_CH3，经 DDR4 到底板 J3-1（舵机 3） |
| 45 | PE14 | PE14 | 129 | PE14 | J4-1（舵机 4） | TIM1_CH4，经 DDR4 到底板 J4-1（舵机 4） |
| 46 | PE15 | PE15 | 131 | PE15 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 47 | PB10 | PB10 | 133 | PB10_I2C2_SCL | H1/H2/H3-4（I2C2 SCL） | I2C2_SCL（AF4）；底板网络改名 PB10_I2C2_SCL |
| 48 | PB11 | PB11 | 135 | PB11_I2C2_SDA | H1/H2/H3-3（I2C2 SDA） | I2C2_SDA（AF4）；底板网络改名 PB11_I2C2_SDA |
| 49 | VCAP_1 | $1N425 |  |  |  | VCAP_1，C9（2.2µF）到 GND |
| 50 | VDD | +3.3V |  |  |  | VDD |
| 51 | PB12 | RXD2 | 173 | RXD2 | U11-4（CAN2 收发器 RXD） | CAN2_RX（AF9）；核心板网络名 RXD2（不是串口！） |
| 52 | PB13 | TXD2 | 175 | TXD2 | U11-1（CAN2 收发器 TXD） | CAN2_TX（AF9）；核心板网络名 TXD2（不是串口！） |
| 53 | PB14 | PB14 | 177 | PB14 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 54 | PB15 | PB15 | 179 | PB15 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 55 | PD8 | PD8 | 181 | TX3 | CN10-4（USART3 TX） | USART3_TX（AF7）；底板网络改名 TX3 |
| 56 | PD9 | PD9 | 183 | RX3 | CN10-3（USART3 RX） | USART3_RX（AF7）；底板网络改名 RX3 |
| 57 | PD10 | PD10 | 185 | PD10 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 58 | PD11 | PD11 | 187 | PD11 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 59 | PD12 | PD12 | 189 | PD12 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用（可 TIM4_CH1） |
| 60 | PD13 | PD13 | 191 | PD13 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用（可 TIM4_CH2） |
| 61 | PD14 | PD14 | 193 | PD14 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用（可 TIM4_CH3） |
| 62 | PD15 | PD15 | 195 | PD15 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用（可 TIM4_CH4） |
| 63 | PC6 | TX6 | 197 | TX6 | CN9-4（USART6 TX） | USART6_TX（AF8） |
| 64 | PC7 | RX6 | 199 | RX6 | CN9-3（USART6 RX） | USART6_RX（AF8） |
| 65 | PC8 | PC8 |  |  |  | SDIO_D0，SD 卡 DAT0（SDCARD1-7） |
| 66 | PC9 | PC9 |  |  |  | SDIO_D1，SD 卡 DAT1（SDCARD1-8） |
| 67 | PA8 | PA8 | 201 | PA8 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 68 | PA9 | TX1 |  |  |  | USART1_TX（AF7）；接 CH340N RXD（U4-7）和核心板 H1-5 |
| 69 | PA10 | RX1 |  |  |  | USART1_RX（AF7）；接 CH340N TXD（U4-6）和核心板 H1-6 |
| 70 | PA11 | PA11 | 205 | PA11 | CN1 引出，底板未用 | MCU USB_OTG_FS_DM 功能未用；仅经 DDR4 引出，未接 Type-C |
| 71 | PA12 | PA12 | 207 | PA12 | CN1 引出，底板未用 | MCU USB_OTG_FS_DP 功能未用；仅经 DDR4 引出，未接 Type-C |
| 72 | PA13 | SWDIO |  |  |  | SWDIO/SWD（AF0），接核心板 H1-2 |
| 73 | VCAP_2 | $1N434 |  |  |  | VCAP_2，C24（2.2µF）到 GND |
| 74 | VSS | GND |  | GND | 底板 GND | VSS |
| 75 | VDD | +3.3V |  |  |  | VDD |
| 76 | PA14 | SWCLK |  |  |  | SWCLK/SWD（AF0），接核心板 H1-3 |
| 77 | PA15 | PA15 |  |  |  | SD 卡检测 CD：PA15 → R8 → SDCARD1-9（建议内部上拉） |
| 78 | PC10 | PC10 |  |  |  | SDIO_D2，SD 卡 DAT2（SDCARD1-1） |
| 79 | PC11 | PC11 |  |  |  | SDIO_D3，SD 卡 DAT3（SDCARD1-2） |
| 80 | PC12 | PC12 |  |  |  | SDIO_CK，SD 卡 CLK（SDCARD1-5） |
| 81 | PD0 | RXD1 | 212 | RXD1 | U10-4（CAN1 收发器 RXD） | CAN1_RX（AF9）；核心板网络名 RXD1（不是串口！） |
| 82 | PD1 | TXD1 | 214 | TXD1 | U10-1（CAN1 收发器 TXD） | CAN1_TX（AF9）；核心板网络名 TXD1（不是串口！） |
| 83 | PD2 | PD2 |  |  |  | SDIO_CMD，SD 卡 CMD（SDCARD1-3） |
| 84 | PD3 | PD3 | 209 | PD3 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 85 | PD4 | PD4 | 211 | PD4 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 86 | PD5 | PD5 | 213 | PD5 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用；可 USART2_TX 重映射 |
| 87 | PD6 | PD6 | 215 | PD6 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用；可 USART2_RX 重映射 |
| 88 | PD7 | PD7 | 217 | PD7 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 89 | PB3 | PB3 | 219 | PB3 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用；JTDO/SWO |
| 90 | PB4 | PB4 | 221 | PB4 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用；NJTRST |
| 91 | PB5 | PB5 | 223 | PB5 | CN1 引出，底板未用 | 经 DDR4 引出，底板未用 |
| 92 | PB6 | PB6 | 225 | PB6_I2C1_SCL | H4/H5/H6-4（I2C1 SCL） | I2C1_SCL（AF4）；底板网络改名 PB6_I2C1_SCL |
| 93 | PB7 | PB7 | 227 | PB7_I2C1_SDA | H4/H5/H6-3（I2C1 SDA） | I2C1_SDA（AF4）；底板网络改名 PB7_I2C1_SDA |
| 94 | BOOT0 | GND |  | GND | 底板 GND | BOOT0 接 GND（从主 Flash 启动） |
| 95 | PB8 | PB8 | 216 | PB8 | R9→Q3 栅极→CN7-2（12V 低边开关） | 经 DDR4 到 R9 → Q3 栅极 → CN7-2（低边开关控制） |
| 96 | PB9 | PB9 | 218 | PB9 | R10→Q4 栅极→CN8-2（12V 低边开关） | 经 DDR4 到 R10 → Q4 栅极 → CN8-2（低边开关控制） |
| 97 | PE0 | PE0 | 220 | PE0 | R8→Q2 栅极→CN6-2（12V 低边开关） | 经 DDR4 到 R8 → Q2 栅极 → CN6-2（低边开关控制） |
| 98 | PE1 | PE1 | 222 | PE1 | R7→Q1 栅极→CN5-2（12V 低边开关） | 经 DDR4 到 R7 → Q1 栅极 → CN5-2（低边开关控制） |
| 99 | VSS | GND |  | GND | 底板 GND | VSS |
| 100 | VDD | +3.3V |  |  |  | VDD |

### 2.1 由第 2 节可直接得到的“代码动作”

- 所有 **只经 DDR4 引出但在底板未用** 的脚（第 2 节“底板去向 = CN1 引出，底板未用”）
  在本板没有固定功能，**不要当成已有外设**；用之前必须有人补线并改板。
- **不要碰**：`PB12/PB13`（CAN2）、`PD0/PD1`（CAN1）、`PB6/PB7`（I2C1）、
  `PB10/PB11`（I2C2）、底板的 `H4~H6`/`H1~H3` 共用总线，均不可再分配为其它外设。
- `PD8/PD9`（USART3）和 `PC6/PC7`（USART6）、`PA0/PA1`（UART4）在底板上是
  4P 串口端子；`PA2/PA3`（USART2）已经固定给 HWT101，**不要再把 USART2 重映射到 PD5/PD6**
  （PD5/PD6 只引到底板、未接器件）。
- `PA11/PA12` 的 native USB（USB_OTG_FS）**没有接到 Type-C**；Type-C 的 D+/D- 接的是
  CH340N。PA11/PA12 只经 DDR4 引出到底板且底板未用。
- `PB8/PB9`、`PE0/PE1` 是底板的四路低边开关控制脚，不是 CAN/串口。

## 3. 按外设归类（接线与方向）

### 3.1 串口 / UART

| 外设 | MCU TX | MCU RX | 备注 | 对外接口 / 器件 |
| --- | --- | --- | --- | --- |
| USART1 | PA9 (AF7) | PA10 (AF7) | 核心板网络 `TX1/RX1`；**不出到 DDR4** | 核心板 U4 CH340N（RXD←PA9、TXD→PA10，3.3V 供电）和核心板 H1-5/H1-6；USB-C 即此串口 |
| USART2 | PA2 (AF7) | PA3 (AF7) | 核心板网络 `TX2/RX2`；底板同名 | 底板 U14 HWT101：模块 RX（U14-9）←TX2、模块 TX（U14-10）→RX2；+3.3V |
| USART3 | PD8 (AF7) | PD9 (AF7) | 核心板网络 `PD8/PD9`；**底板改名 `TX3/RX3`** | 底板 CN10（pin4=TX，pin3=RX，pin1=+5V，pin2=GND） |
| UART4 | PA0 (AF8) | PA1 (AF8) | 网络 `TX4/RX4` | 底板 CN2（pin4=TX，pin3=RX，pin1=+5V，pin2=GND） |
| USART6 | PC6 (AF8) | PC7 (AF8) | 网络 `TX6/RX6` | 底板 CN9（pin4=TX，pin3=RX，pin1=+5V，pin2=GND） |

- 端子方向以 MCU 为准：`TX` 针是 MCU 发，接外部设备 RX；`RX` 针是 MCU 收，接外部设备 TX。
- **CH340N 的 USB-C 只是 USART1 的 USB 转串口**。核心板 BOOT0 固定接地、CH340N 的
  DTR/RTS 没接，**不能用它拉 BOOT0 进系统 bootloader**；烧录用核心板 H1 的 SWD。
- HWT101 用 USART2；旧工程的 HWT101 解析库还没绑定串口，下一步就绑这里。
- K230 在本原理图里没有专用连接器；底板的 CN2/CN9/CN10 是现成的 4P 串口物理候选，
  但用哪一路必须和 K230 队友确认（USART2 已被 HWT101 占用）。

### 3.2 CAN

| 总线 | MCU RX | MCU TX | 核心板网络 | 底板网络 | 收发器 / 端子 |
| --- | --- | --- | --- | --- | --- |
| CAN1 | PD0 (AF9) | PD1 (AF9) | `RXD1 / TXD1`（别和 USART1 的 `TX1/RX1` 混） | 同名 `RXD1 / TXD1` | U10 TJA1050：pin4=RXD、pin1=TXD；CN3（pin1=CANL，pin2=CANH） |
| CAN2 | PB12 (AF9) | PB13 (AF9) | `RXD2 / TXD2` | 同名 | U11 TJA1050：pin4=RXD、pin1=TXD；CN4（pin1=CANL，pin2=CANH） |

- CANH/CANL 到 U10/U11 的 pin7/pin6；U10/U11 的 VCC 是 **+5V**（底板 U4 XL1509 供）。
- 两路 CAN 的 pin5（VREF）分别接 R15/R16 与 R17/R18 的中点，中点对 GND 有 C32/C37
  （0.1µF）——是 CAN 的分裂终端接法，**R15~R18 的实际阻值请以 BOM 为准**，
  做总线联调时先量一下；不要在外设上重复接 120Ω。
- **当前 [Mangguo.ioc](../Mangguo.ioc) 的 CAN1_TX 仍是 PA12**，而本板 CAN1_TX 是 **PD1**；
  这是已知的不一致，固件适配时必须改（否则 CAN1 发不出去）。CAN1_RX=PD0、CAN2 两脚已经一致。

### 3.3 I2C

| 总线 | MCU SCL | MCU SDA | 核心板网络 | 底板网络 | 对外排母 |
| --- | --- | --- | --- | --- | --- |
| I2C1 | PB6 (AF4) | PB7 (AF4) | `PB6/PB7` | `PB6_I2C1_SCL / PB7_I2C1_SDA` | 底板 H4/H5/H6（3 个 6P，同一总线并联） |
| I2C2 | PB10 (AF4) | PB11 (AF4) | `PB10/PB11` | `PB10_I2C2_SCL / PB11_I2C2_SDA` | 底板 H1/H2/H3（3 个 4P，同一总线并联） |

- 原理图上 **I2C1/I2C2 都没有外置上拉电阻**。传感器模块若不带，需要加 3.3V 上拉
  （或开 MCU 内部上拉，但长线/高速时还是建议外部 2.2k~4.7k）。
- 排母 pin1 是 **+5V**、pin2 是 GND；I2C 信号是 MCU 的 3.3V 域。接 3.3V 器件时
  不要把模块的 I2C 上拉接到排母 +5V（除非模块有电平转换），先确认模块供电与上拉。
- 同一个总线上挂多个 TOF050C 时注意 I2C 地址冲突；可用各自的 SHUT 做上电/地址分配时序。

### 3.4 SPI1 / LCD（核心板 U5）

| 信号 | MCU 引脚 | 网络 | 接到 |
| --- | --- | --- | --- |
| CS | PA4 | `SPI_CS` | U5-7（片选，软件 GPIO 片选；当前 `.ioc` 也把 PA4 配成 GPIO_Output） |
| SCK | PA5 (SPI1_SCK, AF5) | `SPI_SCK` | U5-4 |
| MOSI/SDA | PA7 (SPI1_MOSI, AF5) | `SPI_SDA` | U5-3 |
| DC/RS | PC4 | `PC4/LCD_DC` | U5-5（RS） |
| RST | PC5 | `PC5/LCD_RST` | U5-6（RES） |
| 背光 | PA6 | `PA6` | Q1 栅极；Q1 漏极接 U5-11（LEDK），U5-12（LEDA）经 R2 接 +3.3V |

- LCD 型号 `HS096T01H13`，VCC=3.3V（U5-10）；SPI1 的 MISO 不用（PA6 被用作背光开关）。
- **旧 BSP 把 LCD_DC 和背光合在 PD3、RST 在 PD4**；新板是 **DC=PC4、RST=PC5、
  背光=PA6，彼此独立**。旧 `Board_Lcd.c` / `main.h` 的 `LCD_DC_BL_*`、`LCD_RST_*`
  不能直接照搬，必须拆开重配（否则编译也会因宏不存在而失败）。
- 背光极性：PA6 高 → Q1 导通（N-MOS 低边）→ LEDK 接地 → 背光亮；PA6 低 → 关。

### 3.5 SDIO / TF 卡（核心板 SDCARD1）

| SDIO | MCU | 卡座引脚 |
| --- | --- | --- |
| D0 | PC8 (AF12) | SDCARD1-7（DAT0） |
| D1 | PC9 (AF12) | SDCARD1-8（DAT1） |
| D2 | PC10 (AF12) | SDCARD1-1（DAT2） |
| D3 | PC11 (AF12) | SDCARD1-2（CD/DAT3） |
| CLK | PC12 (AF12) | SDCARD1-5（CLK） |
| CMD | PD2 (AF12) | SDCARD1-3（CMD） |
| CD | PA15（GPIO 输入，内部上拉） | PA15 → R8 → SDCARD1-9（CD）；低=插卡 |
| 供电 | +3.3V | SDCARD1-4（VDD）；6/10~13=GND |

- PA15 是旧工程里的 `SD_CD`（`.ioc` 里 `GPIO_PullUp` 一致）。卡检测是低有效；
  R8 的具体阻值图页未标，若插卡检测不稳定，先确认 R8 与卡座 CD 的接触。
- 旧 `Board_Sd.c` 的 SDIO 引脚与本表一致，可保留；不要和 SPI1 混用。

### 3.6 调试 / 下载 / 时钟 / 复位 / 按键 / LED

**核心板 H1（6P，调试/串口）**

| H1 脚 | 网络 | 说明 |
| --- | --- | --- |
| 1 | +5V | 核心板 +5V（LM66200 输出）；接调试器时注意不要外部反灌 |
| 2 | SWDIO | PA13 |
| 3 | SWCLK | PA14 |
| 4 | GND | |
| 5 | TX1 | USART1_TX（PA9，MCU 发）→ 接调试器 RX |
| 6 | RX1 | USART1_RX（PA10，MCU 收）→ 接调试器 TX |

- 烧录/调试：SWD（H1-2/H1-3）；BOOT0 在核心板接地、BOOT1 在底板 H5-6，
  正常从主 Flash 启动。串口日志：USART1（USB-C 的 CH340N 或 H1-5/6）。
- 时钟：X1=8MHz 接 PH0/PH1（OSC_IN/OSC_OUT，C14/C15 负载）；`HSE_VALUE=8000000`。
  PC14/PC15 的 OSC32_IN/OSC32_OUT **未接 32.768kHz 晶振**，也没引到底板；如要用 LSE
  需另加晶振。
- 复位：NRST 由 SW5 复位键、R1（10k 上拉到 3.3V）、C13 组成。
- 按键（核心板）：KEY1=PC0（SW1）、KEY2=PC1（SW2）、KEY3=PC2（SW3）；均 R9/R10/R11
  上拉到 3.3V，按下接地（低有效），并各带 C25/C26/C30 去抖/滤波。
- LED：LED2 接 PC13（R13 串联，阴极接地），PC13 高=亮；LED1 为 +3.3V 经 R12 的电源灯，
  不由 GPIO 控制。
- PC13 属 RTC/备份域，驱动能力有限；若 R13 阻值偏小会影响备份域，实物调试时留意。

### 3.7 底板排母 / 端子

**底板 H1、H2、H3（3 个 4P，I2C2，预留其它传感器）**

| 脚 | 连接 | 说明 |
| --- | --- | --- |
| 1 | +5V | 底板 XL1509 的 +5V |
| 2 | GND | |
| 3 | `PB11_I2C2_SDA` → PB11 | I2C2 SDA（注意：SDA 在 pin3） |
| 4 | `PB10_I2C2_SCL` → PB10 | I2C2 SCL（注意：SCL 在 pin4） |

三个 4P 排母的对应引脚完全并联，都属于 I2C2；**没有上拉电阻**（见 3.3）。

**底板 H4、H5、H6（3 个 6P，I2C1，其中 pin5 = INT、pin6 = SHUT）**

| 排母 | pin1 | pin2 | pin3 (SDA) | pin4 (SCL) | pin5（按用户说明 = TOF050C **INT**） | pin6（按用户说明 = TOF050C **SHUT**） |
| --- | --- | --- | --- | --- | --- | --- |
| H4 | +5V | GND | `PB7_I2C1_SDA` → PB7 | `PB6_I2C1_SCL` → PB6 | **PE8** | **PE7** |
| H5 | +5V | GND | `PB7_I2C1_SDA` → PB7 | `PB6_I2C1_SCL` → PB6 | **PB1** | **PB2 / BOOT1** |
| H6 | +5V | GND | `PB7_I2C1_SDA` → PB7 | `PB6_I2C1_SCL` → PB6 | **PB0** | **PE10** |

- 用户要求：**6P 排针的额外脚 5 接 TOF050C 的 INT，脚 6 接 TOF050C 的 SHUT**。
  按此定义，上面三行就是三种可能的 TOF 口对应的 MCU 引脚：
  **INT 是 MCU 输入（建议 EXTI 或轮询），SHUT 是 MCU 输出**。
- **重要待确认**：原理图里实际有 **3 个** 同型号 `HDR-F_2.54_1x6P`（H4/H5/H6），
  网络名只写了 PE8/PE7、PB1/BOOT1、PB0/PE10，**没有 “TOF” 字样的网络名、文本或丝印**；
  仅从图纸无法判断当前实际插 TOF050C 的是哪一个（或是否三个口都插）。请按你实际插线的
  排母选用上表对应行；如果只有一个 TOF，请确认到底是 H4、H5 还是 H6。
- H5-6 是 **PB2/BOOT1**：BOOT0 已固定接地，所以 BOOT1 复位时不被采样为主线启动方式，
  复位后 PB2 可当普通 GPIO（可作 SHUT）；但**如果以后改板把 BOOT0 改成可拉高，
  必须重新评估 H5-6 的外设会不会影响启动**。当前工程里 BOOT0=0 是安全的。
- **当前 `.ioc` 把 PB0 配成了 GPIO_Output**。如果 H6 就是 TOF 口，那么 PB0 应改成
  **输入（INT）**，PE10 才是输出（SHUT）；这也需要在你确认 TOF 口后一起改。
- 三个 6P 的 I2C1 都无上拉；3 个口并联同一总线，不能同时插同地址 TOF 而不做地址处理。
- 6P 的 pin1 是 +5V，I2C/INT/SHUT 都是 3.3V 逻辑；TOF050C 模块若只用 3.3V 供电，
  需确认 pin1 的 5V 是否能接（或从别处取 3.3V）。SHUT 的有效电平按 TOF050C 手册。
- 上述 6P 的 pin5/6 还带其它复用（PE8=TIM1_CH1N、PE7=TIM1_ETR、PB1=TIM3_CH4、
  PB0=TIM3_CH3、PE10=TIM1_CH2N、PB2=BOOT1）；本设计按用户用途当 GPIO，不按定时器用。

**底板 J1~J4（舵机，3P）**

| 端子 | pin1 信号 | 引脚 | pin2 | pin3 |
| --- | --- | --- | --- | --- |
| J1 | PE9 / TIM1_CH1 | PE9 (AF1) | VOUT_SERVE_5V | GND |
| J2 | PE11 / TIM1_CH2 | PE11 (AF1) | VOUT_SERVE_5V | GND |
| J3 | PE13 / TIM1_CH3 | PE13 (AF1) | VOUT_SERVE_5V | GND |
| J4 | PE14 / TIM1_CH4 | PE14 (AF1) | VOUT_SERVE_5V | GND |

- 舵机 5V 是 **VOUT_SERVE_5V**（底板 U2 TPS5450 独立降压），不是逻辑 +5V；
  逻辑 3.3V 与舵机 5V 同地。四个信号正好是 TIM1 的 CH1~CH4，
  与 `.ioc` 里 PE9/PE11/PE13/PE14 的 TIM1 配置一致。
- 原理图标题把 J1~J4 标为“舵机接口”。

**底板 CN2 / CN9 / CN10（4P 串口端子，XH2.54）**

| 端子 | pin1 | pin2 | pin3 | pin4 | 对应 MCU |
| --- | --- | --- | --- | --- | --- |
| CN2 | +5V | GND | RX4（MCU RX） | TX4（MCU TX） | UART4：PA1/PA0 |
| CN9 | +5V | GND | RX6（MCU RX） | TX6（MCU TX） | USART6：PC7/PC6 |
| CN10 | +5V | GND | RX3（MCU RX） | TX3（MCU TX） | USART3：PD9/PD8 |

**底板 CN3 / CN4（2P CAN 端子，5.0mm）**

| 端子 | pin1 | pin2 | 对应 |
| --- | --- | --- | --- |
| CN3 | CANL1 | CANH1 | CAN1（PD0/PD1，U10） |
| CN4 | CANL2 | CANH2 | CAN2（PB12/PB13，U11） |

**底板 CN5~CN8（2P 12V 低边开关，“电机”）**

| 端子 | pin1 | pin2 | 控制脚 | 结构 |
| --- | --- | --- | --- | --- |
| CN5 | VCC_12V | 经 Q1 漏极到 GND | **PE1**（R7 到 Q1 栅极） | N-MOS 低边开关 |
| CN6 | VCC_12V | 经 Q2 漏极到 GND | **PE0**（R8 到 Q2 栅极） | N-MOS 低边开关 |
| CN7 | VCC_12V | 经 Q3 漏极到 GND | **PB8**（R9 到 Q3 栅极） | N-MOS 低边开关 |
| CN8 | VCC_12V | 经 Q4 漏极到 GND | **PB9**（R10 到 Q4 栅极） | N-MOS 低边开关 |

- 栅极链：CN5 PE1→R7→Q1 栅极（R6 下拉）、CN6 PE0→R8→Q2（R3 下拉）、
  CN7 PB8→R9→Q3（R4 下拉）、CN8 PB9→R10→Q4（R5 下拉）；上电默认栅极被下拉、
  开关关断，GPIO 高 = 12V 负载导通。R3~R6 在网表里是未标值的通用 `Res_0603`，
  R7~R10 是 100Ω 型号，具体以 BOM 为准。
- **PE0/PE1 没有硬件 PWM 输出功能**（PE0 仅 TIM4_ETR，PE1 无定时器输出）；
  PB8/PB9 可复用 TIM4_CH3/CH4。要 PWM 调速只能在 PB8/PB9 这一对硬件上做，
  或软件模拟；只做开/关则四路都可用 GPIO。
- 这四个口不是 CAN；按旧工程约定 Emm42 走 CAN（底板 CN3/CN4），若要接其它 CAN
  设备请先确认总线分配，不要把这四个 12V 开关口当 CAN。

**底板 U14（HWT101，3.3V 陀螺仪）**

| U14 脚 | 网络 | 说明 |
| --- | --- | --- |
| 2 | +3V3 | 底板 U1 AMS1117-3.3 输出（底板的 +3V3 只给 U14，不给核心板） |
| 5、11 | GND | |
| 9 | RX（模块的 RX） | 接网络 `TX2` → MCU PA2（USART2_TX） |
| 10 | TX（模块的 TX） | 接网络 `RX2` → MCU PA3（USART2_RX） |
| 8 | VCC | **网表中未连接**；原理图符号还有第二个 VCC 脚，需硬件确认模块是否要求两脚都接 |
| 1、3、4、6、7、12 | D2/SCL/SDA/D3/D0/D1 | 未连接（HWT101 这里按 UART 用） |

**底板电源**

| 器件 | 作用 | 关键网络 |
| --- | --- | --- |
| CN11 (XT60PW-M) | 12V 主电源输入 | pin1=GND，pin2=VCC_IN |
| U3 (SS-12M10G5) | 电源拨动开关 | VCC_IN → VCC_12V |
| U4 (XL1509-5.0) | 12V→5V 降压 | 输出 +5V；给核心板 7 针、CAN 收发器、底板 H1~H6、串口端子 5V、AMS1117 |
| U2 (TPS5450) | 12V→5V 独立舵机电源 | L2 输出 VOUT_SERVE_5V，只给 J1~J4 舵机 |
| U1 (AMS1117-3.3) | 5V→3.3V | 输出 +3V3，只给 HWT101 U14 及去耦 |
| CN5~CN8 | 12V 负载低边开关 | VCC_12V 输入，漏极经 Q1~Q4 到 GND |

- 核心板可单独由 USB-C 的 VBUS 供电（U2 LM66200 与底板 +5V 自动选一），但底板外设
  仍需 12V/5V 才有电；用 USB-C 只调核心板（LCD/SD/按键/LED）时可关底板。
- 底板 +5V 只经连接器给核心板 `+5V_IN`（再经 LM66200/HT7333）；底板 +3V3 与核心板
  +3.3V 是各自独立的 LDO 输出，只共地。不要把两个 3.3V 轨直接短接。

## 4. 给写代码 Agent 的配置清单

### 4.1 外设与引脚（按本板）

| 外设 | 引脚 | 复用 | 用途 |
| --- | --- | --- | --- |
| USART1 | PA9 TX / PA10 RX | AF7 | 调试日志：CH340N（USB-C）+ 核心板 H1 |
| USART2 | PA2 TX / PA3 RX | AF7 | HWT101（底板 U14） |
| USART3 | PD8 TX / PD9 RX | AF7 | 底板 CN10 |
| UART4 | PA0 TX / PA1 RX | AF8 | 底板 CN2 |
| USART6 | PC6 TX / PC7 RX | AF8 | 底板 CN9 |
| CAN1 | PD0 RX / PD1 TX | AF9 | 底板 U10 → CN3 |
| CAN2 | PB12 RX / PB13 TX | AF9 | 底板 U11 → CN4 |
| I2C1 | PB6 SCL / PB7 SDA | AF4 | 底板 H4/H5/H6（TOF 候选，待确认口） |
| I2C2 | PB10 SCL / PB11 SDA | AF4 | 底板 H1/H2/H3（预留其它传感器） |
| SPI1 | PA5 SCK / PA7 MOSI；PA4 CS(GPIO) | AF5 | 核心板 LCD |
| LCD 控制 | PC4 DC/RS，PC5 RST，PA6 背光 | GPIO | 核心板 U5 |
| SDIO 4-bit | PC8~PC11 D0~D3，PC12 CLK，PD2 CMD | AF12 | TF 卡 |
| SD CD | PA15 | GPIO 输入上拉 | TF 卡检测，低=插卡 |
| TIM1 | PE9/PE11/PE13/PE14 CH1~CH4 | AF1 | 底板 J1~J4 舵机 |
| 按键 | PC0/PC1/PC2 → KEY1/2/3 | GPIO 输入上拉 | 核心板 SW1~SW3，按下为低 |
| LED | PC13 | GPIO 输出 | 核心板 LED2，高=亮 |
| SWD | PA13 SWDIO / PA14 SWCLK | AF0 | 核心板 H1 |
| 低边开关 | PE1 CN5、PE0 CN6、PB8 CN7、PB9 CN8 | GPIO（PB8/9 可 TIM4） | 底板 12V 负载，高=通 |
| TOF INT/SHUT | 见 3.7：H4=PE8/PE7，H5=PB1/PB2，H6=PB0/PE10 | GPIO | **先确认用哪个 6P 口** |
| LCD 背光 | PA6 | GPIO | 高=背光开 |
| 舵机电源 | VOUT_SERVE_5V | — | 由底板 TPS5450 产生，不用软件控制 |
| 电机/舵机 12V | VCC_12V | — | CN11→U3 开关，软件不控制通断 |

### 4.2 必须记住的坑

1. **CAN1_TX 的 `.ioc` 旧值 PA12 是错的**，本板→PD1；CAN2 是 PB12/PB13；
   `RXD1/TXD1` 是 CAN1、`RXD2/TXD2` 是 CAN2，不是串口。
2. **LCD 控制线迁到 PC4/PC5，背光独立 PA6**；旧代码把 DC 与背光共用 PD3 的写法必须拆。
   `Core/Inc/main.h` 现在缺 `LCD_*` 宏正是这个迁移没做完（见 AGENTS.md 的编译失败记录）。
3. **I2C1/I2C2 片上无上拉**；软件启用内部上拉或加外部上拉。
4. **不要用 PA11/PA12 做 USB 设备**——原生 USB 没接到 Type-C；Type-C 是 CH340N。
5. **新板 PA6=背光、PB0=H6-5、PC4/PC5=LCD**；旧工程若把 PB0 当别的用途，需按本表清理。
   若 H6 是 TOF，则 PB0 必须从输出改为 INT 输入。
6. **未使用的 DDR4 引出脚**不要初始化为外设输出；尤其是 H5-6=PB2/BOOT1、核心板 H1 的 SWD 引脚。
7. **PA15=SD_CD 输入上拉**，与旧工程一致；不要在别处把它配置成 JTAG 功能而影响卡检测。
8. 底板的 4 路 12V 低边开关中 PE0/PE1 只能开/关，PB8/PB9 才可能用 TIM4 PWM；
   如果需求是 PWM，预先规划到 PB8/PB9。
9. **HWT101 使用 USART2**（PA2/PA3），不是 USART3/4/6；HWT101 的 VCC pin8 是否要接
   见第 5 节，上电前和硬件确认。
10. `.ioc` 用的是 HSE 8MHz，当前 `SystemClock_Config` 用 HSI；这是另一个待用户确认项。

### 4.3 已知与本表不一致的当前工程配置（供下一步改代码）

| 项目 | 当前 `Mangguo.ioc` / 旧 BSP | 本板原理图 | 处理 |
| --- | --- | --- | --- |
| CAN1_TX | PA12（`.ioc`） | **PD1** | 必须改 |
| CAN1_RX | PD0 | PD0 | 一致 |
| CAN2 | PB12/PB13 | PB12/PB13 | 一致 |
| LCD DC | 旧 BSP 用 `LCD_DC_BL_*`（PD3，且与背光共用） | **PC4** | 拆成独立 DC |
| LCD RST | 旧 BSP 用 `LCD_RST_*`（PD4） | **PC5** | 改 |
| LCD 背光 | 旧 BSP 与 DC 共用 PD3 | **PA6** | 改 |
| LCD CS/SCK/MOSI | PA4/PA5/PA7 | PA4/PA5/PA7 | 一致（PA4 用 GPIO 片选） |
| PB0 | `.ioc` GPIO_Output | 底板 H6-5（6P pin5，TOF INT 候选） | 等确认 TOF 口后再定方向 |
| PB1/PB2/PE7/PE8/PE10 | `.ioc` 未配置 | 6P 排针的 pin5/6 | 按确认的 TOF 口配置 |
| PB8/PB9/PE0/PE1 | `.ioc` 未配置 | CN7/CN8/CN6/CN5 低边开关 | 用到时配置为输出初值低 |
| PA15 | SD_CD 输入上拉 | SD 卡 CD | 一致 |

> 说明：`Mangguo.ioc` 是未提交的进行中配置，以上只是逐项对照；最终以本表（原理图网表）为准，
> 改完需要重新生成并编译验证。

## 5. 待确认 / 硬件风险（写代码时先知道）

1. **6P 排针到底哪个是 TOF？** 底板有 H4/H5/H6 三个同型号 6P；按用户说明 pin5=INT、
   pin6=SHUT，但原理图没有标明“TOF”。请确认实际插线的是 H4、H5、H6，还是一个以上。
   - H4：INT=PE8，SHUT=PE7
   - H5：INT=PB1，SHUT=PB2（BOOT1）
   - H6：INT=PB0，SHUT=PE10
2. **HWT101 的第二个 VCC（U14-8）在网表中未连接**。若模块要求两脚都接，需要补线。
3. **核心板 VBAT（U3-6）只连了网络名 VBAT，未见接 3.3V 或电池、也未见去耦**。
   原理图上 VBAT 浮空是风险，建议硬件确认是否要接 +3.3V 或后备电池。
4. **TJA1050 U10/U11 由 +5V 供电，而 CAN_TX/RX 直接接 3.3V MCU**。TJA1050 的 TXD 输入
   高电平阈值在 5V 供电下通常按 0.7×VCC 设计（约 3.5V），3.3V 直驱可能处于临界；
   请对照 JSM TJA1050T 的数据手册确认 VIH，必要时加电平转换/改用 3.3V CAN 收发器。
5. **核心板/底板各自的 3.3V 是独立电源**，只有 GND 共；不要把 +3V3 和 +3.3V 短接。
6. **CAN 分裂终端电阻值**：R15~R18 的器件型号为 RTT0360R0FTP，描述为空，
   按常见 60Ω/60Ω 分裂终端理解，但请以 BOM/实物测量为准；外接设备不要重复终端。
7. **PA11/PA12 的 native USB 不接 Type-C** 看起来是有意为之（Type-C 走 CH340N），
   但请确认后续是否还要用 PA11/PA12 USB；若要，需要硬件改线。
8. 6P 排母 pin1 是 +5V，I2C/INT/SHUT 逻辑是 3.3V；接 3.3V-only TOF 模块时确认供电。
9. **I2C1/I2C2 没有板载上拉**（同上）。
10. 旧固件与旧 `.ioc` 的引脚/外设差异（见 4.3）需要在复现编译前一起清理；
    特别是 LCD 宏和 CAN1_TX。

## 6. 复现方法（下次改板后重新生成本表的步骤）

1. EasyEDA Pro → Run API Gateway（桌面端已连接）→ `eda_project get_status` 确认当前工程
   「智慧农装 / 智慧农装」。
2. 板与图页（2026-12-21 时的对应）：
   - 核心板：`Schematic1_1` 的 P1（MCU + LCD/SD/按键/USB-UART）、P2（J1 260P 金手指）、P3（空）
   - 底板：`Schematic1` 的 CON（连接器/外设）、PWR（电源）
3. 对每个板分别 `eda_project open_page` 激活图页后，用
   `eda_export export_netlist format=Protel2` 导出网表，按网络名/引脚号对比；
   不要用截图/人工目测代替网表。
4. 读取时的项目标识：项目 UUID `2eda1f2dc8df13ca04498a2b0bee1c1eb0936d209f7a1a0fe3e97fcc61d98e4f`；
   核心板 P1 页 UUID `fcf61eab4f1c4991`、P2（J1）页 `0c5ca6172a46a595`、P3 页 `24bbf85f496b01a0`；
   底板 CON 页 `cbb6214c0f0846df`、PWR 页 `71cd4ecb3597be40`。
   （这些 UUID 仅供复现，不作为代码常量。）

---

*本文件由 2026-12-21 的 EasyEDA 网表读取整理；如原理图改动，请更新本文件并同步
[AGENTS.md](../AGENTS.md)。*
