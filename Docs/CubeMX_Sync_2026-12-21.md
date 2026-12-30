# 2026-12-21 新板硬件适配：CubeMX 同步与手工补丁说明

> 本文记录按 [HardwarePinout.md](HardwarePinout.md)（从嘉立创 EDA 网表读取的
> 核心板/底板引脚表）同步 `Mangguo.ioc`、重新生成 `Core/`、并修改 BSP/文档的过程。
> 给后续维护者：下次重新生成 CubeMX 代码后，按第 4 节恢复手工补丁。

## 1. 依据与范围

- 硬件依据：[HardwarePinout.md](HardwarePinout.md)（2026-12-21 网表读取）。
- 修改文件：`Mangguo.ioc`、`Core/`（CubeMX 生成）、`BSP/Src/Board_Lcd.c`、
  `BSP/Inc/Board_Lcd.h`、`BSP/Inc/Board_Config.h`、`README.md`、`BSP/README.md`、
  `Drivers/README.md`、`.gitignore`、`AGENTS.md`，新增本文。
- CubeMX：本机安装 `STM32CubeMX 6.5.0-RC4`；工程 `.ioc` 声明 `MxCube.Version=6.5.0`，
  FW_F4 V1.27.1。
- 未改动：`Makefile`、`Makefile.extra`、`STM32F407VETx_FLASH.ld`、`startup_stm32f407xx.s`、
  `BSP/` 其余文件、`Drivers/`、`OpenLib/`。

## 2. `.ioc` 变更摘要

| 项目 | 变更 | 说明 |
| --- | --- | --- |
| CAN1_TX | PA12 → **PD1** | 删除 PA12 的 CAN1 配置；PD1 加 `CAN_Activate/CAN1_TX`；CAN1_RX 仍 PD0。`Core/Src/can.c` 现在配置 `GPIOD PIN0|PIN1` |
| LCD DC | 旧 BSP：PD3 与背光共用 → **PC4** | 标签 `LCD_DC`，输出初值低，Very High 速度 |
| LCD RST | 旧 BSP：PD4 → **PC5** | 标签 `LCD_RST`，输出初值高，Low 速度 |
| LCD 背光 | 旧 BSP：与 DC 共用 PD3 → **PA6** | 标签 `LCD_BL`，输出初值低（上电关），Low 速度 |
| PA6 | 由 GPIO_Input → **GPIO_Output / LCD_BL** | PA6 不再是 SPI1 MISO；SPI1 仍 1-line |
| LCD CS | 保持 PA4 | 标签 `LCD_CS`，初值高，Very High |
| PB0 | **删除 GPIO_Output** | PB0 是 H6-5（TOF INT 候选）；TOF 实际用哪个 6P 口未确认，先不配置 |
| PC13 | 保持 GPIO_Output，加标签 `LED2` | 初值低（LED 灭），高 = 亮 |
| 按键 | **新增** PC0/PC1/PC2 = `KEY1/KEY2/KEY3` | GPIO 输入，内部上拉（按下为低） |
| 12V 低边开关 | **新增** PE1/PE0/PB8/PB9 = `LOAD_CN5/CN6/CN7/CN8` | GPIO 输出，初值低（上电默认关；高 = 导通） |
| SPI1_TX DMA | **新增** `DMA2 Stream5 / Channel 3`，NVIC 优先级 6 | 见第 3 节；修复 `Board_Lcd.c` 的 `HAL_SPI_Transmit_DMA()` 无 DMA 句柄问题 |
| Mcu.Pin / PinsNb | 44 → 50 | CubeMX `config save` 会重排 `Mcu.PinN`，以 CubeMX 保存结果为准 |
| 其余已存在配置 | 保持不变 | USART1/2/3、UART4、USART6、I2C1/2、CAN2（PB12/PB13）、SDIO、SPI1 1-line、TIM1 CH1~CH4、TIM2、PA15(SD_CD)、USART1_TX/SDIO_RX/SDIO_TX DMA |

### 2.1 仍然保持现状、未擅自改动的项

- **时钟**：`PH0/PH1` 保持 HSE 8MHz 引脚配置，但 `RCC.PLLSourceVirtual` 未设置，
  实际 PLL 源仍是 **HSI**（`Core/Src/main.c` 生成 `RCC_PLLSOURCE_HSI`，PLLM=8）。
  新板有 X1 8MHz 晶振，若要切 HSE 需要加 `RCC.PLLSourceVirtual=RCC_PLLSOURCE_HSE`
  并把 `PLLM` 从 8 改成 4（保持 168MHz），属于行为变更，等用户确认后再做。
