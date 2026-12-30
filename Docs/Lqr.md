# 直行/横行 LQR 控制（`Model/Lqr` + `Board_Control`）

> 状态（2026-12-27 晚）：**主机仿真 `TEST PASS`；50Hz 实车闭环通过；100Hz 控制/LQR/EKF +
> 50Hz 同步执行器也已 TARGET**（直行/横移 0.1m/0.3m 位置 3~7mm、yaw ±1°）。
> **完整 100Hz 同步执行器尚未通过**：每拍 4 速度+2 触发+四轮应答+EKF 4 帧会让 EKF 位置
> 查询丢拍/control `reason=EKF`；当前保留 100Hz 控制/EKF、50Hz 同步执行器，下一步做异步
> EKF 查询或降低查询帧数。关键修正：**HWT101 确实装反**，`BOARD_IMU_YAW_SIGN/OMEGA_SIGN=-1`；
> 50Hz 用 dt=0.02 的 K、`kp=1.0`、限速 0.25m/s。
>
> 用户确认的比赛运动模式（2026-12-27）：场地内**基本没有拐弯**；跨垄用**横移**；
> 主要就是**直行或横行 + 保持 yaw**。因此不实现复杂曲线/原地转路径，保留转向能力但不作主场景。

## 1. 控制结构

```text
EKF 100Hz 位姿/速度 [x,y,yaw,vx,vy,omega]
        ↓
外环位置（直行/横行/停车保持）：目标 x_ref,y_ref；误差旋到车体系
        ↓ vx_ref, vy_ref
内环 4 状态 LQR：状态 [vx,vy,yaw,omega]，输入 [vx_cmd,vy_cmd,omega_cmd]
        ↓
X 型麦轮逆运动学（FL,FR,RL,RR）
        ↓
Board_Motor_SetWheelRpmSync：四轮 sync=1 预置 + FF 66 同步触发
```

- 控制任务 `ctrl` 优先级 **5**（高于 EKF 4 / Shell 3），栈 768 字；**当前实车周期 50Hz（20ms）**。
  100Hz 下每拍 6 帧（4 速度 + 2 触发）+ EKF 4 帧/10ms，CAN 负载高（TEC 89、EKF missed 201、
  0.1m 只走 44mm），因此 LQR 以 50Hz 验证通过；`Board_Control_Init` 使用按 `dt=0.02s` 重算的
  K（`K_v=2.4495`、`K_yaw=10.834`、`K_omega=1.9707`），外环 `kp=1.0`、限速 0.25m/s。
- 车体系：x 前、y 左、yaw 逆时针；与 `Model/KF` 一致。
- `yaw_ref` 在每条命令内保持**当前 yaw**；`omega_ref=0`，不主动转弯。
- **位置模式**：`control move <dx_mm> <dy_mm> [ms]` 相对当前车体移动（dx 前、dy 左），
  到达 8mm / 0.03m/s / yaw±2° 并稳定 300ms 后自动停车；
- **速度模式**：`control vel <vx_mm_s> <vy_mm_s> [ms]`，超时自动停车；用于长直行/长横移；
- **位置保持**：`control hold [ms]` 以当前位姿为目标保持，`ms=0` 表示直到 `control stop`；
- **停车**：`control stop` 立即停四轮并 disable。

## 2. 内环 LQR 模型

状态 `x = [vx, vy, yaw, omega]^T`，输入 `u = [vx_cmd, vy_cmd, omega_cmd]^T`：

```text
vx[k+1]    = a_v*vx[k]    + (1-a_v)*vx_cmd[k]      a_v = exp(-dt/tau_v)
vy[k+1]    = a_v*vy[k]    + (1-a_v)*vy_cmd[k]
yaw[k+1]   = yaw[k]       + dt*omega[k]
omega[k+1] = a_w*omega[k] + (1-a_w)*omega_cmd[k]   a_w = exp(-dt/tau_w)
```

- 直行/横行平衡点：`x_ref=[vx_ref,vy_ref,yaw_ref,0]`，`u_ref=[vx_ref,vy_ref,0]`；
- 控制律：`u = u_ref - K*(x - x_ref)`；yaw 误差 ±π 包裹；`u` 按 `max_vx/max_vy/max_omega` 限幅；
- `K` 由离散代数 Riccati 方程（DARE）求得，默认参数与 Q/R 见 `Model/Lqr/README.md`；
- 执行器一阶时间常数 `tau_v/tau_w` 是**待实车辨识**的量；仿真先用保守值，实车测阶跃后修正。

