# Model/Lqr — 麦轮 LQR 速度/位置控制器 + 主机仿真

纯 C99、无 HAL/FreeRTOS、无动态内存；可在主机上独立仿真，也可直接加入固件。
Mangguo 的 BSP/控制任务由主智能体按头文件契约接入；本目录**不包含 BSP、CAN、EMM42 或 RTOS 代码**。

- 控制器：内环 LQR（状态 `[vx, vy, yaw, omega]`，输入 `[vx_cmd, vy_cmd, omega_cmd]`）+ 外环位置 P；
- 场景：直行、左/右横移、直行+横移组合、停车保持、初始 yaw 偏差、yaw/速度扰动；
- 不实现曲线跟踪、原地转路径或复杂轨迹，符合比赛“基本不拐弯、跨垄横移、保持 yaw”的动作特点；
- 默认参数由 100 Hz 主机仿真整定，全部场景与 API 检查通过：`TEST PASS`。

## 1. 坐标系与动作约定

与 [Model/KF](../KF/README.md) 的 EKF 完全一致：

- 车体系：`x` 向前、`y` 向左、`yaw` 逆时针为正；单位 m、m/s、rad、rad/s；
- 世界系：`x/y` 为 EKF 输出位置，`yaw` 为 EKF 输出航向；
- 控制周期：默认 `dt = 0.01 s`（100 Hz）；
- 轮序/逆运动学：沿用 `Model/KF/inc/mecanum_ekf.h` 的 X 型麦轮约定，由调用方完成
  `[vx_cmd, vy_cmd, omega_cmd] → 四轮转速 → Board_Motor_SetWheelRpmSync`；
- 本控制器输出的 `vx_cmd/vy_cmd/omega_cmd` 是**车体系速度指令**，不是轮速或 PWM。

比赛动作映射（2026-12-27 用户确认）：

| 动作 | 控制器模式 | 说明 |
| --- | --- | --- |
| 直行 | 位置模式（或速度模式） | `x_ref` 为目标，`y_ref` 保持；`yaw_ref` 恒定 |
| 左/右横移（跨垄） | 位置模式（或速度模式） | `y_ref` 为目标；`x_ref` 保持；`yaw_ref` 恒定 |
| 停车保持 | 位置模式 | 目标不变，保持 1~2 s；yaw 同时保持 |
| 初始航向偏差/扰动恢复 | 位置模式或速度模式 | 仅做原地 yaw 闭环，不规划转弯路径 |

## 2. 控制器设计

### 2.1 内环 LQR 模型

状态与输入：

```text
x = [vx, vy, yaw, omega]^T        (m/s, m/s, rad, rad/s)
u = [vx_cmd, vy_cmd, omega_cmd]^T (m/s, m/s, rad/s)
```

执行器一阶模型（DARE 与仿真采用的设计模型；实车 `tau`/延迟需辨识）：

```text
vx_dot    = (vx_cmd    - vx)    / tau_v
vy_dot    = (vy_cmd    - vy)    / tau_v
yaw_dot   = omega
omega_dot = (omega_cmd - omega) / tau_w
```

连续矩阵：

```text
A_c = [[-1/tau_v, 0,        0,           0    ],
       [0,        -1/tau_v, 0,           0    ],
       [0,        0,        0,           1    ],
       [0,        0,        0,           -1/tau_w]]
B_c = [[1/tau_v, 0,       0      ],
       [0,       1/tau_v, 0      ],
       [0,       0,       0      ],
       [0,       0,       1/tau_w]]
```

采用 ZOH 离散（`alpha_v = exp(-dt/tau_v)`、`alpha_w = exp(-dt/tau_w)`）：

```text
A_d = [[alpha_v, 0,       0,                     0        ],
       [0,       alpha_v, 0,                     0        ],
       [0,       0,       1,                     tau_w*(1-alpha_w)],
       [0,       0,       0,                     alpha_w  ]]
B_d = [[1-alpha_v, 0,         0                       ],
       [0,         1-alpha_v, 0                       ],
       [0,         0,         dt - tau_w*(1-alpha_w)   ],
       [0,         0,         1-alpha_w               ]]
```

平衡点 `x_ref = [vx_ref, vy_ref, yaw_ref, 0]^T`，控制律：

```text
u = [vx_ref, vy_ref, 0]^T - K * (x - x_ref)
```

其中 `yaw` 误差用 ±π 包裹；默认 `tau_v = tau_w = 0.10 s`、`dt = 0.01 s`。

### 2.2 Q/R、DARE 与默认增益

默认权重按物理量纲选取（m/s、rad、rad/s）：

```text
Q = diag(25, 25, 200, 10)
R = diag(1, 1, 1)
```

