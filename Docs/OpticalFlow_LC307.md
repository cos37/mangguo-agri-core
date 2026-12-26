# 阶段 2 光流计：优象 / WHEELTEC LC307（UART）接入

> 2026-12-26 按用户提供的
> `资料/光流计/WHEELTEC LC307光流模块附送资料` 核对并落地。
> 资料内含：使用手册（UP-FLOW-LC-307 V1.1）、上位机、调试技巧、驱动配置表
> （`U30_Flow_sensor_cfg-60hz.c`）和 STM32F4 例程（`STM32F4_LC307_Demo.zip`，含
> `LC307/lc307.c`、`LC307/demo.c`）。**本文件的协议以该资料为准**；2026-12-21 从轮趣
> F570 开源代码整理的旧版本（`bufcount`、`0xAA` 帧尾等）已被下面的实料结论替代。

## 1. 结论

- LC307 是自带 MCU 的光流模块，UART **19200 8N1**、配置完成后约 **50 Hz** 输出 14 字节定长帧；
  模块上电后**必须由主控配置一次**（约 162 个寄存器）才输出数据。
- 驱动放在 [Drivers/LC307](../Drivers/LC307/README.md)：纯 C 解析器 + 配置命令表，不依赖
  HAL/FreeRTOS/动态内存；UART 绑定和后台任务放在 `BSP/Src/Board_Flow.c`，与
  Emm42/HWT101 的“库 + Board 适配 + Shell 台架命令”分层一致。
- 本工程默认把模块接在 **USART3 / 底板 CN10**（PD8=TX3、PD9=RX3），与官方 F4 例程使用的
  USART3 一致；USART2 留给 HWT101，USART1 是 LetterShell，UART4/USART6 留给后续
  K230/其他传感器。
- 已验证：离线帧解析、错误帧拒绝、`flow` 命令、构建、任务启动/重试；**实机光流数据待接上
  CN10 后验证**（当前 `flow status` 显示 `ready=0`、`config_try` 递增，说明驱动在轮询但
  没收到模块应答）。

## 2. 数据帧（14 字节，小端）

| 偏移 | 字段 | 类型 | 说明 |
| ---: | --- | --- | --- |
| 0 | 帧头 | uint8 | 固定 `0xFE` |
| 1 | 长度 | uint8 | 固定 `0x0A` |
| 2..3 | `flow_x_integral` | int16 | X 方向光流原始值 |
| 4..5 | `flow_y_integral` | int16 | Y 方向光流原始值 |
| 6..7 | `integration_timespan` | uint16 | 积分时间，us（实测约 20000） |
| 8..9 | `ground_distance` | uint16 | 预留；实测固定 999，**不是离地高度** |
| 10 | `valid` / quality | uint8 | 0 表示本帧无效，有效值实测 `0xF5`(245) |
| 11 | `version` | uint8 | 版本 |
| 12 | XOR | uint8 | 字节 `[2..11]` 共 10 字节异或 |
| 13 | 帧尾 | uint8 | 固定 `0x55` |

- 原始值换算：`角速度(rad/s) = flow_x / 200`、`flow_y / 200`；水平速度
  `v(m/s) = 角速度 × 离地高度(m)`。模块本身不测高度，`ground_distance` 只是预留。
- X/Y 正负和轴交换与安装方向有关；官方例程不取反，需装车后标定。
- 模块配置完成后要先输出约 **128 帧图像（约 2.6 s）** 才开始给有效光流；之前可能 quality=0。
- 与 F570 旧记的差异：本资料中 `[1]=0x0A`、`[10]` 是 valid/quality、`[13]=0x55`；F570 代码
  里的 `bufcount`/`0xAA` 帧尾可能是另一批固件。当前驱动按本资料严格校验，若拿到别的批次
  应先用 `flow decode` 验证帧头/帧尾再改常量。

## 3. 上电配置

顺序固定，配置期间不要做其他串口操作：

1. `0xAA`：进入配置，无应答；
2. `0xAB 0x96 0x26 0xBC 0x50 0x5C`：内部参数，应答 `0xAB 0x00 0xAB`；
3. `0xBB 0xDC addr data xor`：写一个传感器寄存器，`xor = 0xDC ^ addr ^ data`，应答
   `0xBB 0x00 0xBB`；按 `U30_Flow_sensor_cfg-60hz.c` 的表写 **162** 个寄存器；
