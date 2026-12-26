# 电机 / 传感器台架测试（HWT101、LC307、Emm42）

> 2026-12-26 编写并编译通过；当前板子未连接（COM18 / ST-Link 未枚举），实机结果待上板后补测。
> 测试代码入口：`bench`（`BSP/Src/Board_ShellTest.c`）、`imu`（同文件）、`flow`（`Board_ShellFlow.c`）。

## 1. 范围与接线

| 对象 | 接口 | 备注 |
| --- | --- | --- |
| Emm42 电机 | CAN1（PD0 RX / PD1 TX，CN3） | 1 Mbps；需终端电阻和电机供电；ID 未知时先试 1 |
| HWT101 陀螺仪 | USART2（PA2/PA3，核心板 U14） | 115200 8N1；注意 U14-8 VCC 网表未连，确认供电/共地 |
| LC307 光流 | USART3（PD8/PD9，底板 CN10） | 19200 8N1；模块 TX→CN10-3(RX3)、RX→CN10-4(TX3)、5V/GND、共地 |

上电顺序：先确认接线/共地/电机周围安全 → 上电 → 等约 5 s（LC307 自动监听/配置）→ 串口
（USART1 115200）执行下面命令。

## 2. 离线自测（不接模块）

```text
imu test
imu decode 55530000000000400000E8
imu decode 55520000000000400000E7
flow decode FE0A0100FEFF204EE703F5017E55
```

预期：

- `imu test`：`yaw=90.000`、`omega=1000.000`，`frames=2 yaw=1 omega=1`；
- `imu decode`：第一条 `yaw=90.000`，第二条 `omega=1000.000`；
- `flow decode`：`frames=1`，`x=1 y=-2 wx=0.005 wy=-0.010 rad/s q=245 valid=1 t=20000us dist=999 ver=1`。

> LetterShell 单条命令最多 8 个参数，所以 `imu decode` 用 22 个连续十六进制字符（不能按空格
> 拆 11 个字节）；`flow decode` 用 28 个连续字符。

## 3. 传感器测试

### 3.1 HWT101（`imu`）

```text
imu status
imu live 1000
```

预期 `imu status` 类似：

```text
imu: ready=1 frames=... yaw=... omega=... csum_err=0 age=...ms
yaw(deg)=...
omega(dps)=...
omega(rad/s)=...
```

- `ready=0`/`frames` 不增：查 U14 供电/共地、USART2 的 PA2/PA3、模块 TX/RX 交叉、115200 波特率；
- 需要重新打开 USART2 时：`imu init`；
- `csum_err` 持续增加：检查接线/波特率/干扰。

### 3.2 LC307（`flow`）

```text
flow status
flow test 1000
```

预期 `ready=1`、`valid=1`、`frames` 约 50 Hz 增加、`q≈245`、`csum_err=0`；`flow test 1000`
每条新帧打印一行。`config_try` 在未接模块时递增属正常重试；接上后应停在 0/1 且 ready=1。
若一直 `config_try` 增加：查 CN10 供电/共地/TX-RX 交叉、模块是否上电；需要重试时 `flow init`。

### 3.3 一键同时测两个传感器

```text
bench sensors 2000
```

预期末尾有：

```text
LC307: PASS ready=1 valid=1 frames=... (+..., 50Hz) ...
HWT101: PASS ready=1 frames=... (+..., ...Hz) ...
```

- 未 ready 时命令最多等 6 s 再采样；无模块会显示 `FAIL`；
- `flow: x/y/wx/wy/q/...` 与 `imu yaw/omega` 会一并打印，可用于检查方向、零漂和帧率。

## 4. 电机测试（Emm42）

> `bench motor` 会让电机短时转动（默认 60 rpm、1 s、acc=10）。**执行前确认机构周围无人/无障碍、
> 电机已固定、供电和 CAN 终端正常。** 若不知道 ID，先试 1，再依次试 2/3/4。

```text
can
bench motor 1 60 1000
```

执行流程：注册（若未注册）→ enable → speed → 等待 → 查询位置/速度/状态/电压/电流/编码器/
版本 → stop → disable → 再查询。输出包含：

```text
bench motor: id=1 rpm=60 ms=1000; enable -> speed -> query -> stop/disable
id=1 en=1 pos=... speed=...
status=... homing=... err=...
volt=...mV curr=...mA enc=... ver=...
txerr=... rxerr=... drop=... ack=.../...
bench motor: stop/disable sent; final snapshot:
...
bench motor: PASS (reply=1/1)
```

判定：`PASS (reply=...)` 表示查询收到了至少一次电机应答（`ack_fresh`）；`FAIL` 时检查：
ID 是否匹配、CAN1 终端电阻/接线、电机供电、`can` 的 TEC/REC/BOFF/ESR、`motor query <id>`。
电机只应低速点动；确认方向/位置后再做更高转速或位置模式测试。

## 5. 结果记录

| 日期 | 板子 | 电机 | HWT101 | LC307 | 备注 |
| --- | --- | --- | --- | --- | --- |
| 2026-12-26 | 未连接 | 待测 | 待测 | 待测 | 代码/构建通过；离线解析已验证 |

上板后把 `imu status`、`flow status`、`bench sensors 2000`、`bench motor 1 60 1000` 的输出
补充到本表，并更新 [AGENTS.md](../AGENTS.md)。