含义：速度误差权重 25（约 0.2 m/s 误差量级）、yaw 误差权重 200（约 0.07 rad 量级）、
omega 权重 10（约 0.32 rad/s 量级）；控制输入代价统一为 1。Q/R 增大/减小可调整响应与噪声放大。

求解离散 DARE：

```text
P = A_d^T P A_d - A_d^T P B_d (R + B_d^T P B_d)^-1 B_d^T P A_d + Q
K = (R + B_d^T P B_d)^-1 B_d^T P A_d
```

离线（Python/SciPy double）得到、并写入 `mecanum_lqr_init()` 的默认增益：

```c
k[3][4] = {
    { 3.1648428f,  0.0f,        0.0f,        0.0f       },
    { 0.0f,        3.1648428f,  0.0f,        0.0f       },
    { 0.0f,        0.0f,        12.353309f,  2.3140104f }
};
```

对应闭环离散极点：`vx/vy` 0.6037，`yaw/omega` 0.7208 / 0.9579；离散系统稳定。
默认参数下 `mecanum_lqr_compute_gain()` 用 C 的 DARE 定点迭代重算，主机测试与内置 K 的
最大差为 `0.000e+00`（float 存储下完全一致）。

> `mecanum_lqr_compute_gain()` 内部用 `double` 迭代（上限 20000 次）、`expf` 做 ZOH；
> 重算路径栈占用约 1.5 KB（估算），**只用于初始化/调参/辨识 tau 后重算**，不要在 100 Hz
> 控制任务或 ISR 中每拍调用。`mecanum_lqr_init()` 本身只做结构体赋值，不调用 DARE。

### 2.3 外环位置 P（仅位置模式）

```text
e_b = R(-yaw) * (p_ref - p)
    = [ cos(yaw)*(x_ref-x) + sin(yaw)*(y_ref-y),
       -sin(yaw)*(x_ref-x) + cos(yaw)*(y_ref-y) ]

vx_ref = clamp(vx_ff + kp_x * e_bx, -max_vx, +max_vx)
vy_ref = clamp(vy_ff + kp_y * e_by, -max_vy, +max_vy)
yaw_ref = 调用方给定（一般恒定；不转弯）
```

默认 `kp_x = kp_y = 2.5 1/s`。速度模式直接使用 `vx_ff/vy_ff`（同样限幅），`x_ref/y_ref` 不参与。
外环**没有积分器**：理想一阶执行器、无持续扰动时无位置静差；积分/抗饱和留作后续扩展
（见第 6 节限制）。当前 API 不暴露积分状态，切换模式无积分饱和问题。

### 2.4 限幅与诊断

默认输出限幅：

```text
vx_cmd    ∈ [-0.4, +0.4] m/s
vy_cmd    ∈ [-0.4, +0.4] m/s
omega_cmd ∈ [-1.5, +1.5] rad/s
```

`vx_ref/vy_ref` 先按 `max_vx/max_vy` 限幅，LQR 原始输出再按同样限幅，因此位置误差再大也不会
输出超过车体速度上限的指令。

`mecanum_lqr_step()` 额外维护只读诊断字段（不属于控制状态）：

- `last_raw[3]`：该拍限幅前 LQR 原始指令 `[vx, vy, omega]`；
- `last_sat_mask`：bit0/bit1/bit2 分别表示 `vx/vy/omega` 原始指令被限幅，`0` 表示未饱和。

饱和统计是“LQR 输出限幅”；位置外环 `vx_ref/vy_ref` 的限幅可能同时发生，但不会单独置位。
`mecanum_lqr_init()` 会把诊断清零；`set_*` 不会清除诊断；每次成功 `step` 覆盖，失败清零。

## 3. API 与集成说明

文件：`inc/mecanum_lqr.h`（Doxygen 注释）、`src/mecanum_lqr.c`。四个契约函数签名与参数顺序
保持不变：

```c
void mecanum_lqr_init(mecanum_lqr_t *ctrl);
int mecanum_lqr_step(mecanum_lqr_t *ctrl, mecanum_lqr_mode_t mode,
                     float x_ref, float y_ref, float yaw_ref,
                     float vx_ff, float vy_ff,
                     const mecanum_pose_t *pose,
                     float vx, float vy, float omega,
                     float *vx_cmd, float *vy_cmd, float *omega_cmd);
```

`mecanum_lqr_t` 保留契约字段 `dt/tau_v/tau_w/kp_x/kp_y/max_vx/max_vy/max_omega/k[3][4]`，
新增权重字段 `q_vx/q_vy/q_yaw/q_omega/r_vx/r_vy/r_omega` 与诊断字段 `last_raw/last_sat_mask`。
可选的调参/重算接口：

