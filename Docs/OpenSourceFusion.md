# 开源光流 + 轮式里程计融合调研与改造方案

日期：2026-12-31（Asia/Shanghai）

## 1. 结论摘要

调研 ArduPilot Rover/EKF3、PX4 EKF2 和 ROS `robot_localization` 后，得到一个很明确的结论：

> **开源方案不是“odom 只做预测、flow 做唯一位置观测”，而是把 odom 和 flow 都作为速度观测送进带速度状态的 EKF，再配合标定、观测门限、时间对齐和偏置/尺度处理。**

另外发现一个很可能的硬件根因：

> **当前光流离地高度 6.164cm，低于 PMW3901 的 80mm 最低工作距离。** PX4 文档明确写 PMW3901“adapted to work between **80 mm and infinity**”；LC307 属于同类光流模块，当前安装高度很可能导致光流跟踪幅值偏小/不稳定，进而使 50cm 时 flow 积分偏小。

## 2. 开源实现怎么用两路数据

### 2.1 ArduPilot Rover：轮式编码器是“速度源”

ArduPilot Rover 的 EKF3 配置轮式编码器时：

- `EK3_SRC1_VELXY = 7`（WheelEncoder）——编码器作为**水平速度**观测源；
- `EK3_SRC1_POSXY = 0`（None）——不把编码器当绝对位置观测；
- 位置由 EKF 的速度状态积分得到。

也就是说，ArduPilot 把轮式编码器当作**车体速度测量**，不是只当预测输入。

