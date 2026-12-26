# LC307 光流模块解析/配置库

优象（WHEELTEC）LC307 光流模块的 UART 协议解析与上电配置命令库。

```text
LC307/
├─ inc/lc307.h
├─ src/lc307.c
└─ README.md
```

本工程副本与共享库 `D:\micor_process_prj\OpenLib\驱动\LC307` 保持同步；修改时两处一起改。

资料来自 `资料/光流计/WHEELTEC LC307光流模块附送资料`：

- `1.使用手册/1.光流模块使用手册(LC-307).pdf`（UP-FLOW-LC-307 V1.1）
- `4.驱动配置代码/U30_Flow_sensor_cfg-60hz.c`（162 组寄存器配置表）
- `5.STM32例程/STM32F4_LC307_Demo.zip`（`LC307/lc307.c`、`demo.c`，USART3 19200）

## 协议

模块 UART **19200 8N1**，配置完成后约 **50 Hz** 输出 14 字节帧：

```text
[0]      0xFE 帧头
[1]      0x0A 长度
[2..3]   flow_x_integral  int16 小端
[4..5]   flow_y_integral  int16 小端
[6..7]   integration_timespan uint16 小端（us，实测约 20000）
[8..9]   ground_distance uint16 小端（预留，实测 999；不是高度）
[10]     valid/quality：0 无效，有效约 0xF5(245)
[11]     version
[12]     XOR：字节 [2..11] 异或
[13]     0x55 帧尾
```

- 解算：`rad/s = raw / 200`；`m/s = rad/s × 离地高度(m)`；高度由外部提供。
- X/Y 正负、轴交换取决于安装方向，库不擅自取反。
- 官方例程中 `[10]` 也被称为 quality；本库同时给出 `quality` 和 `valid=quality!=0`。
- 注意：轮趣 F570 旧记的 `bufcount` / `0xAA` 帧尾与本资料不同；当前按本资料校验
  （`[1]=0x0A`、`[13]=0x55`）。若换批次，先用 `flow decode` 验证。

## 用法

库不做 HAL/FreeRTOS 调用、不分配内存、不打印；应用绑定串口并在任务里解析。
本工程的实际绑定见 [BSP/Src/Board_Flow.c](../../BSP/Src/Board_Flow.c) 与
[Docs/OpticalFlow_LC307.md](../../Docs/OpticalFlow_LC307.md)。

```c
lc307_t flow;
lc307_init(&flow);

/* 任务里：把 UART 字节喂给解析器（或一次喂一块数据） */
lc307_parse_byte(&flow, byte);
// lc307_parse_bytes(&flow, buf, len);

lc307_data_t data;
if (lc307_get_data(&flow, &data) && data.valid)
{
    float vx, vy;
    lc307_data_to_velocity(&data, height_m, &vx, &vy);
}
```

上电配置由应用层发送；库只提供命令/配置表：

```c
uint8_t start[LC307_START_CMD_LEN];
lc307_build_start_command(start);          /* 0xAA + 0xAB ... 0x5C */
size_t pairs = 0;
const uint8_t *table = lc307_get_config_table(&pairs); /* 162 组 addr,data */
uint8_t reg[LC307_REG_CMD_LEN];
lc307_build_register_command(addr, value, reg);
/* 结束命令为 LC307_CMD_END (0xDD) */
```

配置顺序：`0xAA` → `0xAB` 开始命令 → `0xBB`×162 → `0xDD`；`0xAB`/`0xBB` 每条等 3 字节
应答，`0xAA`/`0xDD` 无应答。模块只复位 MCU 未断电时可能已经在发帧，应用可先监听再决定
是否配置；本工程默认监听 1.5 s，失败每 1 s 重试。

## 工程中的使用方式

- `Board_Flow_Init()`：创建 `flow` 任务（prio 2、1024 字栈）+ 256 B StreamBuffer + 快照互斥量；
- `USART3`：PD8=TX3、PD9=RX3，CN10；RX 中断只入 StreamBuffer，任务里解析；
- `Board_Flow_GetSnapshot()`：互斥量内整块拷贝 `Board_Flow_Snapshot_t`（含 data、计数、
  `last_frame_ms`、`ready`、`valid`、`config_attempts`）；
- `Board_Flow_RequestInit()`：请求后台重新监听/配置；
- Shell `flow status|test [ms]|init|decode <28 hex>` 用于台架验证。

当前 `flow status` 在未接模块时会显示 `ready=0`、`config_try` 递增，属正常重试；
接上 CN10（TX/RX 交叉、共地、5 V 供电）后应出现 50 Hz 帧。实机光流数据尚待接线验证。

## 资料与限制

- 模块上电后必须先配置；配置表为 60 Hz 版本（`U30_Flow_sensor_cfg-60hz.c`）。
- 模块本身不测高度；`ground_distance` 为预留字段（999），不能替代 TOF/高度源。
- 官方例程仅在 USART3 上验证；换串口需同步改 `Board_Flow.c` 的 UART 句柄/IRQ 和引脚。
- 本库不处理配置应答；应用层 `Board_Flow` 负责发送、等待应答、重试。
