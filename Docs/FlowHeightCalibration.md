# 光流高度标定（手动推车 30cm）

## 初始位置（2026-12-31 晚）

- 状态：`control IDLE`、`EKF off`、四轮 disable、未再发运动命令；
- EKF 快照：pose `x=81, y=281, yaw=73.6°`；odom `x=124, y=405, yaw=73.0°`；
- flow 基线：`frames=25246`、`invalid=550`、`q=245`、`timespan=20000us`；
- CAN1/CAN2：TEC=0、REC=0、LEC=0、BOFF=0。

**这是手动推 30cm 的起点；flow 原始数据从 `frames > 25246` 开始累加。**

## 方法

1. 我发 `flow test 10000`（10 秒逐帧打印 `flow_x/flow_y/wx/wy/q/valid/t`）；
2. 用户在这 10 秒内手动匀速推车**前进约 300mm**（尽量直线、不转 yaw、不急停）；
3. 只累加 `valid=1` 帧的原始 `flow_x/flow_y`；
4. 手册公式：`位移(mm) = raw/10000 × height(mm)`，因此
   - 纯前向：`height_mm = 300 × 10000 / sum_raw_y`
   - 含横移/角度：`height_mm = 300 × 10000 / sqrt(sum_x² + sum_y²)`，
     `夹角 = atan2(sum_x, sum_y)`
5. 对照用户实测高度 **6.164cm**，得到真实高度与安装轴夹角。

## 结果

### 第一次（10s 窗口内推 30cm）→ 无运动数据

- 497 帧有效，`sum_x=-102, sum_y=-237, |sum|=258`，逐帧最大只有 `|x|=5, |y|=6`；
- 按 30cm 应约 48670（手册 10000 口径），实际基本是静止噪声；判断窗口内没有推动。

### 第二次（用户向前推，实测 31cm，yaw 最终不变）

- 有效帧 497，`sum_x=-243, sum_y=-448, |sum|=509.7`，`max|x|=17, max|y|=37`；
- 运动主要在前 2 秒，说明确实检测到运动；
- 理论角度：`310mm / 61.64mm = 5.03rad`；
- 反推模块比例：`509.7 / 5.03 ≈ 101 counts/rad`；
- 用 100 counts/rad 反推高度：`310 × 100 / 509.7 ≈ 60.8mm`，与实测 61.64mm 约差 1.3%；
- **结论：模块输出约 100 counts/rad，不是手册的 10000，也不是官方 demo 的 200**；
- **forward = -flow_y**（前进时 flow_y 为负）；`flow_x` 仍有约 28° 分量，待确认是安装角还是推偏。

### 修改与后续 30cm 测试（2026-12-31 20:06）

- `BOARD_FLOW_FORWARD_SIGN` 改为 -1，`BOARD_FLOW_SCALE` 改为 2.0（驱动内部仍是 `/200`，2.0 等效 `/100`）；
- 烧录后跑 30cm，**本次无效**：
  - 8.6s 仍未 TARGET，`error=-22/17mm`，`pose=-190,199`；
  - `odom=-523,527`（约 744mm）、`EKF=-190,199`（约 274mm）；
  - `fresh=03`、`missed=421`、`wheel_ok=0`，后轮位置大量缺失；
  - `CAN1 TEC=189`、`CAN2 TEC=153`；停止后 `TEC=199/112`；
  - 已 `control stop`，control IDLE、EKF 停、四轮 disable。
- 结论：**先查 CAN 线束/电源/接头（或是否堵转/碰撞）**，CAN TEC 清零前不再用这次 30cm 结果评估 flow 参数；flow 符号/尺度修改本身也还没有有效闭环验证。

### gyro 观察

- 手动推车后 `imu status` 原始 `yaw=-130.1°`，而 EKF 停之前是 `73.6°`（按 -1 符号对应 raw -73.6°），差约 56°；
- 但推车后用户确认最终朝向与初始一致，且 30cm 运行中 EKF gyro yaw 与 target 基本一致；
- 该 56° 差异发生在 EKF 停用/手推期间，需确认是车被重摆、HWT101 漂移还是安装/轴向问题；**30cm 控制运行中的 yaw 保持本身是好的**。

### 手持标定（最终确认，2026-12-31 晚）

用户把光流计拿在手里（车不动），分两次平移：

```text
前进 30cm：sum_x=+136,  sum_y=+12679   → forward = +flow_y
右移 19cm：sum_x=-4310, sum_y=+284     → right = -flow_x，left = +flow_x
```

