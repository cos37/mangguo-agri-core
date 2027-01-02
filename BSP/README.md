# Mangguo 固件集成说明

工程仍由 STM32CubeMX 6.5.0 / FW_F4 V1.27.1 生成，外设由 `Mangguo.ioc` 配置；
当前硬件（核心板 + 底板）引脚以 [Docs/HardwarePinout.md](../Docs/HardwarePinout.md) 为准，
2026-12-21 的引脚同步过程与手工补丁见 [Docs/CubeMX_Sync_2026-12-21.md](../Docs/CubeMX_Sync_2026-12-21.md)。
FreeRTOS、LVGL、FatFs、LetterShell 的源码均已随工程本地保存（FreeRTOS 在 `OpenLib/FreeRTOS`，
其余库也在工程内 `OpenLib/`），不再依赖工程外的共享库目录。

## 已完成

| 项目 | 实现 |
| --- | --- |
| FreeRTOS | V11.1.0（内核在 `OpenLib/FreeRTOS`），配置在 `BSP/Inc/FreeRTOSConfig.h`，heap_4 的 40KB 缓冲区由 `BSP/Src/FreeRTOS_Heap.c` 放入 CCMRAM；SysTick/PendSV/SVC 由 FreeRTOS 接管；HAL 时基改为 TIM6 |
| 屏幕 | HS096T01H13（0.96" 80x160，ST7735S），SPI1 半双工发送 + DMA2 Stream5；当前 160×80 横屏，LVGL 停用，`肥鱼图2.png` 映射到左侧 80×80、其余黑，Y 偏移 23；右半屏硬件拉扯、左半屏正常 |
| SD/FAT | SDIO 4-bit 24MHz，**纯 DMA**（DMA2 Stream3/6，PFCTRL + 4-beat 突发），512B 乒乓缓冲，FatFs R0.16，PA15 卡检测（低有效）；1 GB microSD 已验证 |
| 日志 | `Board_Log`：32 KB SRAM 环形缓冲 + 低优先级 `log` 任务 4 KB 批量写 FatFs（4 MB 分段 `LOGxxxx.BIN`）；手动/传感器写 + `log dump` 回读；见 [Docs/Logging.md](../Docs/Logging.md) |
| Shell | LetterShell，USART1 115200 8N1；RX 中断 + 256B StreamBuffer（ORE 清标志重挂），TX 4KB 环形缓冲 + 非阻塞 DMA2 Stream7（TxCplt ISR 续发）；`console` 命令看计数 |
| 电机/IMU 库 | `Drivers/Emm42`（Emm42 V5.0，双 CAN 1Mbps 已启动）、`Drivers/HWT101`（协议解析库，由 `Board_Imu` 绑定 USART2）、`Drivers/LC307`（光流，由 `Board_Flow` 绑定 USART6） |
| Shell 测试 | `BSP/Src/Board_ShellTest.c` 独立命令面：`motor` / `can` / `imu` / `bench`；`BSP/Src/Board_ShellFlow.c`：`flow`（LC307）；`BSP/Src/Board_ShellLog.c`：`log`/`cpu`/`lograte`；`BSP/Src/Board_ShellEkf.c`：`ekf` |
| Shell 文件/编辑 | `BSP/Src/Board_ShellFs.c` + `BSP/Inc/Board_ShellFs.h`：`mkdir`/`touch`/`cat`(`read`)/`write`/`append`/`pwd` 与行编辑器 `edit`（固定 64 行 × 100 字节、无 malloc，`save` 时才写卡）；见 [Docs/ShellFs.md](../Docs/ShellFs.md) |
| 定位 | `Model/KF` 提供 X 型麦轮里程计和 HWT101 6 状态 EKF。`Board_Localization` 以 50 Hz 异步查询四轮，光流未接入。见 [定位与中止诊断](../Docs/Localization.md) |
| 运动控制 | `Model/Lqr`（纯 C，直行/横行 + yaw 保持）+ `Board_Control` 任务（50Hz，prio 5/768 字）；`Board_ShellControl.c` 提供 `control`；实车 0.1m/0.3m 直行横移全部 TARGET（误差 3~5mm）；**IMU yaw/omega 符号 -1**；见 [Docs/Lqr.md](../Docs/Lqr.md) |
| 上层接口 | `Board_Chassis.h/.c`：封装 `Board_Localization`（EKF）与 `Board_Control`（默认 PD+FF），提供生命周期/位姿/状态/位置与 yaw 目标/速度/停止接口；上层只包含 `Board_Chassis.h`，契约见 [Docs/Chassis_API.md](../Docs/Chassis_API.md) |

### 引脚映射

| 功能 | 引脚 |
| --- | --- |
| LCD CS | PA4（低有效） |
| LCD DC | PC4（命令/数据选择，独立于背光） |
| LCD RST | PC5（低有效） |
| LCD 背光 | PA6（低边 MOS 栅极，高 = 背光开） |
| LCD SCK / MOSI | PA5 / PA7（SPI1 1-line；PA6 不再作为 MISO） |
| SDIO | PC8..PC12(D0..D3,CK)、PD2(CMD) |
| SD CD | PA15，上拉输入，插入时低电平 |
| 调试串口 | PA9(TX)/PA10(RX)，USART1 |
| HWT101 | PA2(TX)/PA3(RX)，USART2，115200 8N1；`Board_Imu` 已绑定（`imu` 任务） |
| LC307 光流 | PC6(TX6)/PC7(RX6)，USART6，底板 CN9；19200 8N1，`Board_Flow` 任务自动监听/配置；离地高度 6.164cm |
| 扩展串口 | PA0/PA1=UART4、PD8/PD9=USART3（K230/其他预留）、USART6 现给 LC307 |
| CAN1 | PD1(TX)/PD0(RX)，经底板 U10 → CN3 |
| CAN2 | PB13(TX)/PB12(RX)，经底板 U11 → CN4；**2026-12-30 起启用**，右前 ID2/右后 ID3 |
| 舵机 | PE9/PE11/PE13/PE14 = TIM1 CH1~CH4（底板 J1~J4） |
| 按键/LED | PC0/PC1/PC2 = KEY1~KEY3（上拉、低有效）；PC13 = LED2（高 = 亮） |
| 12V 低边开关 | PE1/PE0/PB8/PB9 = CN5/CN6/CN7/CN8（高 = 通，上电默认关） |
| SWD | PA13/PA14（保留） |

> 旧板的 PD3（DC+背光共用）和 PD4（RST）在新板上不再使用：新核心板把 DC、RST、背光拆成
> PC4、PC5、PA6 三个独立 GPIO，`Board_Lcd.c` 已按新引脚拆分 `Board_Lcd_Dc()` 与
> `Board_Lcd_SetBacklight()`。底板 H4/H5/H6 三个 6P TOF 候选口的 INT/SHUT（PE8/PE7、PB1/PB2、
> PB0/PE10）实际插哪个尚未确认，固件暂不配置这些 GPIO。

