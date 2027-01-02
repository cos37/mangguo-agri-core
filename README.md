# 芒果农芯 · Mangguo AgriCore

**面向「奥凯杯」智慧农装大赛 B 类的 STM32F407 智慧农装控制主板固件。**

Mangguo AgriCore 是一块自研控制主板的完整固件工程：以 STM32F407VET6 为核心，
FreeRTOS 调度，集成 0.96" ST7735S 彩屏（当前直接显示大肥鱼 logo，LVGL 任务已停用）、
SDIO/FatFs 存储、LetterShell 调试终端，以及 Emm42 闭环步进电机 CAN 总线、HWT101
单轴陀螺仪、LC307 光流模块驱动库和 100 Hz 麦轮里程计 + 陀螺仪 EKF。

> 当前版本：`v0.1.0`（第一版，bring-up 阶段）。
> 编译与主机侧协议自测已通过；实机 LCD / SD / CAN / IMU 联调仍在进行，
> 引脚和接口可能随硬件改版调整。

## 功能概览

| 模块 | 实现 |
| --- | --- |
| 主控 | STM32F407VET6，168 MHz，512 KB Flash，192 KB RAM（128 KB SRAM + 64 KB CCM） |
| RTOS | FreeRTOS V11.1.0，heap_4，40 KB heap 放在 CCMRAM |
| 显示 | HS096T01H13 0.96" 80×160 ST7735S（当前软件旋转 90° 为 160×80 横屏）；屏幕一半损坏（右半屏硬件拉扯、左半屏正常），LVGL 已停用并移出链接；`肥鱼图2.png` 映射到左侧 80×80 (0,0)..(80,80)，其余涂黑；Y 偏移 23（26-3，上移 3 px） |
| 存储 | SDIO 4-bit 24 MHz **纯 DMA**（DMA2 Stream3/6，PFCTRL + 4-beat 突发），512 B 乒乓缓冲，FatFs R0.16，PA15 卡检测；已装 1 GB microSD |
| 日志 | `Board_Log`：32 KB SRAM 环形缓冲 + 低优先级 `log` 任务 4 KB 批量写 FatFs，4 MB 分段 `LOGxxxx.BIN`；`log write` 手动日志、`log dump` 回读；详见 [Docs/Logging.md](Docs/Logging.md) |
| 调试终端 | LetterShell，USART1 115200 8N1，RX 中断 + StreamBuffer，TX DMA |
| 电机 | CAN1 1 Mbps，张大头 Emm42 V5.0 闭环步进，支持多机同步 / 回零 / 状态读取 |
| 姿态 | HWT101 单轴陀螺仪：USART2（PA2/PA3）115200 8N1，`Board_Imu` 任务解析并发布快照 |
| 光流 | LC307（优象/WHEELTEC）解析/配置库 + `Board_Flow`；USART3（CN10）19200 8N1，50 Hz 14 字节帧，自动监听/配置/重试；见 [Docs/OpticalFlow_LC307.md](Docs/OpticalFlow_LC307.md) |
| 定位 | 50 Hz `ekf` 任务，异步采集 Emm42 位置，融合四轮里程计和 HWT101 yaw/omega。光流尚未接入。见 [定位与中止诊断](Docs/Localization.md) |
| 运动控制 | 当前 50 Hz 控制/EKF、PD+FF（LQR 可选）、临时 0.3m/s 调试；直行/横行 + yaw 保持，`Model/Lqr` 内环 LQR + 外环位置；`control move/vel/hold/stop`；四轮用 `Board_Motor_SetWheelRpmSync` 同步下发；见 [Docs/Lqr.md](Docs/Lqr.md) |
| 工程 | STM32CubeMX 6.5.0 + FW_F4 V1.27.1，GCC Makefile |

## 硬件连接

> 当前硬件为「核心板（STM32F407VET6）+ 底板」结构，完整引脚表以从嘉立创 EDA 网表
> 整理的 [Docs/HardwarePinout.md](Docs/HardwarePinout.md) 为准。下表列出固件当前使用的引脚。