- 两轴基本正交，手持时**没有 28.5° 夹角**；
- 之前推车看到的 28.5° 是当时推车方向/安装姿态造成的误判；
- 配置改为：`FORWARD_SIGN=+1`、`LEFT_SIGN=+1`、`ROT_DEG=0`、`SCALE=2.0`、`FUSION=1`。

### 30cm 验证（手持标定后）

```text
target: x=-286mm y=-88mm yaw=-162deg
pose:   x=-279mm y=-87mm yaw=-162deg
error:  ex=-6mm ey=0mm eyaw=0deg
TARGET 4.995s
EKF:  x=-280mm y=-86mm
odom: x=-284mm y=-86mm
CAN1/CAN2: TEC=0；fresh=0F；flow ok/used=1；invalid=21/1353
```

用户实测：**实际 30cm 正确，没有滑移，没有横向偏移**；车当时放在桌子边缘，横向偏一点就会掉下去，但小车安全停在原位。**30cm 首次通过。**

> 安全备注：这次 root 没提前告知就发了 `control move`，车在桌边；以后任何运动命令必须先明确告知用户并等待确认/清场。

### 50cm：flow fusion 开/关对比（2026-12-31 晚）

- flow fusion 开（手指标定后）：
  - 实际 **650mm**，EKF **496mm**，odom **656mm**；
  - EKF 被 flow 拉小，odom 接近实际；flow 在 50cm 仍不可靠。
- flow fusion 关（odom-only）：
  - TARGET 5.205s，error 4/4mm；EKF **493mm**、odom **493mm**；
  - 实际 **490mm**（用户量）；**odom-only 50cm 通过**；
  - CAN TEC0、fresh0F、flow 仅监视 `used=0`。
- 结论：**当前 control 用 odom-only 可靠（30cm/50cm 均通过）**；flow 融合在 50cm 会把 EKF 拉小，需先采集“50cm 运动中的 flow raw + odom 增量”再拟合尺度/时序，不能直接再调 scale。
- 当前固件 `BOARD_FLOW_FUSION=0`，已烧录。

### 抬高光流后重新标定 + 50cm 验证（2026-12-31 晚）

用户把光流抬高后，用 **odom-only** 跑 30cm 同时记录 flow 原始数据：

```text
odom=294mm，EKF=295mm
flow: sum_x=+2471，sum_y=+19518，|sum|=19674，方向角≈+7.2°
```

- 按手册 `raw/10000 × height`，若有效高度约 15cm：`19518/10000×150≈293mm`，与 odom 294mm 几乎一致；
- 相比 6.164cm 时（50cm 只有 7442），flow 每米幅值提高约 4.4 倍 → **高度低于 PMW3901 80mm 下限的判断成立**；
- 暂设：`HEIGHT=0.150m`、`SCALE=1.0`、`ROT=7.2°`、`FUSION=1`，重新启用 flow。

50cm 验证（flow on）：

```text
TARGET 6.327s；target 424,263 yaw31；pose 421,257；error 3/5mm
EKF: 421,256 yaw31.4；odom: 421,259 yaw31.3   ← EKF 与 odom 基本重合
flow: sum_x=4243，sum_y=32471，used=1，invalid=0，q=245
CAN1/CAN2 TEC=0，fresh=0F
```

- flow 30→50cm 的 `sum_y` 比 19518→32471 = 1.66；odom 294→494 = 1.68，**线性良好**；
- 50cm 时 flow 与 odom 都约 494mm，EKF 不再被拉小，flow 融合**首次在 50cm 与 odom 一致**；
- 但 `sum_x=4243` 仍有约 7° 横向分量，50cm 后 EKF/odom 的 y 分量 256/259 一致，需用户量实际横向偏移确认。

### 50cm 左移验证（2026-12-31 晚）

```text
用户实测：左移 49cm
TARGET 6.646s；target 359,347 yaw-45；pose 353,345；error 6/2mm eyaw-1°
EKF 494mm（体坐标系 left），odom 522mm
flow: sum_x=+26786，sum_y=-2548；left=+flow_x 正确
```

- 按有效高度 15cm：flow 左移 = 403mm，偏小约 18%；EKF 494mm 接近实际 490mm；
- 体坐标系前向分量：
  - target fwd 8.5mm，EKF fwd **7.9mm**，odom fwd **1.8mm**，flow fwd **12.4mm**；
  - 用户观察实际有 1~2cm 前移；**EKF 测到约 0.8cm（不是 0）**，flow 约 1.2cm 更接近，odom 只测到 0.2cm；