```c
int mecanum_lqr_compute_gain(mecanum_lqr_t *ctrl);
int mecanum_lqr_set_weights(mecanum_lqr_t *ctrl,
                            float q_vx, float q_vy, float q_yaw, float q_omega,
                            float r_vx, float r_vy, float r_omega);
int mecanum_lqr_set_plant(mecanum_lqr_t *ctrl, float dt, float tau_v, float tau_w);
int mecanum_lqr_set_outer_gains(mecanum_lqr_t *ctrl, float kp_x, float kp_y);
int mecanum_lqr_set_limits(mecanum_lqr_t *ctrl,
                           float max_vx, float max_vy, float max_omega);
```

### 3.1 调用约定

- `pose`：EKF 世界系位姿；位置模式使用 `x/y/yaw`，速度模式只用 `yaw`（`x/y` 不参与，
  可为任意值）；`pose` 指针必须非空；
- `vx/vy/omega`：车体系速度，来自 EKF 状态（`x[3..5]`）或轮速融合值；单位 m/s、rad/s；
- `x_ref/y_ref`：位置模式为世界系目标；速度模式**忽略**（仍要求非空指针，允许传任意值/NaN，
  测试已覆盖）；
- `vx_ff/vy_ff`：车体系前馈；位置模式中叠加到外环 P；速度模式中直接作为参考速度；
- `yaw_ref`：目标航向（rad）；两种模式都参与 yaw 闭环；误差 ±π 包裹；
- 输出：车体系速度指令，已限幅；调用方按 `Model/KF` 逆运动学转换并同步下发四轮；
- 返回：`0` 成功；`-1` 参数错误（空指针、非法模式、控制器字段无效、非有限输入）。
  失败时把非空输出清零并清除诊断；调用方应检查返回值并停车/保持安全状态。

### 3.2 默认参数与整定

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `dt` | 0.01 s | 100 Hz；实际周期变化需 `set_plant` |
| `tau_v` / `tau_w` | 0.10 s / 0.10 s | 车体速度/角速度执行器一阶时间常数，待实车辨识 |
| `kp_x` / `kp_y` | 2.5 / 2.5 1/s | 外环位置 P；`0` 表示纯前馈 |
| `max_vx` / `max_vy` / `max_omega` | 0.4 / 0.4 / 1.5 | 车体系速度/角速度上限 |
| `Q` | diag(25, 25, 200, 10) | 速度/yaw/omega 状态权重 |
| `R` | diag(1, 1, 1) | 输入权重 |
| `K` | 见上 | DARE 解；默认初始化直接写入 |

集成建议：

1. 初始化一次：`mecanum_lqr_init(&ctrl);`，之后 100 Hz 调 `mecanum_lqr_step()`；
2. 直行/横移/停车保持使用 `MECANUM_LQR_MODE_POSITION`；长距离纯速度段可用
   `MECANUM_LQR_MODE_VELOCITY`（位置不参与，避免位置目标切换引起加减速）；
3. `yaw_ref` 建议取进入动作时的期望航向并保持不变；若 EKF 的 yaw 零位与场地系不同，先在
   上层做零位/坐标变换；
4. 初始 yaw 误差较大时，控制器会同时纠正 yaw 和位置，路径会先偏向一侧再收敛
   （仿真中 0.5 rad 初始偏差、0.6 m 直行的横向路径峰值约 49 mm）。窄通道内如果需要更直的
   轨迹，可先以当前位置为目标原地把 yaw 收敛到 <2° 再开始平移，或降低平移阶段的位置增益；
5. 实车接入前先按 [Docs/Localization.md](../../Docs/Localization.md) 标定 EKF，再把 EKF 发布的
   `pose` 和速度送入控制器；若 EKF 位置跳变/打滑，LQR 会直接跟随，需在上层做质量门控；
6. 实车辨识 `tau_v/tau_w` 和控制延迟后，用 `mecanum_lqr_set_plant()`（或改字段后
   `mecanum_lqr_compute_gain()`）重算 K；`set_weights()` 可调整噪声/响应折中；
7. 当前默认 `max_vx=0.4 m/s`、`max_omega=1.5 rad/s`；比赛若提高速度或上地毯，需重新整定
   并做增益调度（见限制）。

## 4. 主机仿真设置

`test/test_mecanum_lqr.c` 模拟 100 Hz 被控对象：

- 被控对象：`vx/vy` 一阶响应 `tau_v=0.10 s`、`omega` 一阶响应 `tau_w=0.10 s`（与控制器模型
  同参数）；位置/航向用中点 yaw 积分；指令经过 **2 拍（20 ms）执行器延迟**；