| 功能 | 引脚 | 说明 |
| --- | --- | --- |
| LCD CS | PA4 | 低有效 |
| LCD SCK / MOSI | PA5 / PA7 | SPI1 1-line，42 MHz |
| LCD DC / RST / 背光 | PC4 / PC5 / PA6 | DC 命令/数据选择；RST 低有效；背光低边开关，高 = 亮 |
| SDIO | PC8–PC12、PD2 | D0–D3、CK、CMD |
| SD 卡检测 | PA15 | 上拉输入，插入为低 |
| 调试串口 | PA9 / PA10 | USART1，115200 8N1（CH340N USB-C / 核心板 H1） |
| HWT101 | PA2 / PA3 | USART2，115200 8N1，核心板 U14；`Board_Imu` 已绑定 |
| LC307 光流 | PD8 / PD9 | USART3，19200 8N1，底板 CN10（TX/RX 交叉、共地、5V） |
| 扩展串口 | PD8/PD9、PA0/PA1、PC6/PC7 | USART3(LC307) / UART4 / USART6，对应底板 CN10 / CN2 / CN9；K230 待定 |
| CAN1 | PD1 / PD0 | 1 Mbps（TX / RX），经底板 U10 → CN3，接 Emm42 |
| CAN2 | PB13 / PB12 | 经底板 U11 → CN4（当前未启用） |
| 舵机 | PE9 / PE11 / PE13 / PE14 | TIM1 CH1~CH4，底板 J1~J4 |
| 按键 / LED | PC0 / PC1 / PC2、PC13 | KEY1~KEY3 低有效；LED2 高 = 亮 |
| 12V 低边开关 | PE1 / PE0 / PB8 / PB9 | CN5 / CN6 / CN7 / CN8，高 = 通，上电默认关 |
| SWD | PA13 / PA14 | 下载与调试（核心板 H1） |

> PA6 不再作为 SPI1 MISO，改为 LCD 背光控制。1-line 模式是为了避免 MISO 悬空
> 导致 SPI 接收溢出（OVR）高频中断。PB0/PB1/PB2/PE7/PE8/PE10 是底板 H4/H5/H6 三个
> 6P TOF 候选口的 INT/SHUT，实际插哪个口尚未确认，固件暂不配置这些脚。

## 软件结构

```text
.
├─ Core/                  # CubeMX 生成：时钟、GPIO、CAN、SDIO、SPI、USART、中断
├─ BSP/                   # 板级支持
│  ├─ Inc/                # 板级头文件与 FreeRTOS/LVGL/FatFs 配置
│  └─ Src/                # LCD、LVGL、SD、Console、Shell、CAN、App 任务
├─ Drivers/
│  ├─ CMSIS/              # ARM CMSIS
│  ├─ STM32F4xx_HAL_Driver/
│  ├─ Emm42/              # Emm42 V5.0 CAN 驱动库（含用法与迁移说明）
│  ├─ HWT101/             # HWT101 字节流解析库
│  └─ LC307/              # LC307 光流解析/配置库
├─ Docs/                  # 硬件引脚表、CubeMX/BSP 同步说明、上层接口
│  ├─ HardwarePinout.md   # 核心板/底板网表引脚映射
│  ├─ Chassis_API.md      # 上层底盘接口契约（Board_Chassis）
│  └─ CubeMX_Sync_2026-12-21.md  # 本次硬件适配的配置与手工补丁说明
├─ OpenLib/               # 工程内第三方库
│  ├─ FreeRTOS/           # V11.1.0 内核
│  ├─ lvgl-release-v8.3/  # LVGL 8.3.11
│  ├─ FatFs/              # FatFs R0.16
│  └─ letter-shell/       # LetterShell
├─ Mangguo.ioc            # CubeMX 工程文件
├─ Makefile               # CubeMX 生成 + Makefile.extra 扩展
├─ Makefile.extra         # BSP / OpenLib / Drivers 源文件与头文件路径
├─ flash.sh               # OpenOCD 一键编译 + 烧录
└─ STM32F407VETx_FLASH.ld # 链接脚本（含 LetterShell 命令段）
```

### 任务划分