## 代码结构

- `BSP/Src/Board_Init.c`：最早的板级引脚初始化（在 CubeMX 外设初始化之前，包含 PA15）。
- `BSP/Src/Board_Lcd.c`：ST7735S 初始化、窗口设置、SPI DMA 像素发送、CS/DC 控制、阻塞填充/图片/诊断函数。
- `BSP/Src/Board_Lvgl.c`：LVGL 显示驱动、双 draw buffer、UI 和定时刷新（**当前不启用**，无任务引用，链接器已移除）。
- `BSP/Src/Board_Logo.c` + `Board_LogoImage.c`：`肥鱼图2.png` 映射到 80×80 RGB565，左侧 `(0,0)..(80,80)` 显示、其余黑；`logo` 可切左/右/两侧。右半屏有硬件拉扯，默认放健康的左半屏。
- `BSP/Src/Board_ShellLcdTest.c`：`logo` 与 `lcdtest` 命令（半屏 logo、纯色、彩条、棋盘格、SPI 分频）。
- `BSP/Src/Board_Sd.c`：卡检测、SDIO 初始化、DMA（PFCTRL + 4-beat）块级乒乓读写、FatFs `disk_*` 接口。
- `BSP/Src/Board_Storage.c`：FatFs 挂载/容量查询。
- `BSP/Src/Board_Log.c` + `BSP/Inc/Board_Log.h`：日志子系统（32 KB 环形缓冲、4 KB 批量、4 MB 分段、手动/传感器 API、回读）。
- `BSP/Src/Board_ShellLog.c`：`log info/write/flush/ls/dump/bench`、`lograte`、`cpu` 命令。
- `BSP/Src/Board_Perf.c` + `BSP/Inc/Board_Perf.h`：DWT CYCCNT（168 MHz）作为 FreeRTOS run-time stats 时基；`cpu`/`lograte` 用它算各任务 CPU%。
- `BSP/Src/Board_Console.c`：USART1 收发；TX 为 4KB 静态环形缓冲 + 非阻塞 DMA（`write` 只入环/启动，`TxCplt` 续发，不再每块等 2s）；RX 为单字节中断 + 256B StreamBuffer，错误回调先清 ORE/NE/FE/PE 再重挂；TX/RX 统计由 `console` 命令查看。USART1 IRQ 优先级为 5（高于 CAN/DMA2 的 6），CubeMX 重新生成后需保留 `Core/Src/usart.c` 的修改。
- `BSP/Src/Board_Shell.c`：LetterShell 绑定 + `sdinfo/sdmount/sdtest/ls/cd/heap` 命令。
- `BSP/Src/Board_ShellTest.c`：独立的台架测试命令面：`motor`（Emm42）、`can`（CAN1/CAN2 状态）、`imu`（HWT101 实时/离线解析）、`bench`（电机/传感器自动测试）。
- `BSP/Src/Board_ShellFs.c` + `BSP/Inc/Board_ShellFs.h`：LetterShell 的 FatFs 文件命令（`mkdir/touch/cat/read/write/append/pwd`）和文本编辑器 `edit`；编辑器用固定 64 行 × 100 字节静态缓冲，不 malloc，只有 `save` 才写卡；未挂载/卡未就绪直接返回清晰错误。主机测试在 `Test/shell_fs/`，详见 [Docs/ShellFs.md](../Docs/ShellFs.md)。
- `BSP/Src/Board_ShellFlow.c`：`flow status/test/init/decode`（LC307 光流快照、实时帧、离线解析）。
- `BSP/Src/Board_Flow.c` + `BSP/Inc/Board_Flow.h`：LC307 绑定 **USART6（PC6/PC7，CN9，19200）**，RX 中断只入 StreamBuffer，`flow` 任务解析/配置/发布快照；`USART6_IRQHandler` 定义在 `Board_Flow.c`。
- `BSP/Src/Board_Imu.c` + `BSP/Inc/Board_Imu.h`：HWT101 绑定 USART2（PA2/PA3，U14，115200），RX 中断只入 StreamBuffer，`imu` 任务解析/发布快照；`USART2_IRQHandler` 定义在 `Board_Imu.c`。
- `BSP/Src/Board_Motor.c` + `BSP/Inc/Board_Motor.h`：四轮 Emm42 共享实例（FL=1、FR=2、RR=3、RL=4），EKF 与 Shell 台架共用；避免同 ID 重复注册。双 CAN 映射：FL/RL 在 CAN1，FR/RR 在 CAN2（`Board_Config.h` 的 `BOARD_MOTOR_CAN_*`）。
- `BSP/Src/Board_Localization.c` + `BSP/Inc/Board_Localization.h` 实现 50 Hz 定位任务（prio 4、1024 字栈）。每轮先读位置与 fresh 标志，再发下一拍查询，发布 EKF 和纯里程计快照。
- `BSP/Src/Board_Chassis.c` + `BSP/Inc/Board_Chassis.h`：上层底盘 façade；只依赖控制/定位公共接口，管理 EKF 开关/复位、位姿/状态快照、位置移动/绝对点移动/原地 yaw/速度/保持/停止。上层只包含本头文件；详细契约见 [Docs/Chassis_API.md](../Docs/Chassis_API.md)。
- `BSP/Src/Board_ShellEkf.c`：`ekf status/reset/start/stop`。
- `Model/KF/inc/mecanum_ekf.h`、`Model/KF/src/mecanum_ekf.c`：纯 C EKF/运动学/里程计；主机仿真 `Model/KF/test`。
- `BSP/Src/ffsystem_freertos.c`：FatFs R0.16 的 FreeRTOS 互斥量实现。
- `BSP/Src/Board_Can.c`：CAN1/CAN2 双总线的 pass-all FIFO0 过滤器（bank0/bank14）、启动、CAN2 的 RX0/TX 中断向量和 HAL RX/TX 回调转发（ISR 只入队）。Emm42 的 TX 队列为**每条总线独立 128 帧**，帧内带 `hcan`；一条总线满/bus-off 不会阻塞另一条。
- `BSP/Src/App.c`：先启动 CAN1 再启动 CAN2，`Board_Motor_Init()` 按左右映射注册 4 个电机（FL/RL→CAN1，FR/RR→CAN2）；创建 CAN RX / logo / Shell 任务，并调用 `Board_Log_Init()` 创建低优先级 `log` 任务、`Board_Flow_Init()` 创建 `flow` 任务（prio 2、1024 字栈）、`Board_Imu_Init()` 创建 `imu` 任务（prio 2、512 字栈）、`Board_Chassis_Init()` 统一创建 `ekf`（prio 4、1024 字栈）和 `ctrl`（prio 5、768 字栈）任务（不再创建 LVGL 任务）；logo 任务画完 logo 后退出，CAN RX 任务解析 Emm42 帧。
- `BSP/Src/FreeRTOS_Heap.c`：FreeRTOS heap 数组 `ucHeap`，放在 CCMRAM。
- `BSP/Inc/FreeRTOSConfig.h`、`BSP/Inc/lv_conf.h`、`BSP/Inc/ffconf.h`、`BSP/Inc/Board_Config.h`：配置入口。