- 测量噪声（高斯，代表 EKF/IMU 短时噪声，不是 35 s 漂移）：位置 3.0 mm、yaw 0.086°
  （0.0015 rad）、`vx/vy` 10 mm/s、`omega` 0.01 rad/s；
- 初始 yaw 偏差：0.5 rad（28.65°）；扰动场景在 3.2~3.5 s 注入 0.3 s 的外部车体速度/角速度：
  `dvy=+0.15 m/s`、`domega=+1.5 rad/s`（测量包含扰动，模拟陀螺/轮速看到真实扰动）；
- 控制器模型（ZOH）与仿真对象（速度一阶精确离散 + 中点 yaw）存在轻微模型差异，属于有意保留的
  建模误差；真实车辆的 `tau`、延迟和打滑比这更复杂；
- 每个场景对 5 个固定噪声种子（seed 1..5）运行，表中报告**最坏值**（final/peak/settle 取 5 个
  种子的最大值，RMS 也取最大）；因此结果可复现，且不是单次幸运样本；
- 不模拟转弯路径/原地转轨迹；yaw 初始偏差和扰动只做原地航向恢复。

### 4.1 场景

| 场景 | 目标/动作 | 时长 | 保持窗口 | 初始 yaw | 说明 |
| --- | --- | --- | --- | --- | --- |
| `fwd_0.6` | `(0.6, 0)` 直行 | 5.0 s | 最后 2.0 s | 0 | 基础直行 |
| `fwd_1.0` | `(1.0, 0)` 直行 | 6.5 s | 2.0 s | 0 | 较长直行 |
| `left_0.35` | `(0, +0.35)` 左移 | 4.5 s | 2.0 s | 0 | 左横移（跨垄） |
| `right_0.35` | `(0, -0.35)` 右移 | 4.5 s | 2.0 s | 0 | 右横移 |
| `fwd+strafe` | 先 `(0.6, 0)` 再 `(0.6, 0.3)` | 7.5 s | 2.0 s | 0 | 3.5 s 切换目标；直行+横移组合 |
| `hold_0.4` | `(0.4, 0)` 后保持 | 5.5 s | 2.0 s | 0 | 停车保持 |
| `yaw_init_hold` | `(0, 0)`，纠正初始 yaw | 4.5 s | 2.0 s | +0.5 rad | 原地航向恢复、位置保持 |
| `yaw_init_fwd` | `(0.6, 0)`，初始 yaw 偏差 | 6.0 s | 2.0 s | +0.5 rad | 航向+位置同时恢复 |
| `yaw_disturb` | `(0.4, 0)` 保持中受扰 | 6.5 s | 2.0 s | 0 | 3.2~3.5 s 外部速度/角速度扰动 |

另有独立的**速度模式测试**：`ff=(0.30, -0.15) m/s` 持续 1.5 s，再停止 1.0 s；`x_ref/y_ref`
故意传 `(9, 9)` 以验证速度模式确实忽略位置目标；初始 yaw=0.5 rad、同样噪声/延迟。

### 4.2 指标定义

- **最终位置误差**：结束时刻真值 `(x, y)` 与最终目标 `(x_ref, y_ref)` 的距离；
- **最大超调**：每个目标段沿“段起点 → 段目标”方向投影，`max(0, 最大投影 - 段长)/段长`；
  组合动作分段计算后取最大；
- **横向耦合（cross-track）**：采样点到“段起点 → 段目标”直线的垂直距离；报告 RMS 与峰值，
  各段取最大；对齐的直行/横移/组合场景要求峰值 < 10 mm；
- **yaw 误差**：`|wrap(yaw - yaw_ref)|`；报告最终值、全流程峰值、保持窗口峰值；
- **保持窗口**：最后 2.0 s；报告位置 RMS/峰值、yaw RMS/峰值、窗口内饱和拍数；
- **settle**：最后一次越界（位置 >10 mm 或 yaw >2°）的时刻；要求发生在保持窗口开始前；
- **饱和**：`last_sat_mask` 非零的步数；报告总数与 vx/vy/omega 各自步数；保持窗口内必须为 0；
- **yaw_settle**：最后一次 `|yaw|>2°` 的时刻（场景 7/8 用于验证航向恢复 <1.5 s）；
- **扰动指标**：扰动开始后的位置/yaw 峰值，以及扰动结束后恢复到“位置<10 mm 且 yaw<2°”
  所需时间（`recover`）；要求位置峰值 <50 mm、yaw 峰值 <15°、恢复 <1.0 s。

### 4.3 阈值

