# Model/KF — 麦轮里程计 + HWT101 EKF

纯 C99、无 HAL/FreeRTOS 依赖，可在主机上单独仿真；Mangguo 固件由
[BSP/Src/Board_Localization.c](../../BSP/Src/Board_Localization.c) 调用。

## 1. 坐标系与轮序

- 车体：`x` 向前、`y` 向左、`yaw` 逆时针为正；单位 m、rad、rad/s。
- 轮序（数组下标固定）：**FL, FR, RL, RR**。
- 麦轮按 **X 型**：对角 FL/RR 同一种手性，FR/RL 为另一种手性；同侧前后手性不同；
  电机正转 = 该轮向前滚动。
- 实车 ID 映射见 `Board_Config.h`：`FL=1, FR=2, RR=3, RL=4`。
- 2026-12-27 实车测得右侧 FR/RR 电机正转与左侧相反，`BOARD_WHEEL_SIGN_FR/RR` 已设 -1；
  若实车某个轮方向相反或 HWT101 方向相反，**在应用层用 `BOARD_WHEEL_SIGN_*` /
  `BOARD_IMU_*_SIGN` 标定**，不要改库里的标准 X 公式。

## 2. 运动学

`K = track/2 + wheelbase/2`，轮线速度（m/s）→ 车体：

```text
vx = (FL + FR + RL + RR) / 4
vy = (-FL + FR + RL - RR) / 4
w  = (-FL + FR - RL + RR) / (4K)
```

车体 → 四轮（逆运动学，仿真/控制用）：

```text
FL = vx - vy - K*w
FR = vx + vy + K*w
RL = vx + vy - K*w
RR = vx - vy + K*w
```

轮端换算（5.18:1 减速器）：

```text
v_wheel = (motor_rpm / 5.18) * 2πR / 60
Δs_wheel = (Δposition / (65536 * 5.18)) * 2πR
```

`mecanum_odom_step()` 用中点 yaw 把一轮轮端位移积分成里程计位姿，yaw 包裹到 ±π。

## 3. EKF

状态 6 维：

```text
[x, y, yaw, vx, vy, omega]
```

预测（`dt` 为实际周期，固件 100 Hz）：

```text
x'   = x + (vx*cos(yaw) - vy*sin(yaw))*dt
y'   = y + (vx*sin(yaw) + vy*cos(yaw))*dt
yaw' = wrap(yaw + omega*dt)
vx、vy、omega 随机游走
```

测量（逐标量更新，`R` 为对角阵）：

- **轮速更新**：由四轮 `0x35` 转速换算 `[vx_w, vy_w, omega_w]`；
- **陀螺仪更新**：HWT101 的 `omega` 与 `yaw`；yaw 新息做 ±π 包裹；
- 不使用陀螺仪 omega 当控制输入，而是当测量；轮速 omega 与陀螺仪 omega 同时约束
  `omega`，yaw 由陀螺仪 yaw 校正；轮速 vx/vy 约束车体速度。
- 轮速来自 `emm42_motor_query_speed`（0x35）；里程计来自 `0x36` 位置差。电流 `0x27`
  只发布到快照，暂不进入 EKF。

默认参数在 `mecanum_ekf_init()`：`q_pos=1e-4`、`q_yaw=1e-4`、`q_v=0.5`、
`q_omega=0.2`；`r_wheel_v=0.05²`、`r_wheel_omega=0.10²`、
`r_gyro_omega=0.02²`、`r_gyro_yaw=0.02²`。上地毯/打滑后需要按实测调整轮速 R。

## 4. 主机仿真测试

`test/test_mecanum_ekf.c` 生成 35 s 的 X 型麦轮轨迹（直行/横移/原地转/曲线/倒车，
yaw 跨 ±π），带：

- 轮速噪声 0.025 m/s；
- 左侧两轮 1% 打滑（同时作用于位置计数和轮速回传，模拟左右不一致；陀螺仪用来纠偏）；
- 陀螺仪 omega 偏置 0.008 rad/s + 噪声 0.015 rad/s，yaw 噪声 0.010 rad；
- 65536 计数编码器量化；位置差积分进纯里程计；轮速用于 EKF。

运行（Windows 用 MSYS2 gcc 或 CLion 自带 gcc）：

```bat
gcc -O2 -Wall -Wextra -IModel\KF\inc ^
    Model\KF\test\test_mecanum_ekf.c Model\KF\src\mecanum_ekf.c -lm -o test_ekf.exe
test_ekf.exe
```

2026-12-27 结果（35 s）：

```text
odom   pos=0.3539 m  yaw=0.2059 rad (11.80 deg)
gyro   yaw=0.0098 rad (0.56 deg)
ekf    pos=0.0132 m  yaw=0.0025 rad (0.14 deg)  v=0.011 m/s
final  true=(6.331,5.154,-59.2deg) odom=(5.391,5.876,-45.9deg)
       ekf=(6.328,5.172,-59.1deg)
```

仿真中 EKF 把“纯里程计 yaw 漂移”拉回陀螺仪水平；位置 RMS 从 0.35 m 降到 0.011 m。
**这是仿真，不是实车精度**；实车受轮径/轮心距/电机方向/陀螺仪安装影响，必须按
`Docs/Localization.md` 标定后再评估。

## 5. 文件

- `inc/mecanum_ekf.h`：参数、运动学、里程计、EKF API；
- `src/mecanum_ekf.c`：实现；
- `test/test_mecanum_ekf.c`：主机仿真与阈值测试。