| 任务 | 优先级 | 栈（字） | 职责 |
| --- | --- | --- | --- |
| `logo` | 2 | 1024 | 上电画一次大肥鱼 logo 后退出（LVGL 不再创建） |
| `canrx` | 6 | 512 | 解析 Emm42 CAN 回传 |
| `flow` | 2 | 1024 | LC307 USART3 监听/配置/解析/快照（`Board_Flow`） |
| `imu` | 2 | 512 | HWT101 USART2 解析/快照（`Board_Imu`） |
| `ekf` | 4 | 1024 | 50 Hz 四轮里程计 + HWT101 EKF，异步轮询并发布定位快照（`Board_Localization`） |
| `ctrl` | 5 | 768 | 50 Hz 直行/横行，PD+FF 默认，LQR 可选，麦轮逆运动学与四轮同步（`Board_Control`） |
| `shell` | 3 | 2048 | LetterShell 与 SD 挂载 |
| `log` | 1 | 2048 | 低优先级日志任务：环形缓冲 → 4 KB 批量 FatFs 写入 / 分段 / sync |

**上层底盘接口**：上层任务只包含 [`BSP/Inc/Board_Chassis.h`](BSP/Inc/Board_Chassis.h)，通过
`Board_Chassis_Init`、`EnableLocalization`、`GetPose/GetStatus`、`Move/MoveTo/TurnTo/TurnBy`、
`SetVelocity/Hold/Stop` 使用底盘，不直接依赖 `Board_Control`/`Board_Localization`/`Board_Motor`。
接口、状态机、错误码和并发约束见 [Docs/Chassis_API.md](Docs/Chassis_API.md)。

### 几个设计取舍

- **SPI1 用 1-line**：面板只写不读，MISO 悬空会在 2-line 模式下产生 OVR 中断风暴。
- **LCD 控制线独立**：新核心板 DC=PC4、RST=PC5、背光=PA6（低边 MOS 栅极，高 = 亮），
  发送命令不再影响背光；旧板 PD3 复用 DC/背光的做法已废弃。
- **TOF 口未定**：底板 H4/H5/H6 三个 6P 排母的 pin5/pin6 复用为 INT/SHUT，但实际插
  TOF 的口尚未确认，固件先不占用这些 GPIO（PB0 已从输出列表中移除）。
- **屏幕半坏临时方案**：屏幕一半损坏，停用 LVGL（任务不创建、库从链接中移除），
  直接写 ST7735S：黑底 + `肥鱼图2.png` 映射到左侧 `(0,0)..(80,80)`，其余区域涂黑；
  `BOARD_LCD_Y_OFFSET=23`（26-3，上移 3 px）。`BOARD_LOGO_SIDE=0`（左侧，健康半屏；
  右半屏有硬件拉扯，同一张图放右边会变形，放左边正常）。`logo left|right|both` 可在 Shell
  里切换，`logo` 默认按 `BOARD_LOGO_SIDE`。测屏命令 `lcdtest` 保留。
- **内存分区**：FreeRTOS heap 放 CCMRAM；SD 乒乓缓冲、Console DMA 缓冲放主 SRAM
  （DMA 不能访问 CCM）；LVGL 已停用，不再占用 draw buffer。
- **SD 乒乓是块级重叠**：STM32F4 的 SDIO HAL 单 DMA 流不支持硬件双缓冲，
  这里用两块 512 B 缓冲做块级重叠。传输是 **SDIO DMA**（4-bit 24 MHz）。关键配置：按
  RM0090 31.3.2 设 `DMA_SxCR.PFCTRL=1`（SDIO 作流控制器）+ 4-beat 突发；若用 HAL 默认的
  DMA 流控（PFCTRL=0），读写都会在最后 4 个 word 处停住（NDTR=4：读丢尾 16 B，写卡等 16 B）。
  修正后读写完整，日志真正走 DMA；多块 DMA 未启用（`Board_Sd` 逐块 512 B 调用）。
- **日志不阻塞传感器**：生产者只写 32 KB 环形缓冲（短互斥区，满则丢弃并计数），
  `log` 任务批量落盘；手动日志 `log write` 会立即 flush。无运行期 malloc。
- **ISR 只搬运**：CAN 中断只把原始帧放进固定容量队列，协议解析在任务里做；
  电机状态通过快照读取，避免跨任务读到半更新数据。LC307 的 USART3 RX 中断只向
  StreamBuffer 写字节，帧解析/配置在低优先级 `flow` 任务里；快照用互斥量整块拷贝。