| 指标 | 阈值 |
| --- | --- |
| 最终位置误差 | < 10 mm |
| 最终 yaw 误差 | < 2° |
| 最大超调 | < 10% |
| 对齐场景 cross-track 峰值 | < 10 mm |
| 保持窗口位置峰值 | < 10 mm |
| 保持窗口 yaw 峰值 | < 2° |
| 保持窗口饱和拍数 | 0 |
| settle（进入保持窗口前稳定） | 不晚于保持窗口开始 + 20 ms |
| 初始 yaw 场景 yaw_settle | < 1.5 s |
| 扰动峰值（位置 / yaw / 恢复） | < 50 mm / < 15° / < 1.0 s |
| 速度模式跟踪误差 RMS/峰值 | < 20 mm/s / < 50 mm/s |
| 速度模式停止后速度 RMS | < 20 mm/s |
| 速度模式最终 yaw / target 忽略 | < 2° / 最终位置远离 (9,9)（<3 m） |

## 5. 实测结果（主机仿真，2026-12-27）

编译/运行命令（本次实际执行）：

```powershell
# 方式 A：Makefile（Windows 用 mingw32-make；Linux 用 make）
cd Model/Lqr/test
mingw32-make run

# 方式 B：直接从工程根目录编译，产物放在 Model/Lqr/test/ 下（不在根目录留文件）
gcc -O2 -Wall -Wextra -IModel\KF\inc -IModel\Lqr\inc `
    Model\Lqr\src\mecanum_lqr.c Model\Lqr\test\test_mecanum_lqr.c `
    -lm -o Model\Lqr\test\test_lqr.exe
Model\Lqr\test\test_lqr.exe
```

> 提示中的命令是 `-o test_lqr.exe`；若在工程根目录执行会把可执行文件落在根目录，因此本次改为
> `-o Model/Lqr/test/test_lqr.exe`，编译参数与源文件完全相同。`gcc -std=c99 -Wall -Wextra -Wpedantic`
> 也已单独编译通过、无 warning。

真实输出（5 个噪声种子最坏值；完整控制台输出）：