参考：[ArduPilot Rover — Wheel Encoders](https://ardupilot.org/rover/docs/wheel-encoder.html)

### 2.2 ArduPilot Rover：光流也是“速度源”

光流配置同理：

- `EK3_SRC1_VELXY = 5`（Optical Flow）——光流作为**水平速度**观测；
- `EK3_SRC1_POSXY = 0`——光流不直接作为绝对位置；
- 需要 `FLOW_HGT_OVR`（离地高度）和 `FLOW_FXSCALER / FLOW_FYSCALER`（X/Y 尺度）；
- 支持 `EK3_FLOW_DELAY` 做光流时间延迟补偿；
- 标定流程明确要求测量 `OF.flowX` 与 `OF.bodyX`/`IMU.GyrX` 的关系，再用 `FLOW_FXSCALER/FYSCALER` 修正。

参考：[ArduPilot Rover — Optical Flow Sensor Testing and Setup](https://ardupilot.org/rover/docs/common-optical-flow-sensor-setup.html)

### 2.3 ArduPilot EKF3：状态、门限、延迟与偏置

EKF3 的文档明确说明：

- 状态包含**位置、速度、姿态、陀螺/加速度计偏置**等；
- 所有传感器测量都经过 **innovation（新息）** 计算，并用 `_I_GATE` 做一致性门限；创新过大的测量会被拒绝；
- 使用**延迟时间窗**把不同延迟的传感器数据对齐到同一时间；
- 对光流有最大角速率限制，避免传输损坏或传感器跟不上时的数据被接受；
- 光流更新入口是 `SelectFlowFusion()`；轮式编码器、光流、GPS、气压等都在统一观测框架里。

参考：[ArduPilot — Extended Kalman Filter Navigation Overview and Tuning](https://ardupilot.org/dev/docs/extended-kalman-filter.html)

### 2.4 PX4 EKF2：光流是速度观测，且必须有高度

PX4 文档：

- Optical Flow 使用**朝下的相机 + 朝下的距离传感器**做**速度估计**；
- 光流数据“fused with other velocity data sources”，即在 EKF 中与其他速度源融合；
- 尺度用 `SENS_FLOW_SCALE` 标定（纯旋转时 `integrated_xgyro` 与 `integrated_x` 应一致）；
- 有安装位置偏移参数 `EKF2_OF_POS_X/Y/Z`；
- 光流输出方向：前进 +Y、后退 -Y、右移 -X、左移 +X（与我们的手持标定一致）；
- `PMW3901` 工作距离为 **80 mm ~ infinity**。

参考：
- [PX4 — Optical Flow](https://docs.px4.io/main/en/sensor/optical_flow)
- [PX4 — PMW3901-Based Flow Sensors](https://docs.px4.io/main/en/sensor/pmw3901)

### 2.5 ROS `robot_localization`：多传感器统一状态估计

`robot_localization` 的设计原则是：用**任意数量的传感器**做非线性状态估计，每个传感器按配置贡献 pose/twist 观测，而不是指定某一个传感器永远只做预测。

参考：[ROS Wiki — robot_localization](https://wiki.ros.org/robot_localization)

## 3. 我们当前 EKF 与开源的差距

当前实现（2026-12-31 晚）：

| 项目 | 当前实现 | 开源做法 |
|---|---|---|
| 状态 | 3 状态 `[x, y, yaw]`，无速度状态 | 含速度状态（PX4/ArduPilot EKF3 都有） |
| odom | 仅作为预测增量 `mecanum_pos_ekf_predict()` | 作为速度观测（`EK3_SRC1_VELXY=7`） |
| flow | 绝对位置观测；`x_meas = x_before + flow_delta` | 速度观测（`EK3_SRC1_VELXY=5`） |
| 观测门限 | 无 | innovation gate（`_I_GATE`） |
| 时间对齐 | 每 20ms 取最新一帧；无延迟补偿 | 延迟时间窗 / `EK3_FLOW_DELAY` |
| 尺度 | 一个固定 `BOARD_FLOW_SCALE` | 标定 `FLOW_FXSCALER/FYSCALER` / `SENS_FLOW_SCALE` |
| 偏置 | 无 | EKF 估计陀螺/加速度计/磁力计等偏置 |
| 流帧处理 | 只取最新 flow 帧，可能丢中间帧 | 按时间缓冲测量，延迟对齐 |

对应代码位置：

- 预测只用 odom：`BSP/Src/Board_Localization.c:316`
- flow 只取最新帧：`Board_Localization.c:324-325`
- flow 作为绝对位置观测：`Board_Localization.c:350`
- 3 状态定义：`Model/KF/inc/mecanum_pos_ekf.h:21-28`
- 位置噪声/光流权重：`Model/KF/src/mecanum_pos_ekf.c:26-29`（`q_pos=1e-3`、`r_flow_pos=1e-4`）
- 当前 `BOARD_FLOW_FUSION=0`：`BSP/Inc/Board_Config.h:122`

因此当前“odom + flow”不是两个独立观测的融合：

1. odom 只进入预测，不参与位置/速度修正；
2. flow 是唯一位置观测，且权重很高（R=1e-4）；
3. flow 偏小时，EKF 被 flow 拉小，odom 没有独立观测去纠正；
4. 只取最新 flow 帧，EKF 忙/晚一拍时中间帧会丢失，长距离累计偏小；
5. 没有门限/尺度/高度自适应，flow 异常时会被直接接受。

## 4. 改造方案

### Phase 0：先确认高度（最高优先级）

当前 `BOARD_FLOW_HEIGHT_M=0.06164`，低于 PMW3901 的 80mm 最低工作距离。建议：

1. 临时把光流模块抬高到 **10cm 左右**；
2. 手持/车不动，分别做一次前进 30cm 和右移 19cm 的 `flow test`；
3. 对比 6.16cm 与 10cm 的 `sum_x/sum_y`：
   - 若 10cm 时光流幅值明显更大、前进/横移更一致，说明高度确实是主因；
   - 后续把安装高度改到 ≥10cm，并重新标定 `BOARD_FLOW_SCALE`；
4. 高度固定后，再做一次 50cm 对比。

> 注意：抬高后光流角速度会变小（角速度与高度成反比），但信噪比和跟踪稳定性应更好；scale 需重新标定。

### Phase 1：5 状态速度 EKF（对齐开源结构）

状态：

```text
[x, y, yaw, vx, vy]   // vx/vy 为车体前向/左向速度
```

预测（gyro omega 作为已知输入）：

```text
x   += (vx*cos(yaw) - vy*sin(yaw)) * dt
y   += (vx*sin(yaw) + vy*cos(yaw)) * dt
yaw += omega * dt
vx,vy += 过程噪声（随机游走）
```

观测：

1. **odom 速度观测** `[vx_odom, vy_odom]`，仅当本拍 odom 有效时使用；
2. **flow 速度观测** `[vx_flow, vy_flow]`，仅当 flow valid、年龄合格时使用；
3. **gyro yaw 观测**，继续用于航向；
4. 两个速度观测分别设置 `R_odom`、`R_flow`，并加入 innovation gate；
5. position 由速度积分，不再让单一传感器决定位置。

这样：

- odom 好、flow 差 → EKF 主要跟 odom；
- 轮子打滑、flow 好 → flow 可以修正；
- 两路都有偏差 → 门限/尺度/自适应 R 降低坏观测的影响；
- 这才是“1+1>2”的前提。

### Phase 2：flow 不丢帧 + 时间对齐

- Board_Flow 增加“自上次读取以来的 raw 累加”或短环形缓冲；
- EKF 每拍消费所有新 flow 帧，而不是只取最新一帧；
- 使用 flow `timespan_us` 和 EKF `dt` 对齐；
- 必要时参考 `EK3_FLOW_DELAY` 做固定延迟补偿。

### Phase 3：门限、尺度和权重

- 先按固定高度/固定安装角标定 `BOARD_FLOW_SCALE`；
- flow innovation 超过 3σ → 拒绝该帧（或增大 R）；
- 长时间同号 innovation → 认为 flow 有系统偏置，降权/标记；
- odom 缺轮/电流异常/打滑时增大 `R_odom`；
- 用主机仿真注入 flow 尺度偏差、丢帧、odom 打滑，验证融合不差于单独 odom。

## 5. 下一步

1. 请用户把光流模块临时抬高到 **10cm**，做一次前进/横移手持标定，确认高度影响；
2. 同步编写 5 状态速度 EKF 的主机仿真（对比 odom-only / flow-only / fused）；
3. 仿真通过后再改固件、保持 `BOARD_FLOW_FUSION=0` 直到实车验证；
4. 30cm → 50cm → 1.5m 逐级验证。

当前车停、EKF 停、control IDLE、CAN TEC0，未发任何运动命令。

## 6. 主机仿真结果（6 状态速度 EKF）

已把旧 6 状态 EKF（`Model/KF/src/mecanum_ekf.c`）扩展为支持**光流速度观测**：

- `mecanum_ekf_update_flow()`：对车体 `vx/vy` 做观测，带 3σ innovation gate；
- `r_flow_v=0.10²`、`flow_gate=3.0`；
- 仿真 `v=0.30m/s`、500 步（10s）、40 次平均，注入不同的 odom/flow 偏差。

结果（最终 x 误差，负值=偏小）：

| 场景 | odom-only | flow-only | fused | flow 拒绝数 |
|---|---:|---:|---:|---:|
| 两路都好 | -4.0mm | -0.6mm | -3.1mm | 0 |
| flow 偏小 20% | -4.0mm | -600.3mm | -123.1mm | 0 |
| odom 偏小 20%（打滑） | -603.8mm | -0.6mm | -483.0mm | 0 |
| flow 偏小 50% | -4.0mm | -1499.9mm | -302.9mm | 0 |

解读：

1. **两路都好时**，fused 比 odom-only 好（-3.1 vs -4.0mm），速度融合结构有效；
2. **flow 有 20% 系统偏小时**，3σ gate 不会拒绝（20% 不是“野值”），fused 仍会被拉小 123mm/3m；**flow 尺度必须先标定**；
3. **odom 打滑 20%、flow 好时**，fused 比 odom-only 好，但当前 `r_wheel_v=0.05²` 权重仍偏大，提升有限；需要自适应 R/打滑检测；
4. **flow 偏小 50%** 时 fused 明显变差，说明坏 flow 必须降权/隔离；
5. 小车只有 HWT101 单轴陀螺，**没有加速度计**；ArduPilot/PX4 能用 IMU 加速度预测速度、识别轮子打滑/flow 异常，我们目前缺少这个独立参考。因此更依赖：**正确的安装高度、标定好的 flow scale、合理的 R 和门限**。

结论：**6 状态速度 EKF 值得做，但不能替代 height/scale 标定**。先解决 6.164cm 低于 PMW3901 80mm 下限的问题，再谈 1+1>2。