- **LC307 上电配置**：模块上电后必须先按 `0xAA → 0xAB → 0xBB×162 → 0xDD` 配置；`Board_Flow`
  先监听 1.5 s，模块已在输出则跳过配置，否则发配置并等第一帧；失败每秒重试。高度要由
  TOF/其他传感器提供，LC307 的 `ground_distance` 只是预留字段。
- **HWT101 实时接入**：USART2 RX 中断只写 StreamBuffer，`imu` 任务解析并发布快照；
  `imu status` 看实时 yaw/omega/帧计数/年龄，`imu live [ms]` 按帧打印；
  `imu test/decode` 保留解析器离线自测。`bench sensors` 同时统计 LC307 + HWT101 帧率。
- **50 Hz 定位（当前无光流）**：`Board_Localization` 每拍发 4 电机位置（`0x36`），电流每
  10 拍查一次；用位置差/实际采样间隔算轮速，进 EKF 并用 HWT101 `yaw/omega` 校正；
  `Board_Motor` 统一 4 个电机对象，`ekf` 与台架 `motor` 命令共用。**默认不自动查询**
  （`BOARD_EKF_AUTO_START=0`），接好电机后 `ekf start`。实车四轮已测：位置查询 100Hz 下
  `wheel ok=1`、前/后/左/右 1.2 s 位移约 ±11~12 cm，CAN TEC 回 0~8；详见
  [Docs/Localization.md](Docs/Localization.md)。台架测电机前先 `ekf stop`，测完 `ekf start`。
- **无运行期 malloc**：队列、订阅表、缓冲区全部静态分配。

## 快速开始

### 依赖

- `arm-none-eabi-gcc`（实测 9-2020-q2-update，更新版本一般也可）
- `make` 或 `mingw32-make`
- 仅修改外设配置时需要 STM32CubeMX 6.5.0 + FW_F4 V1.27.1

### 编译

```sh
git clone https://github.com/cos37/mangguo-agri-core.git
cd mangguo-agri-core
make -j8
```

产物在 `build/`：

- `build/Mangguo.elf`
- `build/Mangguo.hex`
- `build/Mangguo.bin`

### 烧录

推荐使用仓库自带的 OpenOCD 脚本，会自动增量编译、下载、校验并复位：

```sh
./flash.sh                 # Git Bash / Linux / macOS
bash flash.sh              # Windows PowerShell / CMD
```

默认使用 ST-Link；DAP-Link / CMSIS-DAP 用：

```sh
./flash.sh -i cmsis-dap
```

常用选项：

```sh
./flash.sh --no-build      # 只烧录现有 ELF，不编译
./flash.sh --dry-run       # 只打印 OpenOCD 命令
./flash.sh -f other.elf    # 指定固件
./flash.sh --help          # 全部选项
```

脚本会自动查找 `openocd`（支持 `OPENOCD=/path/to/openocd` 覆盖）、
`make`/`mingw32-make` 和 OpenOCD scripts 目录。需要 OpenOCD 0.12 或更新版本。
已在 Horco 远程 CMSIS-DAP v2（`VID:PID=0xFAED:0x4870`，自带 UART=COM8）上验证
`bash flash.sh --no-build -i cmsis-dap`：OpenOCD 用 `interface/cmsis-dap.cfg` + `target/stm32f4x.cfg`，
`Verified OK`；脚本会把 MSYS 的 `/mnt/<盘符>/...` 自动转成 OpenOCD 可识别的 `D:/...`。

也可以直接使用 STM32CubeProgrammer：

```sh
STM32_Programmer_CLI -c port=SWD -w build/Mangguo.hex -v -rst
```

### 核心板 bring-up：LED 闪烁测试

独立裸机测试见 [Test/led_blink/README.md](Test/led_blink/README.md)：只配置 PC13 = LED2
（高电平点亮），以 1 Hz 闪烁，用来确认核心板最小系统（供电/复位/GPIO/LED）。不依赖
HAL、FreeRTOS、LVGL、SD、CAN；烧录测试固件会覆盖主固件，测完用 `./flash.sh` 重新烧回。

```sh
mingw32-make -C Test/led_blink
./flash.sh --no-build -f Test/led_blink/build/led_blink.elf
```