```text
============================================================
Mangguo AgriCore - mecanum LQR host simulation & API tests
============================================================
Controller: dt=0.01s tau_v=tau_w=0.10s kp=2.5 Q=diag(25,25,200,10) R=I
Limits: vx=0.4m/s vy=0.4m/s omega=1.5rad/s
Plant: first-order 100Hz, 2-step command delay, midpoint kinematics
Noise: pos=3.0mm yaw=0.086deg vel=0.010m/s omega=0.010rad/s (Gaussian)
Scenarios: 9, each worst-case over 5 noise seeds; thresholds: pos<10mm yaw<2deg over<10% xtrack<10mm hold_sat=0


=== 1. API / default gain / DARE / validation ===
  ok   init dt = 0.01 s
  ok   init tau_v = tau_w = 0.10 s
  ok   init kp_x = kp_y = 2.5 1/s
  ok   init limits 0.4/0.4/1.5
  ok   init fixed K = [3.16484, 3.16484, 12.35331, 2.31401]
  ok   init diagnostics clear
  ok   compute_gain() converges on defaults
       max |K_recomputed - K_default| = 0.000e+00
  ok   recomputed DARE K matches built-in default K
  ok   compute_gain rejects dt=0
  ok   failed compute leaves K unchanged
  ok   compute_gain rejects q_yaw=0
  ok   set_weights() recomputes gain
  ok   Q=(50,50,100,10) -> K_v ~= 4.2903
  ok   set_weights rejects negative Q
  ok   set_outer_gains() accepts non-negative gains
  ok   set_outer_gains rejects negative gain
  ok   set_limits() accepts positive limits
  ok   set_limits rejects zero limit
  ok   set_plant() accepts positive tau and recomputes gain
  ok   set_plant rejects tau_v=0
  ok   step rejects NULL ctrl and zeroes outputs
  ok   step rejects NULL pose
  ok   step rejects invalid mode
  ok   position mode rejects NaN x_ref
  ok   step rejects NaN vx
  ok   velocity mode ignores x_ref/y_ref (NaN accepted, zero output)
  ok   outputs clamped to +max_vx / -max_vy / +max_omega
  ok   last_raw/last_sat_mask report saturation
  ok   yaw wrap across +pi/-pi: small positive omega (not saturated)
  ok   yaw wrap across -pi/+pi: small negative omega (not saturated)
  ok   position mode rotates world +x error to body -y at yaw=+pi/2
  ok   position hold at target with zero velocity outputs ~0

API checks: 32/32 passed

=== 2. Position / yaw-hold scenarios (worst of 5 seeds) ===
[PASS] fwd_0.6       pos= 0.89mm yaw=0.04deg yaw_pk= 0.06deg over= 0.1% xtrk= 0.7/ 2.0mm settle=2.27s yaw_settle=0.00s sat=100/500 (vx=100 vy=0 w=0)
       hold 2.0s: pos RMS=1.05mm peak=2.26mm | yaw RMS=0.02deg peak=0.05deg | hold_sat=0
[PASS] fwd_1.0       pos= 1.03mm yaw=0.07deg yaw_pk= 0.07deg over= 0.1% xtrk= 0.6/ 2.0mm settle=3.29s yaw_settle=0.00s sat=175/650 (vx=175 vy=0 w=0)
       hold 2.0s: pos RMS=0.85mm peak=1.60mm | yaw RMS=0.03deg peak=0.07deg | hold_sat=0
[PASS] left_0.35     pos= 0.69mm yaw=0.02deg yaw_pk= 0.06deg over= 0.5% xtrk= 0.5/ 1.5mm settle=1.63s yaw_settle=0.00s sat= 56/450 (vx=0 vy=56 w=0)
       hold 2.0s: pos RMS=0.90mm peak=1.82mm | yaw RMS=0.03deg peak=0.05deg | hold_sat=0
[PASS] right_0.35    pos= 0.69mm yaw=0.02deg yaw_pk= 0.06deg over= 0.3% xtrk= 0.5/ 1.5mm settle=1.68s yaw_settle=0.00s sat= 57/450 (vx=0 vy=57 w=0)
       hold 2.0s: pos RMS=1.19mm peak=2.41mm | yaw RMS=0.03deg peak=0.05deg | hold_sat=0
[PASS] fwd+strafe    pos= 0.47mm yaw=0.04deg yaw_pk= 0.07deg over= 0.3% xtrk= 0.8/ 2.0mm settle=5.01s yaw_settle=0.00s sat=146/750 (vx=100 vy=47 w=0)
       hold 2.0s: pos RMS=1.27mm peak=3.23mm | yaw RMS=0.03deg peak=0.07deg | hold_sat=0
[PASS] hold_0.4      pos= 0.58mm yaw=0.03deg yaw_pk= 0.06deg over= 0.2% xtrk= 0.7/ 2.0mm settle=1.78s yaw_settle=0.00s sat= 67/550 (vx=67 vy=0 w=0)
       hold 2.0s: pos RMS=0.77mm peak=1.79mm | yaw RMS=0.02deg peak=0.05deg | hold_sat=0
[PASS] yaw_init_hold pos= 0.69mm yaw=0.02deg yaw_pk=28.65deg over= 0.0% xtrk= 0.0/ 0.0mm settle=0.74s yaw_settle=0.74s sat= 20/450 (vx=0 vy=0 w=20)
       hold 2.0s: pos RMS=1.00mm peak=2.11mm | yaw RMS=0.03deg peak=0.05deg | hold_sat=0
[PASS] yaw_init_fwd  pos= 1.41mm yaw=0.03deg yaw_pk=28.65deg over= 0.2% xtrk=14.0/49.1mm settle=2.22s yaw_settle=0.74s sat= 95/600 (vx=95 vy=23 w=20)
       hold 2.0s: pos RMS=0.77mm peak=1.81mm | yaw RMS=0.03deg peak=0.05deg | hold_sat=0
[PASS] yaw_disturb   pos= 1.03mm yaw=0.07deg yaw_pk= 9.44deg over= 0.3% xtrk= 2.3/10.5mm settle=3.82s yaw_settle=3.82s sat= 98/650 (vx=67 vy=6 w=31)
       hold 2.0s: pos RMS=0.85mm peak=1.60mm | yaw RMS=0.04deg peak=0.12deg | hold_sat=0 | dist: pos_pk=10.7mm yaw_pk= 9.4deg recover=0.32s

Simulation scenarios: 9/9 passed

=== 3. Velocity mode: ff=(0.30,-0.15) m/s for 1.5s, then stop 1.0s ===
Targets (9,9) passed deliberately; yaw0=0.5rad; yaw_ref=0; worst of 5 seeds
velocity: vx err RMS= 6.02mm/s peak=14.02mm/s | vy err RMS= 6.22mm/s peak=16.36mm/s
stop: speed RMS= 8.81mm/s peak=16.75mm/s | final yaw=0.04deg yaw_settle=0.74s | final pos=493.40mm (target 9m away) sat=26
[PASS] velocity mode / target ignored / stop / yaw hold

=== 4. Baseline: LQR vs K=0 (outer P + feedforward only, no inner feedback) ===
scenario       ctrl   final_pos  final_yaw    settle    recover    xtrack_pk  hold_yaw_pk
fwd_0.6        LQR      0.89mm    0.04deg    2.27s     0.00s      2.00mm      0.05deg
fwd_0.6        K=0      0.58mm    0.00deg    1.92s     0.00s      0.79mm      0.00deg
yaw_init_fwd   LQR      1.41mm    0.03deg    2.22s     0.00s     49.12mm      0.05deg
yaw_init_fwd   K=0      0.92mm   28.65deg    6.00s     0.00s     81.83mm     28.65deg
yaw_disturb    LQR      1.03mm    0.07deg    3.82s     0.32s     10.51mm      0.12deg
yaw_disturb    K=0      0.63mm   25.78deg    6.50s     3.00s     36.87mm     25.78deg
K=0 aligned forward still converges (ideal plant, outer P only); it cannot
correct yaw initial error or reject the yaw disturbance -> LQR inner loop is
needed for heading hold. [PASS] baseline effect

=== Summary ===
API checks:          32/32 PASS
Simulation scenarios: 9/9 PASS
Velocity mode:       PASS
Baseline effect:     PASS

TEST PASS
```