## 3. 外环位置

位置误差旋到当前车体系：

```text
e_b = R(-yaw) * (p_ref - p)
vx_ref = clamp(vx_ff + kp_x * e_b.x, ±max_vx)
vy_ref = clamp(vy_ff + kp_y * e_b.y, ±max_vy)
```

- `vx_ff/vy_ff` 为速度前馈；直行/横行/停车保持时通常为 0，位置模式由外环产生速度；
- 不直接对世界系 `x/y` 做高频 LQR；位置外环只做慢速修正，内环 LQR 负责速度/航向；
- 若地毯/打滑导致稳态误差，后续在 `Board_Control` 加小积分/抗饱和或在 EKF 做打滑门控。

## 4. 固件接口

- 模型：[Model/Lqr](../Model/Lqr/README.md)（纯 C99，无 HAL/RTOS）
- 控制任务：[BSP/Src/Board_Control.c](../BSP/Src/Board_Control.c)
- Shell：[BSP/Src/Board_ShellControl.c](../BSP/Src/Board_ShellControl.c)

```text
control status
control stop
control hold [ms]
control move <dx_mm> <dy_mm> [ms]
control vel <vx_mm_s> <vy_mm_s> [ms]
```

启动前需要：

```text
ekf start          # EKF 必须 enabled/valid/wheel_ok
control move 500 0 # 直行 0.5m；control move 0 300 为左移 0.3m
control status
control stop
```

### 4.1 启动预检（防部分轮驱动）

`Board_Control_Start*` 在真正启动前做一次：

1. 检查 EKF `enabled/valid/wheel_ok`；
2. `Board_Motor_EnableAll(1, 1)` 等四轮 enable ACK；
3. 用四轮零速 `sync=1` + `FF 66` 等四轮 `F6/02` ACK。

预检失败直接拒绝启动（不进入 100Hz 控制循环），避免 CAN 长帧丢包时只驱动部分轮。
启动后控制循环用 `wait_ack=0` 保持 100Hz；因此 **CAN 终端/线束必须先修好**，
否则预检会拦住，或运行中仍可能丢帧。

### 4.2 安全

- 命令范围：`dx/dy ±3m`、`vx/vy ±0.4m/s`、`omega` 由 LQR 限幅；`timeout` 100..120000ms；
- `control move` 到位/超时自动停；`control vel` 超时自动停；`control hold` 需手动 stop；
- EKF 丢失/无效、LQR 参数错误、CAN 发送失败 → 立即停四轮并 disable，记录原因；
- 启动预检与 `bench move` 共用“四轮 ACK 齐全才触发”的安全原则。实测 **ID2（FR）action ACK 恒为
  `00/00` 但命令会执行**，因此仅对 ID2 重发 3 次后放行；ID1/3/4 仍需 `02`。
  **用户已确认：为减少 CAN 占用，主动关闭了部分电机的“指令应答反馈”**；这是 Emm42 协议层
  应答（如 `F6 02`），不是 CAN 链路层 ACK（硬件自动，不能关）。若还有 ID1/3/4 中任一关闭，
  需把 `BOARD_MOTOR_ACK_OPTIONAL_ID` 扩展为掩码/列表，否则预检会拦。
- **Emm42 Response 菜单选项**（手册 Rev1.3 第 22 页）：`None / Receive / Reached / Both / Other`。
  本工程是**速度 + 同步触发**控制：推荐四轮全部 **`Receive`**（默认；控制动作回确认帧，
  如 `F6 02`）；若以后还要用位置模式并需要到位回报，用 **`Both`**。不要选 `None`（无反馈）
  或 `Reached`（速度命令不回确认，预检会拦）；`Other` 仅在位置模式只回到位、其它动作回确认。
  校验保持 `0x6B`、CAN 1Mbps、ID 1~4 不变。全开 `Receive` 在 100Hz 只多约 4 帧/10ms
  （约 1% 总线）；100Hz 当前瓶颈仍是控制/EKF 帧调度与 3 邮箱，不是这 4 个确认帧。
  改完先 `motor query 2` 确认 `ack=F6/02`，再跑 `bench move`、50Hz LQR，最后再试 100Hz。