- **TIM1 通道模式/频率**：保持用户现有配置（CH1/CH4 = PWM Generation，CH2/CH3 =
  Output Compare；Prescaler=0、Period=65535，168MHz 下约 2.56kHz）。标准舵机通常需要
  50Hz 且四路 PWM；目前不确定 J1~J4 实际接舵机还是电调/其他负载，未改。
- **USART2（HWT101）**：保持 115200 8N1；HWT101 模块默认波特率可能不是 115200，待确认。
- **I2C1/I2C2**：保持无内部/外部上拉；硬件无板载上拉，待确认是否加外部 2.2k~4.7k。
- **TOF 口**：H4/H5/H6 的 INT/SHUT 引脚（PE8/PE7、PB1/PB2、PB0/PE10）全部未配置。
- **PA11/PA12**：PA12 已从 CAN1 移除；两脚均未配置（native USB 未接 Type-C）。

## 3. 额外修复：SPI1_TX DMA（重要）

原 `.ioc` 只有 SDIO_RX、SDIO_TX、USART1_TX 三路 DMA，没有 SPI1_TX；但
`BSP/Src/Board_Lcd.c` 的 `Board_Lcd_StartPixelsDma()` 调用
`HAL_SPI_Transmit_DMA(&hspi1, ...)`。没有 `hdmatx` 时 `HAL_SPI_Transmit_DMA()` 会
解引用空的 `hspi->hdmatx`，首次 LVGL 刷屏就可能 HardFault。

本次在 `.ioc` 补充：

- `Dma.Request3=SPI1_TX`、`Dma.RequestsNb=4`
- `Dma.SPI1_TX.3.*`：`DMA2_Stream5`、`DMA_CHANNEL_3`（CubeMX 自动推导）、
  `DMA_MEMORY_TO_PERIPH`、字节对齐、Normal 模式、`DMA_PRIORITY_MEDIUM`
- `NVIC.DMA2_Stream5_IRQn` 优先级 6（与其它 FromISR 外设一致）

重新生成后确认：

- `Core/Src/spi.c`：`DMA_HandleTypeDef hdma_spi1_tx;`、`HAL_DMA_Init(&hdma_spi1_tx)`、
  `__HAL_LINKDMA(spiHandle, hdmatx, hdma_spi1_tx)`。
- `Core/Src/stm32f4xx_it.c`：`DMA2_Stream5_IRQHandler()` 调用
  `HAL_DMA_IRQHandler(&hdma_spi1_tx)`。
- `Board_Lcd.c` 的 `HAL_SPI_TxCpltCallback()` 仍然在 DMA 完成中断里被 HAL 调用。

> 这是静态检查发现的原有缺陷；上板时仍需确认 42 MHz SPI1 + DMA 刷屏是否稳定。

## 4. CubeMX 重新生成方法与踩坑记录

### 4.1 可用命令

本机验证通过的调用方式（**用 `-i` 指定工程，不要把 `config load` 放进 `-s` 脚本**）：

```text
# script.txt（路径按实际工程根替换）
generate code D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Core\
exit
```

```sh
"C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeMX\STM32CubeMX.exe" ^
  -q -i D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Mangguo.ioc ^
  -s script.txt
```

### 4.2 踩坑记录（避免重复浪费时间）

1. **`-s` 脚本里用 `config load` 会失败**：本机出现
   `java.lang.NumberFormatException: For input string: ""`
   （`DbConfProperties.mxload`）。连 HEAD 的 `.ioc` 也一样；改用 **`-i <ioc>` 启动**
   后正常加载和生成。`config save` 在 `-i` 模式下可以正常保存 `.ioc`（本次用它把
   `.ioc` 规范化/重排 `Mcu.Pin`）。