4. `0xDD`：结束配置，无应答；模块开始输出帧。

官方例程策略：先监听 1.5 s，若已经有合法帧（只复位了 MCU、模块没断电）则跳过配置；
否则发配置，配置后等约 3 s 收第一帧。本工程 `Board_Flow` 采用同样策略，失败每 1 s 重试；
`flow init` 可手动触发重新监听/配置。

## 4. 工程集成

- 驱动库：[Drivers/LC307](../Drivers/LC307/README.md)
  - `lc307_t`：解析状态、最新帧、帧数/校验错/格式错/无效帧计数；
  - `lc307_parse_byte/bytes`、`lc307_get_data`、`lc307_data_to_velocity`；
  - `lc307_get_config_table`、`lc307_build_start_command`、`lc307_build_register_command`。
- 应用适配：`BSP/Src/Board_Flow.c`
  - USART3 切到 19200；RX 中断只把字节送 StreamBuffer（256 B），解析在 `flow` 任务（prio 2，
    栈 1024 字）；
  - `USART3_IRQHandler` 定义在 `Board_Flow.c`（不要在 CubeMX 再生成同名中断）；
  - 任务自动监听/配置/重试，更新快照；快照读用互斥量整块拷贝；
  - 无数据 2 s 自动重新初始化；`Board_Flow_RequestInit()` 供 Shell/上层手动触发。
- 接线（CN10 4P）：

  | CN10 | 核心板/底板 | LC307 |
  | ---: | --- | --- |
  | 1 | +5V | VCC（模块 3.0–5.0 V） |
  | 2 | GND | GND |
  | 3 | RX3 / PD9 | 模块 TX |
  | 4 | TX3 / PD8 | 模块 RX |

  **TX/RX 交叉**；模块与板子必须共地。接线前断电。

## 5. Shell 验证

| 命令 | 作用 |
| --- | --- |
| `flow status` | 快照：ready/valid、帧数、校验/格式/无效帧、配置尝试次数、数据年龄、最新帧 |
| `flow test [ms]` | 在时间窗内每来一帧打印一次（默认 1000 ms，最大 10000 ms），结束时打印状态 |
| `flow init` | 请求后台重新监听/配置模块 |
| `flow decode <28 hex chars>` | 不接模块也能测解析器；28 个十六进制字符（无空格） |

离线样例（合法帧）：

```text
flow decode FE0A0100FEFF204EE703F5017E55
flow decode: frames=1 csum_err=0 fmt_err=0
x=1 y=-2 wx=0.005 wy=-0.010 rad/s q=245 valid=1 t=20000us dist=999 ver=1
```

改错帧尾/校验会返回 `frames=0` 和 `fmt_err`/`csum_err` 增加。实机验证步骤：
断电接 CN10 → 上电 → `flow status`（等 2–3 s）→ `flow test 1000`；移动模块观察 x/y/q。
若一直 `config_try` 增加、无帧，先查供电/共地/TX-RX 交叉和是否接在 CN10。

## 6. 待标定/待确认

1. 实机 `flow.status` 是否 ready；若模块实际接在 CN2(UART4) 或 CN9(USART6)，需要改
   `Board_Flow` 的 UART/引脚绑定（当前按官方例程用 USART3）。
2. X/Y 符号、轴交换与安装方向；`flow/200 × height` 的实车比例（电机/轮径/离地高度）需标定。
3. 实车高度来源：当前用板载 TOF050C 或以后高度传感器；`ground_distance` 是否可作为辅助/
   交叉校验需实测（当前资料标为预留 999）。
4. quality 门控阈值、地毯/弱纹理环境下的丢帧率；EKF 里按 quality 和新息门控。
5. K230 与光流串口分配：LC307 占 USART3，K230 用 UART4/USART6 中的一路（待 K230 方案定）。

## 7. 早期选型记录（2026-12-21）

当时对比 PMW3901(SPI) 与轮趣 LC307(UART)，建议优先 LC307：模块自带 MCU、UART 帧解析简单，
PMW3901 需自写 SPI/光路/补光/高度且调试周期长。该结论现已由实际 WHEELTEC LC307 资料和
`Drivers/LC307` 落地；上述第 2 节的帧格式以本次实料为准。