### 5.1 结果解读

- **直行/横移/组合/保持**：5 个种子最坏值最终位置 0.47~1.03 mm、最终 yaw 0.02~0.07°、
  超调 0.1~0.5%、cross-track 峰值 ≤2.0 mm；保持 2 s 的位置峰值 ≤3.23 mm、yaw 峰值 ≤0.07°，
  保持窗口饱和拍数均为 0。位置模式在理想一阶对象上无明显稳态误差。
- **饱和**：直行/横移过程中 `vx` 或 `vy` 有 56~175 拍达到 ±0.4 m/s 上限，属于加速/减速阶段的
  预期限幅（`sat` 列）；保持窗口没有饱和。yaw 初始 0.5 rad 时 `omega` 饱和 20 拍，
  0.74 s 内把 yaw 收回 <2°。
- **初始 yaw 0.5 rad**：`yaw_init_hold` 位置保持 0.69 mm、yaw 0.74 s 收敛；
  `yaw_init_fwd` 最终位置 1.41 mm、yaw 0.03°、yaw 0.74 s 收敛，但边纠正航向边平移使路径
  横向峰值达到 49.1 mm（不参与 10 mm cross-track 门限；这是初始 28.65° 航向偏差造成的
  预期路径偏移，不是最终定位误差）。窄通道建议先原地对准 yaw 再平移，见 3.2 节。
- **yaw 扰动**：0.3 s 外部 `dvy=+0.15 m/s`、`domega=+1.5 rad/s` 期间，位置峰值 10.7 mm、
  yaw 峰值 9.44°；扰动结束后 0.32 s 恢复到位置 <10 mm 且 yaw <2°，最终 1.03 mm / 0.07°。
- **速度模式**：`x_ref/y_ref=(9,9)` 被忽略；稳定段速度跟踪 RMS 6.02/6.22 mm/s、峰值
  14.02/16.36 mm/s；停止 1.0 s 后（取 2.2~2.5 s 窗口）速度 RMS 8.81 mm/s、最终 yaw 0.04°。
- **LQR vs K=0（仅外环 P + 前馈，无内环反馈）**：
  - 对齐直行 `fwd_0.6` 中 K=0 也能收敛（0.58 mm、1.92 s），甚至比 LQR（0.89 mm、2.27 s）
    略快；**在理想一阶、无航向偏差的对象上，位置外环 P 本身就能完成任务**，这一点如实报告；
  - 但 K=0 没有 yaw 闭环：`yaw_init_fwd` 最终 yaw 28.65°、`yaw_disturb` 最终 yaw 25.78° 且
    恢复 3.0 s，均不满足 <2° 要求；LQR 分别 0.03°/0.07°、恢复 0.32 s；
  - 因此 LQR 的价值在于**内环速度跟踪、航向保持/抗扰与可整定的动态响应**，而不是声称
    “没有 LQR 就连位置都到不了”。若实车只做理想对齐直行，外环 P 也能工作；比赛中的
    初始航向偏差、扰动、速度模式和地毯/打滑才需要内环反馈与增益整定。

## 6. 限制与未验证项

1. **只覆盖直行/横移/停车保持 + 原地 yaw 恢复**：没有曲线路径、原地转轨迹、倒车或高速
   转弯；yaw 扰动只是原地恢复，未验证带速度时的航向扰动/侧滑。
2. **执行器参数待实车辨识**：`tau_v/tau_w=0.10 s`、2 拍延迟、无死区/无电流限幅都是仿真假设；
   实车 Emm42 + 减速器 + CAN 同步的真实响应可能更慢/有非线性。辨识后需用
   `mecanum_lqr_set_plant()` 重算 K，并复核限幅/延迟稳定裕度。