## FreeRTOS / 时基

- `configTICK_RATE_HZ=1000`，heap_4 的 40KB `ucHeap` 位于 `.ccmram`（定义在 `BSP/Src/FreeRTOS_Heap.c`），主 SRAM 留给 SD/Console 等 DMA 缓冲（LVGL 已停用，不再占 draw buffer）。
- `configGENERATE_RUN_TIME_STATS=1`、`configUSE_TRACE_FACILITY=1`，run-time 时基用 DWT CYCCNT（`BSP/Src/Board_Perf.c`）；只用于 `cpu`/`lograte` 诊断，不影响调度。
- FreeRTOS 拥有 `SVC_Handler/PendSV_Handler/SysTick_Handler`；`Core/Src/stm32f4xx_it.c` 中这三个弱桩已删除。
- HAL 时基使用 TIM6（CubeMX 的 `VP_SYS_VS_tim6`），优先级 4（高于所有会调用 HAL 超时循环的 DMA/SDIO/SPI ISR，避免 ISR 中 HAL_GetTick 不前进）。
- HAL 时基中断只执行 `HAL_IncTick()`，不调用任何 FreeRTOS API，因此优先级 4 高于 `configMAX_SYSCALL_INTERRUPT_PRIORITY=5` 是安全的。
- 所有会调用 `FromISR` API 的外设中断优先级为 6（数值 >= 5）。

## 屏幕 / logo（LVGL 已停用）

- 屏幕一半受热/硬件损坏后，改用「黑底 + `肥鱼图2.png` 左侧 80×80」临时显示：`BSP/Src/Board_Logo.c`
  调用 `Board_Lcd_Init()` → 黑屏 → 左侧 `(0,0)..(80,80)` 画 `board_logo_rgb565` → 开背光，
  其余区域保持黑色。显示 Y 偏移为 23（原 26 -3，上移 3 px）。`肥鱼图2.png` 为 486×486 方图，缩到
  80×80 RGB565；生成时做阴影提亮（gamma 0.65）和饱和度 ×1.2，避免深蓝头发在屏上发黑。
  生成脚本 `Tools/make_fatfish_logo.py`，预览 `Docs/Board_Logo_preview.png`。
- **右半屏硬件拉扯**：同一张图 `logo right` 放右侧会拉伸变形、放左侧正常；因此默认
  `BOARD_LOGO_SIDE=0`（`logo left`、健康左半屏），不要在右侧放图（除非换屏）。
- Shell 命令 `logo [left|right|both]` 可即时切换，`logo` 默认按该宏。未画 logo 的区域保持黑色。
- 方向测试 `lcdtest orient` 已确认：白色角标出现在右下，说明当前 160×80 横屏坐标方向正确
  （左上=0,0，右下=159,79）。
- **LVGL 当前完全停用**：`App.c` 不再创建 `lvgl` 任务，`Board_Lvgl.c` 无调用者，LVGL 库已被
  链接器移除（`nm` 无 `lv_*`/`Board_Lvgl` 符号）。实测 text 从 270,944 降到 83,600，
  FreeRTOS heap 空闲从约 15.4KB 升到约 27.8KB。以下 LVGL 说明保留给以后换屏恢复。
- SPI1 在 CubeMX 中设置为 **Half-Duplex Master（Simplex_Bidirectional_Master）**，42MHz。
  必须使用 1-line 模式：2-line 发送时 MISO 悬空会导致 OVR 高频中断，CPU 开销会很大。
- 面板物理为竖屏 80×160；当前软件旋转 90° 使用横屏 **160×80**（`MADCTL=0xA8`、X/Y 偏移
  **1/23**；Y 偏移在原 26 基础上 -3，即上移 3 px）。旋转配置集中在 `BSP/Inc/Board_Config.h` 的
  `BOARD_LCD_ROTATION`：0=竖屏 0°（0xC8/26,1）、1=横屏 90°（0x68/1,26，实机上下颠倒）、
  2=竖屏 180°（0x08/26,1）、3=横屏 270°（0xA8/1,26，当前；`BOARD_LCD_Y_OFFSET` 已改 23）；
  若画面上下颠倒，在 1 和 3 之间切换即可。
- 反显设置：`BOARD_LCD_INVERSION` 现为 `0x20`（INVOFF）。实测 `0x21`（INVON）会让白色显示成黑色
  （`lcdtest fill white` 全黑）；改 0x20 后白底/白字正常。若颜色/方向不对，改 `BSP/Inc/Board_Config.h`。
- LVGL（恢复时）使用 16-bit RGB565、两个 160×20 draw buffer，`flush_cb` 通过 DMA 传输并在
  ISR 中调用 `lv_disp_flush_ready()`；UI 定时器每 500ms 更新 SD 状态和 heap；tick 用
  `LV_TICK_CUSTOM` + `BSP/Inc/lv_tick_freertos.h`。
- 屏幕诊断命令（LetterShell）：`lcdtest fill <white|black|red|green|blue|yellow|cyan|magenta|gray|0xRRRR>`、
  `lcdtest bars`、`lcdtest checker`、`lcdtest orient`、`lcdtest init`、`lcdtest speed <2|4|8|16>`
  （SPI1 分频，/2=42MHz）；`logo` 重画大肥鱼。当前 LVGL 没运行，测试后直接 `logo` 恢复。
  `lcdtest orient` 画蓝底 + 逻辑 `(0,0)` 黑色 20×20 + 对角 `(W-1,H-1)` 白色 20×20，
  用于确认屏幕方向/哪半是好的（当前横屏 160×80，白块在 140..159, 60..79）。
  诊断用途：全屏纯色仍有黑斑/条纹 → 面板/FPC/背光硬件；降 SPI 频率后条纹消失 → 信号/时序；
  纯色正常仅 UI 花 → LVGL/刷新问题。

## SD / FatFs