- 触发：广播 `00 FF 66` **加单独 addressed ID1**（广播曾漏 ID1）；相比逐轮 4 帧触发，TEC 从
  113 降到 0~53。`bench move` 60rpm/800ms 四轮均转、位置变化约 27k counts、yaw 变化 0.38°。

## 5. 验证

### 5.1 主机仿真（`Model/Lqr`，2026-12-27 通过）

`Model/Lqr/test/test_mecanum_lqr.c`：100Hz 一阶执行器（tau=0.10s）+ 2 拍延迟 + 中点运动学、
位置 3mm / yaw 0.086° / 速度 10mm/s 高斯噪声；9 场景 × 5 种子取最坏值。
结果 **API 32/32、场景 9/9、速度模式 PASS、K=0 对比 PASS，`TEST PASS`**：

| 场景 | 最终位置误差 | 最终 yaw | 超调 | 跨轨峰值 | 稳定时间 |
| --- | --- | --- | --- | --- | --- |
| 直行 0.6m | 0.89 mm | 0.04° | 0.1% | 2.0 mm | 2.27 s |
| 直行 1.0m | 1.03 mm | 0.07° | 0.1% | 2.0 mm | 3.29 s |
| 左移 0.35m | 0.69 mm | 0.02° | 0.5% | 1.5 mm | 1.63 s |
| 右移 0.35m | 0.69 mm | 0.02° | 0.3% | 1.5 mm | 1.68 s |
| 初始 yaw 28.65° + 直行 0.6m | 1.41 mm | 0.03° | 0.2% | 49.1 mm | 2.22 s |
| 保持中 yaw 扰动 | 1.03 mm | 0.07° | 0.3% | 10.5 mm | 3.82 s（恢复 0.32 s） |

- 保持 2s 位置 RMS 约 0.8~1.0mm、峰值 <2.3mm；保持窗口饱和 0 拍；
- 速度模式 `(0.30,-0.15)m/s`：vx RMS 6.0mm/s、vy RMS 6.2mm/s；停止后速度 RMS 8.8mm/s；
- 无内环（K=0）时初始 yaw 28.65° / 扰动后 25.78° 收不回来，证明 LQR 内环对航向保持必要；
- 初始 yaw 误差大时直行会先偏一侧（跨轨峰值 49mm），窄通道可先把 yaw 收到 <2° 再平移。

默认参数：`dt=0.01s`、`tau_v=tau_w=0.10s`、`kp=2.5`、限幅 0.4/0.4/1.5；
`Q=diag(25,25,200,10)`、`R=I`、`K=[[3.1648,0,0,0],[0,3.1648,0,0],[0,0,12.3533,2.3140]]`。
详见 [Model/Lqr/README.md](../Model/Lqr/README.md)（含完整输出、DARE/API、限制）。

### 5.2 固件构建

2026-12-27 本地构建通过、无 warning：

```text
text 119540 / data 41096 / bss 47512
```

新增 `ctrl` 任务（prio 5、768 字栈）与 `control` 命令；已用 `--speed 500` 烧录上板。
上板实测 `heap` 空闲 **4512B**（控制任务 + mutex + 参数；仍可运行）。

### 5.3 实车闭环（2026-12-27 晚，60Ω 终端；**通过**）

前提修正：
- **HWT101 yaw 符号**：raw 四轮 `+40` 实测 HWT101 yaw **增大**，但该轮向物理上是左前/右后
  反向（车体 CW），LQR 要 CCW 为正；不取反时正 yaw 误差 → 负 omega → raw 四轮 + → yaw
  继续增大（50Hz 0.1m 实测 yaw -82°→+111°）。`BOARD_IMU_YAW_SIGN/OMEGA_SIGN` 改为 **-1**
  后闭环正常。
- 50Hz 调参：`K` 用 dt=0.02 DARE 解，`kp=1.0`、限速 0.25m/s；默认 10ms K + kp2.5/0.4m/s
  在实测延迟下超调（0.1m 走到 143mm）。

