# 定位：四轮里程计 + HWT101 EKF（2026-12-27）

当前阶段只融合 **Emm42 四轮速度/位置 + HWT101 yaw/omega**；LC307 光流尚未接入。
机器未连接，所以**只有主机仿真结果，没有实车数据**；实车标定步骤见第 5 节。

## 1. 已配置参数

用户给定（2026-12-27）：

| 参数 | 值 | 宏 |
| --- | --- | --- |
| 车宽（按左右轮心距） | 20.912 cm | `BOARD_TRACK_WIDTH_M=0.20912` |
| 车长（按前后轮心距） | 12.14 cm | `BOARD_WHEELBASE_M=0.1214` |
| 麦轮直径 | 7.7 cm | `BOARD_WHEEL_DIAMETER_M=0.077` |
| 减速比 | 5.18:1 | `BOARD_GEAR_RATIO=5.18` |
| 编码器 | 65536 counts/电机圈 | `BOARD_ENCODER_COUNTS_PER_REV=65536` |
| 电机 ID | 左前 1、右前 2、右后 3、左后 4 | `BOARD_MOTOR_ID_*` |
| 麦轮布局 | X 型（对角同手性） | `mecanum_ekf` 标准 X 公式 |

> 注意：`车宽/车长` 按**轮心距**理解；如果量的是车体外廓，轮心距会小一些，需要实测后改
> `Board_Config.h`。轮径也建议用“推车一圈 / 编码器计数”反推**有效滚动半径**。

## 2. 任务与数据流

`BSP/Src/Board_Localization.c` 创建 `ekf` 任务（prio 4、1024 字栈、100 Hz）：

1. 周期开始发 4 电机位置查询 `0x36`；每 10 拍（约 10 Hz）再发 4 条电流 `0x27`；
   不再每拍查 `0x35` 速度，避免 100Hz 下 12 帧/拍把 CAN 压出 error passive；
2. 等位置 fresh（最多约 5 ms；失败后 1 s 重试，避免无电机时每周期卡在 CAN 发送超时里）；
   无电机时仍按 100 Hz 跑陀螺仪预测；
3. 位置差 → 轮端位移 → **纯里程计** `mecanum_odom_step()`（用于对比/诊断）；
4. 轮端位移 / **实际位置采样间隔**（不是固定 10ms；CAN 丢帧时跨越多拍）→ 轮端线速度 →
   车体 `[vx,vy,omega]` → EKF 轮速更新；间隔 >100 ms 时跳过轮速更新，只保留预测/陀螺仪；
5. HWT101 `yaw/omega` → EKF 陀螺仪更新；
6. 发布 `Board_Localization_Snapshot_t`（互斥量整块拷贝）；Shell `ekf status` 查看。

2026-12-27 实车已测（四轮 80 rpm、每段 1.2 s，`ekf start`/`ekf reset`，轮序 FL1/FR2/RR3/RL4）：

| 动作 | 原始电机命令 | EKF 车体系位移（前/侧） | 纯里程计（前/侧） | EKF yaw 变化 | missed |
| --- | --- | --- | --- | --- | --- |
| 前进 | `1+ 2- 3- 4+` | +0.117 m / +0.008 m | +0.115 m / -0.004 m | +1.2° | 0 |
| 后退 | `1- 2+ 3+ 4-` | -0.114 m / +0.013 m | -0.114 m / +0.002 m | -2.0° | 0 |
| 左移 | `1- 2- 3+ 4+` | +0.006 m / +0.115 m | -0.013 m / +0.114 m | -4.1° | 100 |
| 右移 | `1+ 2+ 3- 4-` | +0.013 m / -0.114 m | -0.007 m / -0.115 m | +1.1° | 0 |

EKF 与纯里程计位移相差约 1 cm 级；CAN 最终 `TEC=0~8`、`BOARD_EKF_AUTO_START=0` 默认关闭。
表中“前/侧”已按当时 yaw 旋转到车体系；世界系坐标会随 yaw 旋转（yaw≈110° 时前进表现为
世界 x 负、y 正）。

`ekf` 任务与 Shell 的 `motor` 命令**共用** `Board_Motor` 里的 4 个电机对象；因此：

- 台架命令（`bench motor`、`motor speed` 等）前先 `ekf stop`，测完 `ekf start`；
- 否则 EKF 的周期查询会和台架命令抢应答/fresh 标志。

## 3. 状态与融合

- 状态：`[x, y, yaw, vx, vy, omega]`；
- 轮速测量：`[vx,vy,omega]`（来自四轮速度正运动学）；
- 陀螺仪测量：`omega` 和 `yaw`（yaw 做 ±π 包裹）；
- 预测：`x/y` 用车体速度旋转到世界系，`yaw` 积分 `omega`；速度/角速度随机游走；
- 细节、公式、噪声参数和仿真结果见 [Model/KF/README.md](../Model/KF/README.md)。