- FatFs 源码来自 `https://github.com/STMicroelectronics/stm32-mw-fatfs`，已复制到工程内 `OpenLib/FatFs`（R0.16）。
- `ffconf.h`：LFN=2（线程安全情况下不能用 LFN=1 的静态缓冲）、`FF_FS_REENTRANT=1`、512B 扇区、无 RTC、无 exFAT。
- FreeRTOS 互斥量通过 `ff_mutex_*` 提供，因此 Shell 命令和以后其他任务访问 FatFs 是串行化的。
- **当前传输是 SDIO DMA**（4-bit、24MHz）：`Board_Sd` 用两块 512B SRAM 缓冲做块级乒乓，`HAL_SD_ReadBlocks_DMA` / `HAL_SD_WriteBlocks_DMA` 每次 1 块搬运：
  - 读：当前块完成后立刻启动下一块，同时 CPU 拷贝当前块到 FatFs 目标；
  - 写：当前块发送期间 CPU 准备下一块，完成后等待卡回到 transfer 状态再发下一块。
- **DMA 收尾 4 word 的根因与修复**：按 RM0090 31.3.2，SDIO DMA 必须设 **`PFCTRL=1`（SDIO 作流控制器）+ 4-beat 突发**。HAL 的 `HAL_SD_*_DMA` 默认用 DMA 流控（PFCTRL=0），在本板上每块收尾会剩 4 个 word：读时 SDIO FIFO 残留 16B（NDTR=4、`RXDAVL=1`），写时卡等最后 16B（NDTR=4、DCOUNT=16）后超时。现在 `Core/Src/sdio.c` 的 RX/TX DMA 初始化为 `Mode=DMA_PFCTRL`、`FIFOMode=ENABLE`、`FIFOThreshold=FULL`、`MemBurst/PeriphBurst=INCR4`，读写完整收尾；`Board_Sd` 改用 `HAL_SD_*_DMA`，日志/`sdtest` 全部走 DMA。另保留 `MX_DMA_Init()` 在 `MX_SDIO_SD_Init()` 前、`HAL_SD_MspInit` 先开 DMA2 时钟、DMA 中断优先级高于 SDIO 的修正。详见 [Docs/Logging.md](../Docs/Logging.md)。
- 1 GB microSD（FAT，960 MB 可用）已上板验证：`sdmount` 成功、`sdtest` PASS（38B 读写校验）、`log write`/`log dump`/`log bench` 通过。
- 上电没插卡不会卡死；启动时挂载失败后，在 Shell 输入 `sdmount` 重挂载。
- 上电没插卡不会卡死；启动时挂载失败后，在 Shell 输入 `sdmount` 重挂载。
- 工程内 `OpenLib/FatFs` 保持上游源码未改；配置和 diskio 都在工程 BSP 内。
- 当前未启用 exFAT（`FF_FS_EXFAT=0`），SD 卡需为 FAT16/FAT32；如需 exFAT 在 `BSP/Inc/ffconf.h` 打开并重新评估 flash/RAM。

## LetterShell / 串口

- 默认 115200 8N1，`Shell` 输入缓冲 `s_shell_buffer[1024]`。LetterShell 按
  `SHELL_HISTORY_MAX_NUMBER + 1 = 6` 均分，单行命令上限约 **169 字符**（原 512B 只有 84 字符，
  加 `Board_ShellFs.c` 时一并放大，便于 `write`/`append` 带引号文本和 LFN 路径）。
- `SHELL_PARAMETER_MAX_NUMBER=8`（命令名 + 最多 7 个参数）；带空格的多词文本请用双引号包成
  一个参数，例如 `write notes.txt "hello world"`。超过 7 个参数的尾部会被 LetterShell 忽略。
- RX 每字节中断放入 StreamBuffer；TX 通过 USART1 DMA 发送，并用静态 SRAM 缓冲分块，避免 CCMRAM 任务栈被 DMA 访问。
- 可用命令：`help`、`sdinfo`、`sdmount`、`sdtest`、`sdblk`（阻塞读扇区 0/1 诊断）、`ls [path]`、`cd <path>`、`pwd`、`heap`，
  `mkdir <dir>`、`touch <file>`、`cat|read <file> [max]`、`write <file> [text...]`、`append <file> [text...]`、
  `edit <file>`（行编辑器，见下），`log info/write/flush/ls/dump/bench`、`lograte [hz] [seconds]`、`cpu [ms]`，
  以及 LetterShell 自带的 `cmds/users/vars/clear` 等。
- `sdtest` 会在 SD 根目录写 `0:/sdtest.txt` 并校验读回，是硬件验证命令。
- 本工程所有 `argc/argv` 风格命令必须用 `SHELL_TYPE_CMD_MAIN`；`SHELL_TYPE_CMD_FUNC`
  是给「按类型解析参数」的 C 函数用的。之前 `ls/cd` 用了 FUNC，带参数时会把字符串
  当整数解析，已一并改正。

## Shell 文件操作与文本编辑器（Board_ShellFs.c）

`BSP/Src/Board_ShellFs.c` 注册 `mkdir`/`touch`/`cat`/`read`/`write`/`append`/`pwd`/`edit` 八个命令，
与原有 `ls`/`cd`/`sdmount`/`sdtest`/`log` 共存：

| 命令 | 作用 / 语义 |
| --- | --- |
| `mkdir <dir>` | `f_mkdir` 新建目录；相对路径从 `cd` 当前目录解析，`0:/...` 或 `/...` 为绝对路径；已存在 `res=8`，父目录不存在 `res=5` |
| `touch <file>` | 不存在则建 0 字节文件；已存在保留原内容（打印大小，不清空）；目录/缺父目录报错 |
| `cat <file> [max]` / `read` | 显示文本：默认最多 2048 字节、硬上限 8192；CR/LF/CRLF 统一显示为 CRLF，控制字节显示为 `.`；超限打印 `is M byte(s); shown N` 提示 |
| `write <file> [text...]` | **覆盖**写：有文本写 `text + CRLF`；无文本把文件截断为 0 字节；不存在则创建；多词用双引号 |
| `append <file> [text...]` | **追加**一行 `text + CRLF`；不存在则创建；原文件末尾不是 CR/LF 时先补 CRLF；无文本追加空行 |
| `pwd` | 显示当前 FatFs 目录（`0:/...`） |
| `edit <file>` | 行编辑器：`show/append/insert/set/del/save/quit`（含别名、`wq`、`cancel`）；固定 **64 行 × 100 字节**，不 malloc；打开不存在的文件可新建，`quit` 未保存则丢弃，只有 `save` 写卡 |

示例（假设卡已 `sdmount`）：

```text
mkdir notes
cd notes
pwd
touch todo.txt
write todo.txt "buy milk"
append todo.txt "call lab"
cat todo.txt
edit todo.txt
```

`edit` 会话示例（`edit> ` 提示符；`edit*> ` 表示有未保存修改）：