### 大肥鱼 logo（左侧 80×80）

屏幕一半损坏时的临时显示：`资料/肥鱼图2.png`（486×486）映射到 80×80 RGB565，放在
160×80 横屏的左侧 `(0,0)..(80,80)`，其余区域涂黑（即右半屏全黑）。显示 Y 偏移由 26
改为 23（上移 3 px）。图2 的深蓝头发在 0.96" 屏上偏暗，生成时做了阴影提亮（gamma 0.65）
和饱和度 ×1.2，让头发呈明显蓝色。图像生成脚本：
[Tools/make_fatfish_logo.py](Tools/make_fatfish_logo.py)，预览：
[Docs/Board_Logo_preview.png](Docs/Board_Logo_preview.png)。LVGL 任务已停用，开机由 `logo`
任务直接写 LCD；Shell 里 `logo [left|right|both]` 可切换显示侧（默认 left=左侧），`lcdtest`
可做纯色/彩条/棋盘格/方向角标和 SPI 分频测试。屏幕方向测试已确认：白块出现在右下，
当前旋转方向正确。**右半屏有硬件拉扯：同一张图放右侧会拉伸变形，放左侧正常**，所以默认放左侧。

### SerialShell 串口终端（替代通用串口助手）

板子的 LetterShell 支持 Tab 补全、Delete、左右移动、上下历史；通用串口助手要按 Enter 才发送
整行，且会吞掉 Tab/Delete。新增 [Tools/SerialShell](Tools/SerialShell/README.md)：
Windows 下双击 `Tools/SerialShell/start_serial_shell.bat`，默认 **COM8 / 115200 / 8N1**，手动点
“连接”；**每按一个键立即发送**、不做本地行缓冲/回显，Tab 不跳焦点，Backspace/Delete/方向键/上下
历史按 LetterShell 真实字节发送，支持 ANSI 清屏/颜色、复制粘贴和日志。已用 Mock/回环跑过
**49 项测试**，并在真实 COM8 上验证了 Delete（`helpp` + ← + Delete → 执行 `help`）和 Tab
（`im` + Tab → `imu`）；详见 [Tools/SerialShell/README.md](Tools/SerialShell/README.md) 与
[TEST_REPORT.md](Tools/SerialShell/TEST_REPORT.md)。Python 3 + Tkinter + 随附 pyserial，无需安装。

### FatFs 日志（`Board_Log`）

面向后续传感器记录和手动日志：32 KB SRAM 环形缓冲 + 低优先级 `log` 任务，4 KB 批量写入
`0:/LOGxxxx.BIN`（每 4 MB 自动分段，新开机接着已有最大编号新建）。每条记录 12 字节头
（magic/type/timestamp/length/flags）+ payload；`Board_Log_WriteSensor()` 供传感器任务写二进制，
`Board_Log_WriteText()` / `log write` 写人工文本。`log dump` 可从 SD 回读解析；`Board_Log_ReadFile()`
提供 FatFs 读回接口。详见 [Docs/Logging.md](Docs/Logging.md)。

> 当前 SD 传输是 4-bit 24 MHz **纯 DMA**（PFCTRL + 4-beat 突发）；日志的 32 KB 环形缓冲 +
> 4 KB 批量写由 `Board_Log` 负责，DMA 由 `Board_Sd` 负责。

**CPU 占用实测**（DWT run-time stats，`cpu`/`lograte` 命令）：空载 0.1%；**100 Hz 传感器日志
（64 B/条，5 秒）总 CPU busy 0.5%**（log 任务 0.2%、shell 生产者 0.1%）；500 Hz 为 2.0%。
同速率串口 115200 发 64 B/条约占 56% 带宽、每帧阻塞 5.6 ms，无法承载全量数据；DMA 日志
不占串口、不阻塞。100 Hz LQR/EKF 周期 10 ms，日志任务优先级 1，不会成为瓶颈（详见
[Docs/Logging.md](Docs/Logging.md) 6.1）。

### CubeMX 重新生成

打开 `Mangguo.ioc` 生成代码后，务必按
[BSP/README.md 的检查清单](BSP/README.md) 恢复几处手工修改（FreeRTOS 中断向量、
TIM6 时基、SDIO 非致命返回、链接脚本命令段、`Makefile.extra` 等）。