主机仿真（35 s，含 1% 左右轮打滑、轮速/陀螺噪声和 yaw 跨 ±π）：

```text
纯里程计   pos RMS 0.3539 m   yaw RMS 11.80 deg
纯陀螺 yaw yaw RMS 0.56 deg
EKF        pos RMS 0.0132 m   yaw RMS 0.14 deg   v RMS 0.011 m/s
```

这是仿真，不代表实车 cm 级；实车要标定轮径、轮心距、轮向和陀螺仪方向。

## 4. Shell 命令

| 命令 | 作用 |
| --- | --- |
| `ekf status` | EKF 位姿/速度、纯里程计、陀螺仪 yaw/omega、四轮速度/电流/位置、更新/丢拍计数 |
| `ekf reset` | 下一周期把 EKF/里程计 yaw 对齐当前 HWT101 yaw，位置清零 |
| `ekf stop` | 暂停 EKF 的 CAN 查询（台架电机测试前用） |
| `ekf start` | 恢复 EKF 查询并自动 reset（默认关闭，接好电机后执行） |

`ekf` 上电默认 **stop/不查询**（`BOARD_EKF_AUTO_START=0`）：实测没有电机应答时自动运行会
让 `ekf` 任务占约 **60% CPU**（CAN 发送超时），所以接好 4 个电机并确认 CAN 正常后再
`ekf start`；断电重启后需要重新 start。如果只想做 `bench motor`，保持 stop 即可。

## 5. 实车标定顺序（机器接上后）

1. **单轮方向**：架空，`ekf stop`；`bench motor 1 60 1000`、2/3/4 分别点动，确认每个轮子
   “正转 = 向前”。不对就把 `BOARD_WHEEL_SIGN_*` 对应值改 `-1.0f`。
   **2026-12-27 用户确认**：前进时所有轮方向为正；FL=ID1 正、FR=ID2 负、RR=ID3 负、
   RL=ID4 正，与当前配置 `BOARD_WHEEL_SIGN_FL/FR/RR/RL = +1/-1/-1/+1` 一致。注意 Shell
   `motor speed` 是原始电机方向：前进时 `FL1+ / FR2- / RR3- / RL4+`；后续运动控制需统一乘符号。
2. **X 型手性**：确认左前/右后同型号、右前/左后同型号（见 `AGENTS.md`）。若实际是 O 型，
   应按 O 型改 `mecanum_forward/inverse` 的符号，不能只改电机方向。
3. **陀螺仪方向**：手动把车逆时针转 90°；`ekf status` 的 `gyro yaw` 应增加约 +90°；
   若减小，`BOARD_IMU_YAW_SIGN` 改 `-1.0f`，omega 同步改 `BOARD_IMU_OMEGA_SIGN`。
   **2026-12-27 实测修正**：raw 四轮 `+40`（物理左前/右后反向 = 车体顺时针）时 HWT101
   yaw 增大（+16°），即 HWT101 的 yaw 正方向与 LQR 约定的 CCW 相反；若不取反，LQR 的正
   yaw 误差会命令负 omega → raw 四轮 + → yaw 继续增大而发散。当前
   `BOARD_IMU_YAW_SIGN = BOARD_IMU_OMEGA_SIGN = -1.0f`，`ekf status` 的 yaw 已按
   **CCW 为正**；LQR 0.1m/0.3m 直行/横移闭环验通过。
4. **里程计方向/尺度**：直推 1 m、横推 1 m、原地转 90°/360°，对比 `ekf status` 的 `odom`
   与 `ekf`；修正轮径（`BOARD_WHEEL_DIAMETER_M`）和轮心距（`BOARD_WHEELBASE_M`/`BOARD_TRACK_WIDTH_M`）。
5. **打滑/地毯**：先记录 `ekf status` 的 `missed`、四轮电流和轮速；当前电流只做快照，
   后续可按“高电流+轮速低/左右不一致”放大轮速 R 或触发打滑门控。
6. **光流接入（后续）**：LC307 接好并标定高度/方向后，增加 `[vx,vy]` 光流测量；仍保留
   陀螺仪 yaw/omega 和轮速；地毯段用光流/quality 自适应 R。

## 6. 代码位置

- `Model/KF/inc/mecanum_ekf.h`、`Model/KF/src/mecanum_ekf.c`：纯算法库；
- `Model/KF/test/test_mecanum_ekf.c`：主机仿真；
- `BSP/Inc/Board_Localization.h`、`BSP/Src/Board_Localization.c`：100 Hz 任务；
- `BSP/Inc/Board_Motor.h`、`BSP/Src/Board_Motor.c`：4 电机共享实例；
- `BSP/Src/Board_ShellEkf.c`：`ekf` 命令；
- `Board_Config.h`：几何/减速比/方向宏。
