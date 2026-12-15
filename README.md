# 芒果农芯 · Mangguo AgriCore

**面向「奥凯杯」智慧农装大赛 B 类的 STM32F407 智慧农装控制主板固件。**

Mangguo AgriCore 是一块自研控制主板的完整固件工程：以 STM32F407VET6 为核心，
FreeRTOS 调度，集成 0.96" ST7735S 彩屏与 LVGL、SDIO/FatFs 存储、LetterShell
调试终端，以及 Emm42 闭环步进电机 CAN 总线和 HWT101 单轴陀螺仪驱动库。

> 当前版本：`v0.1.0`（第一版，bring-up 阶段）。
> 编译与主机侧协议自测已通过；实机 LCD / SD / CAN / IMU 联调仍在进行，
> 引脚和接口可能随硬件改版调整。

## 功能概览

| 模块 | 实现 |
| --- | --- |
| 主控 | STM32F407VET6，168 MHz，512 KB Flash，192 KB RAM（128 KB SRAM + 64 KB CCM） |
| RTOS | FreeRTOS V11.1.0，heap_4，40 KB heap 放在 CCMRAM |
| 显示 | HS096T01H13 0.96" 80×160 ST7735S，SPI1 半双工 + DMA2 Stream5，LVGL 8.3.11 |
| 存储 | SDIO 4-bit，DMA2 Stream3/6，512 B 乒乓缓冲，FatFs R0.16，PA15 卡检测 |
| 调试终端 | LetterShell，USART1 115200 8N1，RX 中断 + StreamBuffer，TX DMA |
| 电机 | CAN1 1 Mbps，张大头 Emm42 V5.0 闭环步进，支持多机同步 / 回零 / 状态读取 |
| 姿态 | HWT101 单轴陀螺仪字节流解析库（UART 尚未绑定） |
| 工程 | STM32CubeMX 6.5.0 + FW_F4 V1.27.1，GCC Makefile |

## 硬件连接

| 功能 | 引脚 | 说明 |
| --- | --- | --- |
| LCD CS | PA4 | 低有效 |
| LCD DC / 背光 | PD3 | DC 与 LEDA 的 N-MOS 栅极共用；低 = 命令/背光关 |
| LCD RST | PD4 | 低有效 |
| LCD SCK / MOSI | PA5 / PA7 | SPI1 1-line，42 MHz |
| SDIO | PC8–PC12、PD2 | D0–D3、CK、CMD |
| SD 卡检测 | PA15 | 上拉输入，插入为低 |
| 调试串口 | PA9 / PA10 | USART1，115200 8N1 |
| CAN1 | PA12 / PD0 | 1 Mbps，接 Emm42 驱动板 |
| SWD | PA13 / PA14 | 下载与调试 |

> PA6 不再作为 SPI1 MISO，配置为普通输入。1-line 模式是为了避免 MISO 悬空
> 导致 SPI 接收溢出（OVR）高频中断。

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
│  └─ HWT101/             # HWT101 字节流解析库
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
| `lvgl` | 2 | 3072 | LVGL 刷新与 UI |
| `canrx` | 2 | 512 | 解析 Emm42 CAN 回传 |
| `shell` | 3 | 2048 | LetterShell 与 SD 挂载 |

### 几个设计取舍

- **SPI1 用 1-line**：面板只写不读，MISO 悬空会在 2-line 模式下产生 OVR 中断风暴。
- **PD3 复用**：DC 与背光 MOS 共用是硬件连接决定的；发送命令字节时背光会有极短
  断点。如果实机可见闪烁，需要改板把背光独立出来。
- **内存分区**：FreeRTOS heap 放 CCMRAM；LVGL draw buffer、SD 乒乓缓冲、
  Console DMA 缓冲放主 SRAM，因为 DMA 不能访问 CCM。
- **SD 乒乓是块级重叠**：STM32F4 的 SDIO HAL 单 DMA 流不支持硬件双缓冲，
  这里用两块 512 B 缓冲做「DMA 传输 + CPU 拷贝」重叠，不冒充硬件 DBM。
- **ISR 只搬运**：CAN 中断只把原始帧放进固定容量队列，协议解析在任务里做；
  电机状态通过快照读取，避免跨任务读到半更新数据。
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

也可以直接使用 STM32CubeProgrammer：

```sh
STM32_Programmer_CLI -c port=SWD -w build/Mangguo.hex -v -rst
```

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
| `imu test` / `imu decode <11 hex>` | HWT101 解析器自测 |

完整命令表见 [BSP/README.md](BSP/README.md#shell-测试指令board_shelltestc)。

> 注意：`motor` 命令只用于台架调试，正式控制逻辑应直接调用
> [Drivers/Emm42](Drivers/Emm42/README.md) 的 API。

## 当前状态

- [x] FreeRTOS + LVGL + SDIO/FatFs + LetterShell 集成
- [x] Emm42 CAN 驱动库（1 Mbps，多包拆包、异步状态、ISR 队列）
- [x] HWT101 解析库（yaw / 角速度、校验、帧计数）
- [x] Shell 测试命令（`motor` / `can` / `imu`）
- [x] 干净构建，无 warning
- [ ] LCD 实机显示与色彩/方向确认
- [ ] SD 插拔、热挂载与长时间读写
- [ ] CAN 电机实机联调（地址、终端电阻、1 Mbps 波形）
- [ ] HWT101 串口绑定（USART2/USART3 待定）
- [ ] 比赛场景动作编排与整机联调

已知限制：

- Emm42 库默认校验字节 `0x6B`，暂不支持 XOR / CRC-8。
- Emm42 长响应（PID、驱动配置、系统状态）暂不做多帧重组。
- HWT101 目前只入库并参与编译，尚未绑定具体串口。
- CAN2 未启动。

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