## Shell 调试

USART1 115200 8N1 接串口终端，回车即可。常用命令：

| 命令 | 作用 |
| --- | --- |
| `help` | 列出所有命令 |
| `sdinfo` / `sdmount` / `sdtest` / `ls` / `cd` | SD 卡与 FatFs |
| `heap` | FreeRTOS 剩余 heap |
| `motor init <id>` / `motor status <id>` / `motor query <id>` | Emm42 注册、状态、读取 |
| `motor enable/speed/pos/stop/home/...` | 电机动作测试 |
| `can` | CAN1 状态与 TEC/REC/LEC/BOFF |
| `imu test` / `imu decode <22 hex>` | HWT101 解析器离线自测（22 个连续十六进制字符） |
| `imu status` / `imu live [ms]` / `imu init` | HWT101 实时快照、按帧打印、重新初始化 USART2 |
| `bench sensors [ms]` | 同时采样 LC307 + HWT101，打印帧率/PASS/FAIL（默认 2 s） |
| `bench motor <id> [rpm] [ms]` | 自动测试一台 Emm42：enable → speed → query → stop/disable（默认 60 rpm / 1 s） |
| `bench move <fwd\|back\|left\|right> [rpm] [ms]` | 四轮 `sync=1` 预置 + `FF 66` 同步触发；四轮 ACK 齐才触发，默认 80 rpm / 1.2 s |
| `motor speed <id> <rpm> [acc] [sync]` / `bench trigger [id]` | 单电机同步测试：预置 `sync=1` 速度后广播（0）或指定地址（1..255）`FF 66` 触发 |
| `ekf status` | EKF/纯里程计/陀螺仪/四轮速度、电流、位置与更新计数 |
| `ekf reset` / `ekf start` / `ekf stop` | 对齐 yaw/清位置；暂停/恢复 EKF 的 CAN 查询（台架电机测试前先 stop） |
| `control status` | 控制器、目标、位姿、误差、速度指令与终止原因 |
| `control trace` | 停车后读取最近 40 次定位检查，区分起步、预检和运行中止。详见 [定位文档第 4 节](Docs/Localization.md) |
| `control test [loops] [dist_mm] [leg_ms]` / `control test status` / `control test stop` | 自动方波精度测试：前/左/后/右各 D，循环 N 次（默认 5×1000mm）；status 看每段/每圈/最终漂移 |
| `control shape rect [w_mm] [h_mm] [leg_ms]` / `control shape star [diam_mm] [leg_ms]` / `control shape heart [width_mm] [leg_ms]` | 自动跑矩形/五角星/心形；起点=当前位姿与 yaw，路径闭合回起点；段间 20mm 内连续换下一段（不逐点停车/重新预检），最后一段正常停车；默认 rect 1000×600、star/heart 800、leg 30000ms |
| `control shape heart_vel [width_mm 300..1600] [speed_mm_s 50..900]` | 心形速度曲线：按当前实际位置找心形最近点/线段，心形方程给参考点/斜率，速度幅值固定为设定值，位置误差只修正方向；默认宽 800、速度 300mm/s；最后一段走到 90% 或回到心尖 5mm 内即停，不在尖点来回追 |
| `control shape status` / `control shape stop` | 形状测试进度/结果（同 `control test status`）/ 中止（多段时下一段不会自动启动） |
| `control move <dx_mm> <dy_mm> [ms]` | 相对当前车体直行/横行（dx 前、dy 左），到位自动停；默认 10000 ms |
| `control vel <vx_mm_s> <vy_mm_s> [ms]` | 车体系速度模式（yaw 保持），超时停；默认 3000 ms |
| `control hold [ms]` / `control stop` | 当前位姿保持（0=一直保持）/ 立即停四轮并 disable |
| `flow status` / `flow test [ms]` / `flow init` | LC307 快照（含 raw 累计统计）、实时帧、后台重新初始化 |
| `flow reset` | 清零 `flow status` 的 raw 累计/最大幅值统计（不影响 EKF 帧计数） |
| `flow decode <28 hex>` | 不接模块时离线解析一帧 LC307 |
| `logo [left\|right\|both]` | 重画大肥鱼 logo，可指定左侧/右侧/两侧 |
| `lcdtest fill <color>` / `bars` / `checker` / `orient` / `init` / `speed <div>` | 屏幕诊断：纯色、彩条、棋盘格、方向角标、面板重初始化、SPI 分频 |
| `log` / `log info` / `log write <text>` / `log flush` / `log ls` / `log dump [file] [max]` | FatFs 日志：状态、手动写日志、强制落盘、列文件、回读解析 |
| `log bench [count]` | 批量写传感器记录（每条约 64 B），验证吞吐/丢包 |
| `lograte [hz] [seconds]` | 按指定频率持续写 64 B 传感器记录并打印各任务 CPU% |
| `cpu [ms]` | 采样窗口内各任务 CPU 占用与总 CPU busy%（DWT 运行统计） |