```text
edit> show
edit: 2 line(s)
 1: buy milk
 2: call lab
edit> set 2 call lab at 3pm
edit: line 2 updated (15 char(s); unsaved)
edit*> append send report
edit: appended line 3 (11 char(s); unsaved)
edit*> save
edit: saved 3 line(s), 40 byte(s) to 'todo.txt'
edit> quit
```

要点：编辑器内的文本按字面保存，**不**像 shell 命令行那样去引号（`append "x"` 会存成带引号的
`"x"`）；shell 命令行上的 `write`/`append` 才需要双引号包住带空格的文本。`edit` 打开超过 64 行、
单行超过 100 字节或含 NUL/ESC 等二进制控制字节的文件会**拒绝编辑**
（不会截断或改写原文件）；行尾统一按 CRLF 保存；`save` 用 `f_open(FA_CREATE_ALWAYS)` 原地重写，
磁盘满/卡拔出时可能留下部分内容，但 RAM 缓冲会保留、可修复后重试 `save`。未插卡或未挂载时所有
命令立即报错并提示 `sdmount`，不进入 SDIO 超时循环。完整语义、限制和上板测试清单见
[Docs/ShellFs.md](../Docs/ShellFs.md)；主机测试 `mingw32-make -C Test/shell_fs run`（305 项检查）。

## Shell 测试指令（Board_ShellTest.c）

台架调试命令集中在一个文件里，正式业务不要依赖这些命令：

| 命令 | 作用 |
| --- | --- |
| `motor init <id>` | 按 ID 所在总线注册一个 Emm42（id 1..4；FL1/RL4→CAN1，FR2/RR3→CAN2），最多 4 个 |
| `motor list` | 列出已注册电机 |
| `motor status <id>` | 打印快照：使能/位置/转速/状态/电压/电流/编码器/版本/错误计数 |
| `motor enable <id> <0\|1>` | 使能/释放 |
| `motor speed <id> <rpm> [acc]` | 速度模式；rpm 为负表示 CCW，`acc=0` 不曲线加减速 |
| `motor pos <id> <pulses> [abs\|rel] [rpm] [acc]` | 位置模式，默认 rel、600rpm、acc=10；pulses 为负表示 CCW |
| `motor stop <id>` / `clear <id>` / `zero <id> [save]` | 立即停止 / 位置清零 / 设单圈零点 |
| `motor home <id> <0-3>` / `aborthome <id>` / `cal <id>` / `release <id>` | 回零 / 退出回零 / 编码器校准 / 解除堵转保护 |
| `motor query <id>` | 连发 8 条读取命令，等 50ms 后打印快照 |
| `motor raw <id> <hex...>` | 发原始命令（含功能码与校验字节，不含地址） |
| `can` | 打印 CAN1/CAN2 启动状态、各自 ESR、TEC/REC/LEC/BOFF，以及共享 TXQ 统计 |
| `imu test` | 用已知帧（+90°、+1000dps）自测解析器 |
| `imu decode <22 hex>` | 喂一帧原始数据（22 个连续十六进制字符）并打印解析结果 |
| `imu status` | 打印 HWT101 实时快照：yaw/omega、帧数、校验错误、数据年龄 |
| `imu live [ms]` | 在时间窗内每来一帧打印一次（默认 1000 ms，最大 10000 ms） |
| `imu init` | 重新初始化 USART2 / HWT101 接收 |
| `bench sensors [ms]` | 同时采样 LC307 + HWT101，打印帧率/PASS/FAIL（无模块时最多等 6 s） |
| `bench motor <id> [rpm] [ms]` | 自动测试 Emm42：enable → speed → query → stop/disable（默认 60 rpm/1 s，rpm ±1..600） |
| `bench move <fwd\|back\|left\|right> [rpm] [ms]` | 四轮同步：`Board_Motor_SetWheelRpmSync` 逐轮 `sync=1` + ACK 后广播 `FF 66`；四轮不齐不触发 |
| `bench trigger [0..255]` | 广播/指定地址 `FF 66` 同步触发（单电机同步调试用） |
| `flow status` | LC307 快照：ready/valid、帧数、校验/格式/无效帧、config 重试、数据年龄、最新帧；valid 帧 raw 累计与最大幅值 |
| `flow reset` | 清零 `flow status` 的 raw 累计/最大幅值统计（不影响 EKF） |
| `flow test [ms]` | 在时间窗内每来一帧打印一次（默认 1000 ms，最大 10000 ms） |
| `flow init` | 请求后台重新监听/配置 LC307 |
| `flow decode <28 hex>` | 不接模块时离线解析一帧（28 个十六进制字符，无空格） |
| `ekf status` | 打印 EKF 位姿/速度、纯里程计、陀螺仪 yaw/omega、四轮速度/电流/位置、更新/丢拍计数 |
| `ekf reset` | 下一周期把 yaw 对齐当前 HWT101 yaw 并清零位置 |
| `ekf start` / `ekf stop` | 恢复/暂停 EKF 的 4 电机 CAN 查询；台架 `motor`/`bench motor` 前先 `ekf stop` |
| `control status` | 当前控制器、目标、位姿、误差、速度指令与终止原因 |
| `control test status` | 方波进度、圈闭环、失败阶段与启动返回码。段号 1..4 对应前、左、后、右 |
| `control shape rect\|star\|heart ...` | 自动跑矩形/五角星/心形：起点=当前位姿与 yaw，闭合回起点；`control shape status`/`stop` 查看/中止 |
| `control trace` | 停车后读取最近 40 次定位检查。掩码 bit 0..3 依次对应 FL1、FR2、RL4、RR3。见 [定位文档第 4 节](../Docs/Localization.md) |
| `control move <dx_mm> <dy_mm> [ms]` | 相对车体直行/横行（dx 前、dy 左），到位自动停；默认 10000 ms |
| `control vel <vx_mm_s> <vy_mm_s> [ms]` | 车体系速度模式（yaw 保持），超时停；默认 3000 ms |
| `control hold [ms]` / `control stop` | 当前位姿保持（0=一直保持）/ 立即停四轮并 disable |

形状测试：`control shape rect [w_mm] [h_mm] [leg_ms]`、`control shape star [diam_mm] [leg_ms]`、
`control shape heart [width_mm] [leg_ms]`。起点为当前位姿，局部坐标 +x=当前前方、+y=当前左方；
矩形从起点向前 W 再向左 H，五角星为 5 段一笔画（起点=左下顶点），心形为 24 段折线（起点=下尖）；
三种都闭合回起点。默认 rect 1000×600、star/heart 800、leg_ms=30000。
形状采用**连续换向**：第一段做一次预检，之后到当前目标点 20mm 内直接更新下一目标
（`Board_Control_UpdateTarget`，不重新 Stop/预检/使能、不等 300ms settle/120ms），
只有最后一段正常 TARGET 停车；因此 `max_leg_err` 含 20mm 通过半径，不是 8mm 到位误差。
`control shape status` 查看，`control shape stop` 或 `control stop` 中止（多段测试不会在下一段自动重启）。