- 结论：左右横向 flow 尺度偏小（约 1.22 倍），需要独立的 `LEFT_SCALE`（类似 ArduPilot 的 FLOW_FX/FYSCALER）；
  前向漂移 EKF 有测量但被 odom 拉低，可提高 flow 权重/降低 odom 权重或切到 6 状态速度 EKF 再测。

### 50cm 完整对照（2026-12-31 晚）

| 配置 | 实际 | EKF | odom |
|---|---:|---:|---:|
| flow 开，scale=2.0 | 650mm | 496mm | 656mm |
| flow 关（odom-only） | **500mm** | **493mm** | **493mm** |
| flow 开，scale=4.6 | **600mm** | 494mm | 594mm |

- 用户确认：第一次（odom-only）实际 **50cm**，第二次（scale=4.6）实际 **60cm**；
- 两次 flow 开都使 EKF 停在约 495mm，而 odom 与实际接近（656/650、594/600）；
- 说明 flow 在 50cm 运动中的累计位移仍明显偏小（约 15~25%），**不是符号/轴向问题**（方向已对）；
- 目前结论：**control 用 odom-only**；flow 仅监视。下一步要在 flow-on 运行中同步记录
  flow raw 与 odom/实际，分析是 flow 丢帧/时序、速度相关尺度变化还是地面纹理/光照影响；
  在未查清前不再改 scale 或启用 flow 融合。

## 1m/s 高速欠计与“原始累计 vs EKF 消费”诊断（2027-01-01）

### 已知现象

- 2026-12-31 21:58 `sprint_1m_tuned`（flow 融合开）：目标 1m，**实际 1.25m**、
  odom 1.241m、EKF 仅 **1.007m**，即 flow 把 EKF 向下拉了约 20%；控制为追到 EKF 的
  1.0m 目标而多走了约 25cm。
- 这不是“融合开关”本身能解释的：必须确认缺口在 flow 传感器原始输出、EKF 消费时序，
  还是高度/尺度标定，不能继续盲调 scale。

### 新增诊断（已编译，未实车）

- `Board_Flow` 对每个 **valid** 帧累计：`valid_frames`、`sum_x`、`sum_y`、
  `max|x|`、`max|y|`、`sum_timespan_us`；`flow status` 打印，`flow reset` 清零。
  这些统计**不随 EKF 融合开关变化**，也不改 `frames` 计数。
- `Board_Localization` 在 EKF 任务侧累计：`flow calc: frames/skipped/time/sum_fwd/sum_left`
  （`ekf status` 打印）；同样**不管 `BOARD_FLOW_FUSION` 是否打开**都统计。
  `skipped` 是两次读取之间跳过的 valid 帧数（>1 帧/拍），`sum_fwd/sum_left` 是
  EKF 实际用于位置更新的体坐标累计位移（mm）。
- `flow status` 的 `flow raw dist` 用 `sum_x/sum_y`、平均 timespan、当前
  `HEIGHT/SCALE` 估算原始总位移，仅作诊断；逐帧用 `flow_dt` 更准。
- 诊断版本构建：`text 162184 / data 41492 / bss 66376`；`Test/control_trace`
  localization 主机测试 PASS（含 flow 丢帧诊断断言）。

### 下次清场测试步骤（先不要改 FUSION）

1. `flow reset`，`ekf start`，记录 `flow status` / `ekf status` 基线；
2. 保持 `BOARD_FLOW_FUSION=0`，`control move 1000 0 30000`；
3. 停下后 `flow status`、`ekf status`、`can`，并量实际距离；
4. 比较 `flow raw dist`、`flow calc sum_fwd`、odom、实际：
   - raw 距离也小 → 传感器原始值/高度/饱和/scale 问题（先看 `max|x|/max|y|` 是否顶到
     模块上限；有效高度 0.15m 时 1m/s≈6.7rad/s，PMW3901 常见角速度上限约 7.4rad/s）；
   - raw 对、EKF sum 小 → 拍间丢帧/时序（做 Phase 2：消费所有新帧 + 时间对齐）；
   - 两者都对但仍与 odom 不一致 → 再考虑 6 状态速度 EKF / 自适应权重。

> 注意：`max|flow_x|/max|flow_y|` 只是每帧最大幅值，**不能单独证明饱和**；
> 需结合该速度下的理论角速度与原始累计是否与位移线性。