完整命令表见 [BSP/README.md](BSP/README.md#shell-测试指令board_shelltestc)；电机/传感器上板测试步骤与
预期输出见 [Docs/BenchTest.md](Docs/BenchTest.md)。

> 注意：`motor` 命令只用于台架调试，正式控制逻辑应直接调用
> [Drivers/Emm42](Drivers/Emm42/README.md) 的 API。

## 当前状态

- [x] FreeRTOS + SDIO/FatFs + LetterShell 集成；LVGL 已停用（屏幕半坏，临时显示大肥鱼 logo）
- [x] Emm42 CAN 驱动库（1 Mbps，多包拆包、异步状态、ISR 队列）
- [x] HWT101 解析库（yaw / 角速度、校验、帧计数）+ `Board_Imu` USART2 实时接入（`imu status/live`）；实机待接线验证
- [x] LC307 光流解析/配置库 + `Board_Flow`：离线帧解析/错误帧拒绝/`flow` 命令/构建通过；实机待接线验证
- [x] 自动台架测试命令：`bench sensors [ms]`、`bench motor <id> [rpm] [ms]`（已编译，待上板执行）
- [x] **100 Hz 定位 EKF**（2026-12-27）：`Model/KF` 6 状态 EKF + X 型麦轮里程计；`Board_Motor`、`Board_Localization`、`ekf` 命令；主机 35 s 仿真通过（纯里程计 pos RMS 0.354 m → EKF 0.011 m，yaw 11.8° → 0.14°）；实车短距离四向已跑通，长距离/原地转/地毯待测
- [x] **直行/横行 LQR**（2026-12-27）：`Model/Lqr` 内环 LQR `[vx,vy,yaw,omega]` + 外环位置 P；9 场景 × 5 种子主机仿真通过；`Board_Control` 控制任务 + `control` 命令；**实车 50Hz 闭环通过**：直行/横移 0.1m 与 0.3m 全部 TARGET，位置误差 3~5mm、yaw 保持 ±1°、TEC 0~25；关键修正 `BOARD_IMU_YAW_SIGN/OMEGA_SIGN=-1`；见 [Docs/Lqr.md](Docs/Lqr.md)
- [x] Shell 测试命令（`motor` / `can` / `imu` / `flow` / `logo` / `lcdtest` / `log`）
- [x] **SD 卡 + FatFs 日志**（2026-12-25，1 GB 卡）：`sdmount`/`sdtest` 通过；`Board_Log` 环形缓冲 + 批量写 + 手动 `log write`/`log dump` 上板验证；**4-bit/24MHz 纯 DMA（PFCTRL + 4-beat）**；详见 [Docs/Logging.md](Docs/Logging.md)
- [x] **日志 CPU 占用实测**（2026-12-26）：100 Hz 64 B/条总 CPU busy **0.5%**（log 0.2%），500 Hz **2.0%**；空载 0.1%；`cpu`/`lograte` 可复测
- [x] 按新核心板/底板网表同步 CubeMX、LCD 与 CAN 引脚（2026-12-21）
- [x] 干净构建，无 warning
- [~] LCD 实机：屏幕一半损坏（右半屏硬件拉扯、左半屏正常）；已停用 LVGL，`肥鱼图2.png` 映射到左侧 80×80，其余黑；Y 偏移 23
- [~] SD 插拔/热挂载与长时间读写：1 GB 卡挂载、DMA 读写、日志已验证；热插拔/长时间老化待做
- [x] CAN 电机实机联调（2026-12-27）：终端等效 60Ω 后四轮同步 `bench move fwd 60 800` PASS；ID2 action ACK 缺失但执行；广播+ID1 触发降低 TEC；控制中 TEC 53~89、EKF 偶发漏拍，闭环待调
- [ ] HWT101 实机验证（USART2/U14，115200）；`imu status/live` 的 yaw/omega 与帧率
- [ ] LC307 实机接线验证（CN10/USART3，19200）；`flow status` 的 ready/帧率/quality 与 X/Y 标定
- [ ] 电机实机 `bench motor`（CAN1/Emm42，确认 ID/终端电阻/供电）；`bench sensors` 同时验证两个传感器
- [ ] 定位实车标定：单轮方向、X/O 手性、HWT101 yaw 方向、轮径/轮心距、`ekf status`；光流后续接入
- [ ] 比赛场景动作编排与整机联调

已知限制：

- Emm42 库默认校验字节 `0x6B`，暂不支持 XOR / CRC-8。
- Emm42 长响应（PID、驱动配置、系统状态）暂不做多帧重组。
- HWT101 已接入 USART2/U14；实机数据待接线验证（U14-8 VCC 网表未连，需确认供电/共地）。
- LC307 已绑定 USART3/CN10 并自动配置；实机数据待接线验证；模块不测高度，`ground_distance` 为预留字段（999），需外部高度源；X/Y 符号/轴向装车后标定。
- `bench motor` 会让电机短时转动（默认 60 rpm 1 s），执行前确认机构周围安全；`bench sensors` 在无模块时会等待最多 6 s 再采样并显示 FAIL。
- 定位参数：车宽 20.912 cm / 车长 12.14 cm 暂按**轮心距**使用，轮径 7.7 cm、减速比 5.18:1；若量的是外廓或有效滚动半径不同，需要改 `Board_Config.h` 并标定。当前 EKF 只用轮速 + 陀螺仪，光流未接入；轮向/陀螺仪方向默认 +1，实车按 `Docs/Localization.md` 标定。
- CAN2 未启动。
- 日志时间戳为上电毫秒（无 RTC）；每 16 KB/flush 才 `f_sync`；1 GB 卡写满后需手动清理旧 `LOG*.BIN`。
- SDIO DMA 依赖 `PFCTRL=1` + 4-beat 突发（见 `Core/Src/sdio.c`）；改回 DMA 流控会重现收尾 4 word 缺失。多块 DMA 未启用。
- USART1 RX 逐字节中断 + 256 B StreamBuffer，快速粘贴长命令可能丢字符。

## 第三方组件

| 组件 | 版本 | 许可证 |
| --- | --- | --- |
| [FreeRTOS Kernel](https://github.com/FreeRTOS/FreeRTOS-Kernel) | V11.1.0 | MIT |
| [LVGL](https://github.com/lvgl/lvgl) | 8.3.11 | MIT |
| [FatFs](http://elm-chan.org/fsw/ff/) | R0.16 | FatFs License |
| [LetterShell](https://github.com/NevermindZZT/letter-shell) | 3.x | MIT |
| [STM32F4xx HAL](https://github.com/STMicroelectronics/stm32f4xx-hal-driver) | FW_F4 V1.27.1 | BSD-3-Clause |
| [ARM CMSIS](https://github.com/ARM-software/CMSIS_5) | 5.x | Apache-2.0 |

各库的完整许可证文件保留在对应目录下。Emm42 厂家手册版权归厂家所有，
不随本仓库分发，详见 [Drivers/Emm42/docs/README.md](Drivers/Emm42/docs/README.md)。

## 关于比赛

本项目用于「奥凯杯」智慧农装大赛 **B 类**。仓库用于版本管理、技术存档与交流，
不代表赛事官方；比赛相关数据与场地信息以组委会发布为准。

## 许可与联系

本项目为参赛项目公开存档。除第三方组件遵循各自许可证外，项目自身代码版权归作者
所有；未经许可请勿直接用于商业产品。如需复用或合作，欢迎通过 GitHub Issue 联系。

作者：Cos37（[@cos37](https://github.com/cos37)）