心形速度曲线：`control shape heart_vel [width_mm] [speed_mm_s]`（默认 800/300）。用
`x_std=16 sin^3 t`、`y_std=13cos t-5cos2t-2cos3t-cos4t` 方程和 128 点采样表；
每拍用**当前实际位置**找最近采样点/相邻线段，得到参数 t 后用方程精确算参考点和切线斜率
（尖点导数为 0 时用该段弦方向）。速度幅值固定为设定值，位置误差只修正方向；
最后一段走到 90% 或过顶部后回到心尖 5mm 内即停车（不在尖点继续追，避免前后跑）；
起点最初半段只用外向切线。控制层用 `Board_Control_UpdateVelocity()` 连续更新，
不逐段 Stop/预检；总超时 120s。

测试任务的周期四轮电压查询默认关闭（`BOARD_CONTROL_TEST_VBUS_QUERY=0`）：ID1/ID2 无 ACK 的电压查询
会拉高 CAN TEC，长时间测试可能把 CAN1 拉到 bus-off；关闭后 `vbus` 字段为 0，snapshot 电流仍统计。
需要电压请用 `motor query` 手工查（注意 1/2 无 ACK 的风险）。若 `control shape` 显示 STARTED 但不动，
先看 `control shape status` 的失败原因和 `can` 的 BOFF/TEC；CAN1 bus-off 时 FL/RL 位置反馈会缺失，
首段预检会因 `wheel_ok=0` 返回 `-2/EKF`。

示例：

```text
motor init 1
motor enable 1 1
motor speed 1 300 10
motor pos 1 32000 rel 600 10
motor query 1
```

注意：`imu test/decode` 只验证解析算法，不代替真实串口；实时数据用 `imu status/live`
（HWT101 已绑定 USART2/U14，115200）。`flow decode` 同样可离线验证 LC307 解析器；实机需把模块
接 CN9（USART6，TX/RX 交叉、共地、5V），`flow status` 中 `ready=1` 才表示模块已初始化并收到帧。
`bench sensors` 适合一键验证两个传感器；`bench motor` 会让电机短时转动，执行前确认机构安全。
完整台架步骤/预期输出/结果记录表见 [Docs/BenchTest.md](../Docs/BenchTest.md)。

## 第三方库位置（全部在工程内）

- `OpenLib/FatFs`：来自 `https://github.com/STMicroelectronics/stm32-mw-fatfs`（R0.16），完整复制（已去掉 `.git`），未修改源码。
- `OpenLib/lvgl-release-v8.3`：LVGL 8.3.11，复制了 `src/`、`lvgl.h`、`lv_conf_template.h`、`LICENCE.txt`、`README.md`；
  未复制 `demos/`、`examples/`、`tests/`、`docs/`、`scripts/` 等构建不使用的内容。配置在工程 `BSP/Inc/lv_conf.h`。
- `OpenLib/letter-shell`：完整复制（已去掉 `.git`）；只在其 `src/shell_ext.h` 增加 `#include <stddef.h>`，
  修复 GCC 编译找不到 `size_t` 的问题。
- `OpenLib/FreeRTOS`：FreeRTOS V11.1.0 内核源码（原 `BSP/rtos` 迁移而来），配置在 `BSP/Inc/FreeRTOSConfig.h`，heap 数组在 `BSP/Src/FreeRTOS_Heap.c`。

## 电机 / 陀螺仪驱动库（Drivers）

- `Drivers/Emm42`：从共享库 `OpenLib\驱动\Emm42` 复制的新库。旧的 `can.c/h` 缺陷已
  修正，命令扩展为启停、速度/位置、同步、回零、校准、清位置、解除堵转以及状态/
  电压/电流/编码器/脉冲读取等（详见库内 README）。旧的 0xFB（Emm57）接口不再包含。
- `Drivers/HWT101`：从共享库 `OpenLib\驱动\HWT101` 复制的纯解析库；不占用 HAL_UART
  回调。新板 HWT101 接在 **USART2（PA2/PA3，U14）**，115200 8N1；`Board_Imu` 已绑定
  USART2（`USART2_IRQHandler` 只入 StreamBuffer，`imu` 任务解析并发布快照）。
- `Drivers/LC307`：优象/WHEELTEC LC307 光流解析与配置命令库（纯 C，不依赖 HAL/RTOS）。
  手册/配置表/官方 F4 例程见 `资料/光流计/WHEELTEC LC307光流模块附送资料`；协议和接线见
  [Docs/OpticalFlow_LC307.md](../Docs/OpticalFlow_LC307.md)。应用层 `Board_Flow` 绑定
  USART6（CN9，19200）并自动监听/配置；离线 `flow decode` 已验证，实机已出数。
- 工程启动时 `App_Init()` 创建 `App_CanRxTask`、注册 `emm42_motor_set_rx_notify()`，然后
  先 `Board_Can1_Start()` 再 `Board_Can2_Start()`（CAN2 过滤器寄存器挂在 CAN1 上，必须先启 CAN1）。
  CAN1/CAN2 都配置为 1Mbps、pass-all 过滤器放 FIFO0，各自打开 RX0/TX 中断（优先级 6）。
  `HAL_CAN_RxFifo0MsgPendingCallback` 把 `hcan` 传给 `emm42_motor_can_rx_isr()` 入队；
  `App_CanRxTask` 收到任务通知后调用 `emm42_motor_process_rx()`，驱动按 `(hcan,address)`
  找到对应电机。其它任务用 `emm42_motor_get_snapshot()` 取副本。
  **发送侧**：Emm42 驱动用 128 帧 TX 队列，帧内带 `hcan`，命令入队后立即 kick；两条总线共用
  该队列；`HAL_CAN_TxMailbox0/1/2CompleteCallback` 调用 `emm42_motor_tx_isr()` 继续泵队列。
  队列空时 ISR 只返回，下一次入队重新 kick，避免死锁。`CAN1_TX_IRQHandler`、`CAN2_RX0_IRQHandler`、
  `CAN2_TX_IRQHandler` 在 `Board_Can.c`（`CAN1_RX0_IRQHandler` 仍在 `Core/Src/stm32f4xx_it.c`）。
  `Board_Motor_Init()` 启动后注册 4 个电机：FL=1、FR=2、RR=3、RL=4；映射见
  `Board_Config.h` 的 `BOARD_MOTOR_CAN_*`（**FL/RL→CAN1，FR/RR→CAN2**），Shell `motor` 与
  `Board_Localization` 共用这些实例。`Board_Motor_SetWheelRpmSync()` 触发时在 CAN1/CAN2 各发一次
  广播 `FF 66`，并保留单独 addressed ID1（之前单 CAN 广播曾漏 ID1）。若改接线/ID，修改
  `BOARD_MOTOR_ID_*` 与 `BOARD_MOTOR_CAN_*`，并同步 `Board_Motor_CanForId()`。