3. **高速/地毯需增益调度或自适应**：Q/R、kp、限幅在 ≤0.4 m/s、干硬地面条件下整定；地毯
   （软路面）打滑、轮速/陀螺噪声变化、有效滚动半径变化会让位置/航向误差增大。当前没有
   速度调度、打滑检测、自适应 R 或扭矩/电流门控；上地毯/提速前必须重新仿真和实车验证。
4. **无积分器**：位置外环是纯 P + 前馈。理想一阶对象无静差；但持续坡度、轮径偏差、地毯阻力、
   机械零偏或风阻会造成稳态偏差。当前 API 保持简单，未加积分/抗饱和；如需加，建议在
   外环增加带限幅的积分并做 anti-windup，且单独验证。
5. **依赖 EKF 位姿/速度质量**：`pose` 直接使用 EKF 输出；EKF 跳变、打滑、光流/陀螺异常或
   yaw 零偏都会直接进入控制器。本模块不做新息门控、异常检测或定位失效降级；需由
   `Board_Localization`/上层做质量门控，并考虑在 EKF 失效时切到速度模式或停车。
6. **扰动模型简化**：yaw 扰动以 0.3 s 外部车体速度和角速度脉冲模拟，不是完整轮胎/麦轮
   侧滑或力矩模型；真实碰撞/地毯打滑可能同时带来位置和航向更大的偏差，需要实车测试。
7. **没有建模轮/电机饱和、CAN 丢帧、同步延迟和电流限制**：只对车体速度指令限幅；四轮
   逆运动学后的轮速可能不同时达到电机上限；CAN 长帧丢包/同步 ACK 失败的处理在 BSP，
   本模块不感知。当前 CAN 同步/终端问题（用户正在断电检查）尚未解决，**本次未打开 COM8、
   未操作真实硬件、未烧录**。
8. **DARE 重算在目标板上的开销未实测**：`mecanum_lqr_compute_gain()` 使用 double 迭代与
   ~1.5 KB 栈（估算）；主机上收敛并复现默认 K，但 F407 上的耗时/栈/二进制增量未测。
   默认 `init` 不调用它。`step` 使用 `cosf/sinf/atan2f`，100 Hz 下的 F407 CPU 占用也未在
   目标板实测；接入后需用 `cpu`/`lograte` 复核控制任务余量。
9. **仿真不是实车精度**：3 mm 位置 / 0.086° yaw 测量噪声是 EKF 短时噪声假设；真实 EKF 在
   长距离、地毯、光流未接时可能明显更大。所有 <10 mm 指标仅代表**仿真**结果，不能当作
   实车验收结论。
10. **未写 BSP/固件**：本目录只有纯算法、主机测试和 README；`Board_Control`/Shell/BSP 接入
    由主智能体完成；本模块不改 `Model/KF`、`BSP/`、`Core/`、README、AGENTS 等文件。
11. **诊断字段与限幅语义**：`last_sat_mask` 只记录 LQR 最终输出限幅，不记录外环
    `vx_ref/vy_ref` 限幅；若上层需要更细的饱和统计，可读 `last_raw` 自行判断。失败时输出
    清零，调用方必须检查 `-1` 返回值并进入安全状态。

## 7. 构建与文件

```text
Model/Lqr/
├── inc/mecanum_lqr.h        # 控制器 API、默认参数与 Doxygen 说明
├── src/mecanum_lqr.c        # LQR + 外环 P + DARE 重算
├── test/test_mecanum_lqr.c  # API/参数校验 + 9 场景 + 速度模式 + K=0 对比
├── test/Makefile            # Windows/Linux 主机构建（gcc 默认，可覆盖 CC）
└── README.md
```

在 `Model/Lqr/test/` 下：

```bash
make run        # Linux
mingw32-make run  # Windows（CLion/MinGW）
```

从工程根目录等价命令：

```bash
gcc -O2 -Wall -Wextra -IModel/KF/inc -IModel/Lqr/inc \
    Model/Lqr/src/mecanum_lqr.c Model/Lqr/test/test_mecanum_lqr.c \
    -lm -o Model/Lqr/test/test_lqr
Model/Lqr/test/test_lqr
```

本次实际验证（2026-12-27，Windows + MinGW gcc 13.1 / mingw32-make）：

- `gcc -std=c99 -O2 -Wall -Wextra -Wpedantic` 编译通过，**无 warning**；
- `mingw32-make -C Model/Lqr/test run` 输出 `TEST PASS`，退出码 0；
- `API checks 32/32`、`Simulation scenarios 9/9`、`Velocity mode PASS`、`Baseline effect PASS`。

相关文档：[Model/KF/README.md](../KF/README.md)（EKF/麦轮运动学）、
[Docs/Localization.md](../../Docs/Localization.md)（实车定位标定）、
[AGENTS.md](../../AGENTS.md)（项目进度与集成约定）。