| 命令 | 结果 | 位置误差 | yaw | TEC |
| --- | --- | --- | --- | --- |
| `control move 100 0 8000` | TARGET，3.20s | (-1,-5)mm ≈ 5mm | -105.9°→-105.3° | 29 |
| `control move 0 100 8000` | TARGET，3.50s | (5,-1)mm ≈ 5mm | -104.8°→-104.4° | 0 |
| `control move 300 0 12000` | TARGET，8.97s | (1,5)mm ≈ 5mm | -103.8°→-103.3° | 0 |
| `control move 0 300 12000` | TARGET，9.14s | (-2,2)mm ≈ 3mm | -102°→-101.5° | 25 |

- `bench move fwd 60 800` PASS：四轮各约 27k counts、yaw -0.38°；
- 每段到位后自动停车并 disable；四轮最终 en=0/speed=0；
- EKF 全程 `wheel_ok=1`，允许 500ms 丢失；TEC 0~29；堆空闲 4512B。

### 5.4 过程记录

- 50Hz 首测（10ms K/kp2.5/0.4m/s）超调，4s 误差 42mm；100Hz 因 CAN 负载更差，回退 50Hz。
- 试过 **轮询式** CAN TX 队列（32 帧 + canrx 1ms 排空 + prio 6）：bench PASS，但 EKF 漏拍严重
  （TEC 63、missed 858），已回退直发；保留发送失败重试、EKF 15ms/100ms、wheel_ok 500ms 容忍。
- **当前实现（2026-12-27 晚，已上电验证）**：**TX 邮箱空中断驱动队列**：
  - `emm42_send_packet` 只入 32 帧静态队列并立即 kick；不阻塞等邮箱；
  - `Board_Can` 使能 `CAN1_TX_IRQn` + `CAN_IT_TX_MAILBOX_EMPTY`，TX 完成回调调用
    `emm42_motor_tx_isr()` 继续泵队列；
  - **防止“队列空后卡死”**：ISR 在队列空时直接返回，不设“只能等中断再发”的常驻状态；
    每次 enqueue 都重新 kick；3 个邮箱满时由 TX 空中断接力；
  - 上电验证：连续 `motor query`、空闲 2s 后再 query、`bench move` 均正常，无发送死锁。
- **四轮应答全开（Response=Receive）实测**：
  - `bench move fwd 60 800` PASS；
  - **50Hz**（`canrx` 提到 prio 6，EKF query wait 15ms）：`control move 100 0 8000` →
    **TARGET 3.29s、误差 5mm、TEC=0**；wheel_ok=1，missed 280；当前采用 50Hz 基线。
  - **100Hz**（K 仍为 20ms 整定值，仅验证 CAN/EKF）：`canrx` prio 2 时 TEC=81；
    提到 prio 6 后 **TEC=0**，但 EKF 位置仍丢（`missed` 110/260），control 1.0~2.5s 后
    `reason=EKF`、几乎没动；把 query wait 放宽到 25ms 更差。**100Hz LQR 尚未通过**，
    需改 EKF 查询调度（如 EKF 50Hz/control 100Hz）或降低控制帧数，当前回退 50Hz。
- **100Hz 进展（2026-12-27 晚）**：
  - 控制/EKF 100Hz + 执行器同步 50Hz（每 2 拍，`canrx`6/EKF4）：`control move 100 0 8000`
    两次 TARGET（3.30s/5mm/TEC0；3.88s/7mm/TEC101），`missed` 270~330。
  - 完整 100Hz 同步（每拍 4 速度+2 触发+四轮应答+EKF 4 帧）：EKF 位置查询丢拍，
    control 1~2s 后 `reason=EKF`；`canrx`7/EKF6、EKF 50Hz/control100、非同步 100Hz 均未通过。
  - 当前保留 **100Hz 控制/LQR/EKF + 50Hz 同步执行器**；下一步需异步 EKF 查询/减少查询帧。
- 待继续：完整 100Hz 执行器与 EKF 查询调度；地毯/高速、tau 辨识、ID2 ACK 根因。

## 6. 限制与待确认

- 当前假设 `yaw_ref` 恒定、无转弯；如后续需要转弯，外环需路径/航向参考，`omega_ref` 不再为 0；
- 一阶执行器时间常数、轮径/轮心距、CAN 延迟待实车辨识；
- 高速/地毯需增益调度、打滑门控、光流融合；LQR 本身不能识别打滑；
- 100Hz 控制帧 + EKF 位置查询的 CAN 负载需在终端修好后复测；
- `control` 是台架/调试命令，正式比赛状态机应由上层任务调用 `Board_Control_*`。