- CAN1/CAN2 参数：Prescaler=3、BS1=10TQ、BS2=3TQ，ABOM/NART 使能，1Mbps；引脚
  **CAN1=PD0(RX)/PD1(TX)（CN3）**、**CAN2=PB12(RX)/PB13(TX)（CN4）**。每条总线两端各 120Ω
  （总线间不要互相并联终端）。`.ioc` 已设置 CAN2 为 1Mbps；**不要**在 `.ioc` 里启用 CAN2_RX0/TX
  NVIC 生成到 `stm32f4xx_it.c`，否则会与 `Board_Can.c` 的向量重复；CAN2 的 NVIC 由 `Board_Can2_Start()`
  打开。`.ioc` 中已启用 CAN1_RX0_IRQn（优先级 6）；`Makefile.extra` 已把
  `Drivers/Emm42/src`、`Drivers/HWT101/src`、`Drivers/LC307/src`、`Model/KF/src` 加入构建。
- **50 Hz 定位**。每 20 ms 收上一批位置应答，四轮齐时用位置差和实际间隔算轮速。
  随后发 4 个位置查询（`0x36`），每 10 个更新周期追加 4 个电流查询（`0x27`）。
  HWT101 提供 `yaw/omega`，`ekf` 优先级 4，`canrx` 优先级 6。默认
  **不自动查询**（`BOARD_EKF_AUTO_START=0`），接好电机后 `ekf start`。
  实测四轮已上电时：位置查询 100Hz 下 `wheel ok=1`、`missed` 0~100，前/后/左/右位移
  约 ±11~12 cm，CAN TEC 回 0~8。`ekf status` 查看；参数/标定见
  [Docs/Localization.md](../Docs/Localization.md)。台架测试电机前先 `ekf stop`。
- LC307：`Drivers/LC307` 只做解析/配置命令；`Board_Flow` 在 USART3 上以 19200 收发，
  `USART3_IRQHandler` 定义在 `Board_Flow.c`，RX 中断只写 StreamBuffer；`flow` 任务
  负责 1.5s 监听、162 个寄存器配置、重试、快照发布（prio 2、1024 字栈）。

## 构建

在装了 `arm-none-eabi-gcc` 的环境（例如 Git Bash/CLion 自带 mingw32-make）执行：

```sh
make -j8
```

已实测本机的 `C:\Program Files\JetBrains\CLion 2024.2.3\bin\mingw\bin\mingw32-make.exe`
可以完成干净构建。产物在 `build/`：

- `build/Mangguo.elf`
- `build/Mangguo.hex`
- `build/Mangguo.bin`

2026-12-29 诊断版使用 ARM GCC 9.3.1，`arm-none-eabi-size` 结果为
text 126668、data 41100、bss 51960，CCM 中另有 40KB FreeRTOS heap（上板实测
`heap` 空闲 **7784 B**，2026-12-27，默认 `ekf` off、无电机；此前 `imu` 后约 12KB）。
（含 `cpu`/`lograte`、run-time stats、`flow`、`imu`、`ekf` 任务与 LC307 配置表；日志 CPU 占用实测见
[Docs/Logging.md](../Docs/Logging.md) 6.1；EKF 主机仿真见 [Model/KF/README.md](../Model/KF/README.md)。）
`text` 已包含日志命令与 `sdblk` 诊断；LVGL 未链接。LetterShell 上游的
strict-aliasing 告警已用 `-fno-strict-aliasing` 处理，当前干净构建无告警。

## CubeMX 重新生成后的检查清单

`.ioc` 已包含：PA4/PC4/PC5/PA6/PA15、SPI1 half-duplex、SPI1_TX(DMA2 Stream5)/SDIO_RX/SDIO_TX/USART1_TX DMA、
对应 NVIC（含 DMA2_Stream5）、TIM6 时基、CAN1 1Mbps（PD0/PD1）和 CAN1_RX0 NVIC、USART1/2/3、UART4、USART6、
I2C1/I2C2、TIM1 CH1~CH4、TIM2 32 位计数器、PC0~PC2 按键、PC13 LED、PE0/PE1/PB8/PB9 低边开关。

> 2026-12-21 同步时发现原 `.ioc` 缺少 SPI1_TX DMA，而 `Board_Lcd.c` 用 `HAL_SPI_Transmit_DMA()`
> 刷屏，缺 DMA 时 HAL 会访问空的 `hdmatx`。已补 `SPI1_TX → DMA2 Stream5 / Channel 3` 和
> DMA2_Stream5 中断（优先级 6）；重新生成后确认 `Core/Src/spi.c` 有 `hdma_spi1_tx`、
> `stm32f4xx_it.c` 的 `DMA2_Stream5_IRQHandler` 调用 `HAL_DMA_IRQHandler(&hdma_spi1_tx)`。

### 命令行重新生成（本机验证可用）

```text
# script.txt
generate code D:\<工程根>\Core\
exit
```

```sh
"C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeMX\STM32CubeMX.exe" ^
  -q -i D:\<工程根>\Mangguo.ioc -s script.txt
```