2. **`generate code` 的路径必须是 `<工程根>\Core\`**：传工程根时 CubeMX 会写到
   根目录的 `Src/`、`Inc/`，且生成的 `main.c`/`sdio.c` 等 USER CODE 为空（不保留用户代码）。
   传 `<工程根>\Core\` 才会写回 `Core/Src`、`Core/Inc` 并保留 USER CODE。这一行为在
   临时副本上反复验证后，才在真实工程上执行。
3. **会覆盖的手工点**：
   - `Core/Src/stm32f4xx_it.c`：`SVC_Handler`/`PendSV_Handler`/`SysTick_Handler` 又被
     生成为空桩；需要再次删除（否则与 FreeRTOS port 重复定义）。
   - `Core/Src/sdio.c`：`HAL_SD_Init` / `HAL_SD_ConfigWideBusOperation` 失败路径又变成
     `Error_Handler()`；需要再改回 `return`（无卡不能死机）。
   - `TIM6_DAC_IRQHandler` 的 `HAL_TIM_IRQHandler(&htim6);` 已放进
     `USER CODE BEGIN TIM6_DAC_IRQn 0`，本次重新生成后**保留**了。
   - `main.c` 的 USER CODE（`Board_EarlyInit`、`App_Init`、`vTaskStartScheduler`）保留。
4. **生成副作用**：`.mxproject` 会被更新（本机绝对路径，已 gitignore）；
   `Makefile`、链接脚本、启动文件、`BSP/` 不变；`Core/MXTmpFiles/` 和 `*_save`
   是临时文件，已删除并把 `MXTmpFiles/`、`*_save` 加进 `.gitignore`。

## 5. 重新生成后必须恢复的手工补丁

| 文件 | 手工内容 | 原因 |
| --- | --- | --- |
| `Core/Src/stm32f4xx_it.c` | 删除 `SVC_Handler`、`PendSV_Handler`、`SysTick_Handler` 三个空桩 | `FreeRTOSConfig.h` 把 port 的 handler 映射到同名函数，保留会重复定义 |
| `Core/Src/stm32f4xx_it.c` | 确认 `TIM6_DAC_IRQHandler` 的 USER CODE 0 里有 `HAL_TIM_IRQHandler(&htim6);` | CubeMX 6.5 生成空函数体，HAL tick 不前进 |
| `Core/Src/sdio.c` | `HAL_SD_Init` / `HAL_SD_ConfigWideBusOperation` 失败改为 `return` | 没插卡时不能进入 `Error_Handler()` 死循环 |
| `Core/Src/main.c` | 确认 USER CODE 中仍有 `Board_EarlyInit()`、`App_Init()`、`vTaskStartScheduler()` | 保持 FreeRTOS 与早期 SD/LCD 初始化 |
| `BSP/Src/Board_Lcd.c` | 使用 `LCD_DC_*`（PC4）、`LCD_RST_*`（PC5）、`LCD_BL_*`（PA6），不再使用旧 `LCD_DC_BL_*` | 新板 DC/RST/背光已拆分 |
| `BSP/Src/Board_Lcd.c` | `Board_Lcd_Init()` 末尾调用 `Board_Lcd_SetBacklight(1)`；`Board_Lcd_EarlyInit()` 先关背光 | 避免初始化过程中背光闪烁 |
| `Makefile` | 保留 `OPT = -O2` 和 `include Makefile.extra` | 用户源文件与编译选项（本次生成未改动） |

检查清单详见 [../BSP/README.md](../BSP/README.md) 的「CubeMX 重新生成后的检查清单」。

## 6. BSP 修改（LCD 新引脚）

- `BSP/Src/Board_Lcd.c`
  - `Board_Lcd_Dc()` 改用 `LCD_DC_GPIO_Port/LCD_DC_Pin`（PC4），不再兼作背光。
  - 新增 `Board_Lcd_SetBacklight(uint8_t on)`：控制 `LCD_BL_GPIO_Port/Pin`（PA6，高 = 亮）。
  - `Board_Lcd_EarlyInit()`：分别配置 CS(PA4)、DC(PC4)、RST(PC5)、BL(PA6)；上电 CS 高、
    DC 低、RST 高、BL 关；新增 `GPIOC` 时钟。
  - `Board_Lcd_Init()` 初始化序列完成后调用 `Board_Lcd_SetBacklight(1)`。
- `BSP/Inc/Board_Lcd.h`：新增 `Board_Lcd_SetBacklight()` 声明。
- `BSP/Inc/Board_Config.h`：更新引脚注释（PC4/PC5/PA6，旧 PD3 共用说明废弃）。

## 7. 验证记录

- 编译：`mingw32-make -j8` 全量重建，**无 warning / error**。
- 产物：`build/Mangguo.elf`（text 268696、data 41240、bss 47760）、`.hex`、`.bin`。
- 符号检查（`arm-none-eabi-nm build/Mangguo.elf`）：
  - `SVC_Handler`/`PendSV_Handler`/`SysTick_Handler` 来自 FreeRTOS port（不重复）。
  - `DMA2_Stream5_IRQHandler`、`hdma_spi1_tx`、`TIM6_DAC_IRQHandler` 存在。
- 生成代码检查：
  - `Core/Src/can.c` 的 CAN1 GPIO 为 `GPIOD, GPIO_PIN_0|GPIO_PIN_1`（PD0/PD1）。
  - `Core/Inc/main.h` 有 `LCD_DC_*`/`LCD_RST_*`/`LCD_BL_*`/`LED2_*`/`KEY1~3_*`/`LOAD_CN5~8_*`。
  - `Core/Src/gpio.c` 初始化了上述 GPIO，低边开关与背光初值均为低。
- **尚未上板验证**：本机没有板子。上板后优先确认：
  1. `PA6` 背光能点亮（高）、`PC4/PC5` 与原理图一致；屏幕能显示 LVGL UI。
  2. CAN1 用 `PD1/PD0` 能收发（`can` 命令看 TEC/REC；接 Emm42 台架）。
  3. SD 卡热插拔/无卡上电不卡死（`sdinfo`/`sdmount`/`sdtest`）。
  4. 按键 `PC0~PC2` 读取为低有效、LED2 `PC13` 高有效。
  5. 四路 TIM1 波形（频率/占空比按实际负载再调）。

## 8. 待确认/风险（同步时未擅自决定）

1. **时钟 HSE/HSI**：是否切到 X1 8MHz HSE（CAN 1Mbps 精度更好；需 PLLM 8→4）。
2. **TIM1**：CH2/CH3 当前是 Output Compare（无波形输出），是否要改成 PWM Generation；
   当前 ~2.56kHz 是否符合 J1~J4 负载（标准舵机需 50Hz）。
3. **TOF 口**：H4/H5/H6 实际插哪个；确定后配置对应 INT（输入）和 SHUT（输出）。
4. **HWT101**：USART2 波特率是否 115200；U14-8 VCC 硬件未连；何时绑定解析任务。
5. **I2C1/I2C2 上拉**：是否需要软件内部上拉或外部电阻。
6. **CAN**：TJA1050 由 +5V 供电、3.3V 逻辑是否满足 VIH；终端电阻值。
7. **PB8/PB9**：若以后要 PWM 调 12V 负载，需改用 TIM4 CH3/CH4；当前按 GPIO 开关配置。
8. **PA11/PA12**：native USB 未接 Type-C，是否需要保留。

---

## 9. 2026-12-30 双 CAN 补充（CAN2 启用）

- 用户确认双 CAN 拓扑：**CAN1=FL(ID1)+RL(ID4)→CN3；CAN2=FR(ID2)+RR(ID3)→CN4**。
- `.ioc` 原来只保留了 CAN2 引脚，位时序是默认值（`CAN2.CalculateBaudRate=875000`，
  Prescaler=16、BS1=1TQ、BS2=1TQ、ABOM/NART 关闭）。已改为与 CAN1 一致的 **1Mbps**
  （Prescaler=3、BS1=10TQ、BS2=3TQ、ABOM/NART=ENABLE），`Core/Src/can.c` 的 `MX_CAN2_Init()`
  同步为这些值。
- 过滤器：CAN1 bank0、CAN2 bank14，`CAN2SB=14`；由 `Board_Can2_Start()` 配置。
- CAN2 的 RX0/TX 中断向量（`CAN2_RX0_IRQHandler`、`CAN2_TX_IRQHandler`）放在 `Board_Can.c`，
  `HAL_CAN_MspInit` 只初始化 PB12/PB13；**不要**在 `.ioc` 中再勾选 CAN2_RX0/TX NVIC，
  否则 CubeMX 会在 `stm32f4xx_it.c` 生成重复向量。`Board_Can2_Start()` 负责打开 NVIC。
- 共享 Emm42 128 帧 TX 队列（帧内带 `hcan`）；`Board_Motor_SetWheelRpmSync()` 在两条总线
  各发一次广播 `FF 66`，并保留单独 addressed ID1（单 CAN 时广播曾漏 ID1）。
- 构建：`text 127344 / data 41100 / bss 51960`，无 warning；`nm` 确认 `CAN2_RX0_IRQHandler`、
  `CAN2_TX_IRQHandler`、`Board_Can2_Start` 已链接。主机测试 `Test/control_trace`、`Model/KF`、
  `Model/Lqr` 全过。**尚未接 CAN2 实车验证**。

---

*相关文档：[HardwarePinout.md](HardwarePinout.md)、[../BSP/README.md](../BSP/README.md)、[../AGENTS.md](../AGENTS.md)。*