- `generate code` 的参数必须是 **`<工程根>\Core\`**。若传工程根，CubeMX 会把输出写到根目录的
  `Src/`、`Inc/`，既不是工程的 `Core/` 布局，也可能不保留 USER CODE；详见
  [Docs/CubeMX_Sync_2026-12-21.md](../Docs/CubeMX_Sync_2026-12-21.md)。
- 生成后如出现 `Core/MXTmpFiles/` 或 `*_save`，直接删除（已在 `.gitignore` 忽略）。
- 生成只改动 `Core/Src`、`Core/Inc`、`.mxproject`；`Makefile`、链接脚本、`BSP/` 不动。

重新生成后先确认以下手工点仍然保留：

1. `Core/Src/stm32f4xx_it.c`
   - 删除 CubeMX 重新生成的 `SVC_Handler`、`PendSV_Handler`、`SysTick_Handler`（FreeRTOS 接管）。
   - `TIM6_DAC_IRQHandler` 中必须有 `HAL_TIM_IRQHandler(&htim6);`（CubeMX 6.5 生成的是空函数体）；
     本工程把它放在 `USER CODE BEGIN TIM6_DAC_IRQn 0` 内，CubeMX 重新生成时会保留。
2. USART3 / LC307、USART2 / HWT101
   - `USART3_IRQHandler` 由 `BSP/Src/Board_Flow.c` 定义，`USART2_IRQHandler` 由
     `BSP/Src/Board_Imu.c` 定义（均为 Direct register + StreamBuffer）。`.ioc` 未开启 USART2/3
     全局中断；若在 CubeMX 中打开对应 global interrupt，生成后必须删除 `stm32f4xx_it.c`
     里的同名 handler，否则链接重复。
   - `Board_Flow` 运行时把 USART3 设为 **19200**，`Board_Imu` 把 USART2 设为 **115200**；
     `MX_USART3_UART_Init` 的 115200 会被 `Board_Flow` 覆盖，重新生成后不要改回逻辑。
3. `Core/Src/sdio.c`
   - `HAL_SD_Init` / `HAL_SD_ConfigWideBusOperation` 失败时改为 `return`，不要 `Error_Handler()`；
     没插卡时不能死机。PA15 卡检测在 `USER CODE BEGIN SDIO_Init 0` 中，CubeMX 会保留。
   - 当前 `ClockDiv=0`（24MHz）、4-bit；`HAL_SD_MspInit` 的 USER CODE 里先 `__HAL_RCC_DMA2_CLK_ENABLE()`；
     否则 DMA 流寄存器写入可能被忽略。RX/TX DMA 必须保留 `Mode=DMA_PFCTRL`、FIFO ENABLE/FULL、
     `MemBurst/PeriphBurst=INCR4`；改回 `DMA_NORMAL` 会重现收尾 4 word 缺失（详见 SD 节）。
4. `Core/Src/main.c`
   - USER CODE 2 中保留 `App_Init(); vTaskStartScheduler();`；SysInit 中保留 `Board_EarlyInit();`。
   - 生成后 `MX_DMA_Init()` 通常排在 `MX_SDIO_SD_Init()` 之后；本工程手工把它移到 `MX_GPIO_Init()` 之后、
     SDIO 之前（DMA2 时钟必须先开，HAL_SD_MspInit 才能正确写 DMA 流）；重新生成后检查顺序。
5. `STM32F407VETx_FLASH.ld`
   - 保留 `.shell_command` 输出段以及 `_shell_command_start/_shell_command_end`，否则 LetterShell
     找不到 `SHELL_EXPORT_CMD` 命令。
6. `Makefile`
   - 保留 `OPT = -O2` 和 `include Makefile.extra`。`Makefile.extra` 负责工程内 `OpenLib`/BSP/`Drivers` 用户驱动源文件列表。
7. CAN1 / CAN2
   - 保持 `.ioc` 中 CAN1/CAN2 都 1Mbps、ABOM/NART 使能、CAN1_RX0 NVIC 使能；引脚必须是
     **CAN1=PD0(RX)/PD1(TX)**、**CAN2=PB12(RX)/PB13(TX)**，不要回到 PA12。
     重新生成后确认 `Core/Src/can.c` 的 CAN1 GPIO 是 `GPIOD, GPIO_PIN_0|GPIO_PIN_1`、
     CAN2 GPIO 是 `GPIOB, GPIO_PIN_12|GPIO_PIN_13`，且两路的 Prescaler/BS1/BS2 都是 3/10TQ/3TQ；
     `Core/Src/stm32f4xx_it.c` 里的 `CAN1_RX0_IRQHandler` 调用了 `HAL_CAN_IRQHandler(&hcan1)`。
     CAN2 的 RX0/TX 向量由 `Board_Can.c` 提供，**不要**让 CubeMX 再生成一份。
8. SPI1 / LCD
   - 不要把 PA5/PA7 改回 `Full_Duplex_Master`，否则 SPI1 会回到 2-line 并产生 OVR 抖动。
   - 保持 PC4=LCD_DC、PC5=LCD_RST、PA6=LCD_BL、PA4=LCD_CS，`Core/Inc/main.h` 应生成
     `LCD_DC_*`、`LCD_RST_*`、`LCD_BL_*`、`LCD_CS_*` 宏（`BSP/Src/Board_Lcd.c` 直接使用）。
9. TOF 候选口
   - PB0/PB1/PB2/PE7/PE8/PE10 暂不配置（H4/H5/H6 哪个插 TOF 未确认）；确认后再按
     `Docs/HardwarePinout.md` 3.7 节把对应 INT 配成输入、SHUT 配成输出。不要重新把 PB0 配成输出。
10. CubeMX 重写生成的 C 文件时曾破坏 USER CODE 中的中文 UTF-8 注释；`Core/` 下的用户注释已改为 ASCII，
   后续新增用户代码建议在 `BSP/` 中写中文注释。

## 硬件验证注意

当前通过远程 CMSIS-DAP v2（Horco，COM8 UART）已能烧录并查看 Shell；电机和光流尚未接。
建议按顺序验证：

1. 上电看串口是否输出 `CAN1 start OK, CAN2 start OK` 和 FatFs 挂载信息，输入 `help` / `sdinfo`；
2. 电机：上电已自动注册 FL1/FR2/RR3/RL4；先 `ekf stop`（让出周期查询），再
   `motor enable <id> 1`、`motor speed <id> 100` 看是否转动，`motor query <id>` 检查电压/电流/位置回传；
   `can` 看 TEC/REC 是否正常；单轮方向可用 `bench motor <id> 60 1000`；
3. 陀螺仪：`imu test` 验证解析器输出 +90°/1000dps；接好 USART2/U14 后用 `imu status`/`imu live 1000` 看真实帧；
   传感器一键验证用 `bench sensors 2000`；
4. 定位：`ekf status` 看 EKF/纯里程计/陀螺仪/四轮速度电流；按 [Docs/Localization.md](../Docs/Localization.md)
   标定轮向、X 手性、HWT101 yaw 方向、轮径/轮心距；`ekf start` 恢复任务；
5. 插入卡后 `sdmount`、`sdinfo`、`sdtest`；
6. 看屏幕是否出现 Mangguo UI（PA6 背光应被 `Board_Lcd_SetBacklight(1)` 拉高；PC4/PC5 接 DC/RST）；
7. 如果屏有花屏/颜色不对：确认 42MHz 是否稳定（可将 SPI1 Prescaler 改为 /4）、确认面板是否为 ST7735S
   以及 PC4/PC5/PA6 是否与原理图一致；
8. 双 CAN 实车联调前确认 CAN1（PD1/PD0→CN3）接 ID1/ID4、CAN2（PB13/PB12→CN4）接 ID2/ID3，
   每条总线两端各 120Ω，再用 `can` 分别看两路 TEC/REC 是否正常；
9. 需要看 FreeRTOS 栈用量时，可在 Shell/调试器里加 high-water-mark 打印。
