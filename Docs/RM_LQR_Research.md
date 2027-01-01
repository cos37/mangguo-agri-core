# RoboMaster 开源中的 LQR 与麦轮底盘

日期：2027-01-01
目的：回答“RM 怎么把 LQR 用到麦克纳姆轮底盘上”，并判断本车 LQR 调参方向。

## 结论

1. **RM 官方 `rm-controls` 的标准麦轮/全向底盘不是 LQR，而是 PID**：
   轮速内环 PID + 底盘逆运动学 + 速度/跟随 PID + 加速度斜坡 + 功率限制。
2. **LQR 在 RM 开源里主要出现在“平衡/轮腿”**：
   - `rm_chassis_controllers/src/balance.cpp`：10 状态、4 输入的平衡 LQR；
   - `wheel_leg_chassis_public`：6 状态轮腿 LQR，K 随腿长做增益调度。
3. **“麦轮必须用 LQR 才高级”是一个误解**。麦轮是稳定、全向、速度层近似解耦的系统；
   LQR 的收益主要来自强耦合/不稳定对象（平衡、轮腿、云台）。麦轮用 PID 足够，
   LQR 反而会把模型误差、估计噪声、饱和/打滑放大。
4. **本车当前 LQR 的问题不是“K 没调好”这么简单**：50Hz、4 状态、固定 K、
   EKF 速度噪声、无功率限制、无加速度前馈、无增益调度，和 RM 用 LQR 的前提差得远。
   继续手调 4 个 K 很容易在“横向小”和“yaw 稳”之间来回换，v1→v3 已经验证了这一点。

## 证据

### 1. 官方 `rm_chassis_controllers`：麦轮是 PID

仓库：<https://github.com/rm-controls/rm_controllers>

- `rm_chassis_controllers/README.md` 原文：
  > The control algorithm involved in the chassis controller is PID algorithm.
- `test/mecanum.yaml` 的控制器类型是 `rm_chassis_controllers/OmniController`，
  每个轮子配置 `pid: { p: 0.8, i: 0, d: 0.0, ... }`，跟随云台用 `pid_follow: { p: 5, i: 0, d: 0.8 }`。
- `src/omni.cpp` 的 `moveJoint()`：
  ```cpp
  Eigen::Vector3d vel_chassis;
  vel_chassis << vel_cmd_.z, vel_cmd_.x, vel_cmd_.y;
  Eigen::VectorXd vel_joints = chassis2joints_ * vel_chassis;
  joints_[i]->setCommand(vel_joints(i));
  ```
  轮子执行器是 `effort_controllers::JointVelocityController`（速度 PID），没有 LQR。
- `src/chassis_base.cpp` 里还有 `RampFilter`（加速度斜坡）、`powerLimit()`（功率限制），
  以及 `pid_follow_` 做云台跟随；这些都是工程鲁棒性设计，不是 LQR。

链接：
- <https://github.com/rm-controls/rm_controllers/blob/main/rm_chassis_controllers/README.md>
- <https://github.com/rm-controls/rm_controllers/blob/main/rm_chassis_controllers/test/mecanum.yaml>
- <https://github.com/rm-controls/rm_controllers/blob/main/rm_chassis_controllers/src/omni.cpp>
- <https://github.com/rm-controls/rm_controllers/blob/main/rm_chassis_controllers/src/chassis_base.cpp>

### 2. LQR 在 RM 的用途：平衡/轮腿

- `rm_common/include/rm_common/lqr.h`：通用 LQR 库，用 Riccati/特征分解求 K。
  <https://github.com/rm-controls/rm_control/blob/main/rm_common/include/rm_common/lqr.h>
- `rm_chassis_controllers/src/balance.cpp`：`BalanceController` 使用 `Lqr<double>`；
  状态是 10 维 `[x, yaw, pitch, block_L, block_R, x_dot, yaw_rate, pitch_rate, block_L_rate, block_R_rate]`，
  输入是 4 个（两轮力矩 + 两个动量块），`u = k_ * (-x)`；
  `test/balance.yaml` 给出 `q: [0.5,0.5,40,51,51,10,0.2,0.1,1,1]`、`r: [0.5,0.5,0.002,0.002]`。
  <https://github.com/rm-controls/rm_controllers/blob/main/rm_chassis_controllers/src/balance.cpp>
  <https://github.com/rm-controls/rm_controllers/blob/main/rm_chassis_controllers/test/balance.yaml>
- `ysp-021228/wheel_leg_chassis_public`：轮腿 6 状态 LQR，
  `init_wheel_K_L[6]` 等增益按腿长 `L0` 做多项式拟合/增益调度（`chassis_K_matrix_fitting`）。
  <https://github.com/ysp-021228/wheel_leg_chassis_public>

### 3. 其他 RM 队伍麦轮：也是轮速 PID

- `HNUYueLuRM/basic_framework`：`application/chassis/chassis.c` 是轮速 PID；
  云台跟随用 `wz = -1.5 * offset_angle * abs(offset_angle)`，没有 LQR。
  <https://github.com/HNUYueLuRM/basic_framework>
- `MAGMADIMSUM-RTX/RM-BUPT-INFANTRY-2025-CHASSIS`：`chassis_task.c` 里是 M3508 轮速 PID
  （`M3508_SPEED_P/I/D`），没有 LQR。
  <https://github.com/MAGMADIMSUM-RTX/RM-BUPT-INFANTRY-2025-CHASSIS>

> 说明：不能排除有队伍在麦轮上用“LQR 只控 yaw/速度环”的混合方案且未开源；
> 但在 RM 官方和这批公开队伍代码里，麦轮主控是 PID，LQR 主要给平衡/轮腿。

## 为什么麦轮不常用全状态 LQR

- 麦轮 3 自由度（vx/vy/omega）在速度层近似解耦，稳定、可控，PID 足够；
- LQR 需要准确模型（质量/惯量/摩擦/延迟/打滑）；麦轮 1m/s 时轮滑、负载变化、饱和明显；
- LQR 需要可信的状态 `[vx,vy,omega]`；本车 EKF 速度在 CAN 丢拍时噪声大；
- RM 底盘还要处理功率限制、裁判系统、云台跟随、加速度斜坡；这些 LQR 不包办；
- LQR 的收益在强耦合/不稳定对象更明显（平衡、轮腿），麦轮不是。

## 对本车的启示

当前 4 状态 LQR（`[vx,vy,yaw,omega]` + 外环位置 P + 前馈）：
- v1（高 yaw 增益）：`max|lat|=23mm`，但 TARGET 不进（yaw 13.5s 不收敛）；
- v2（低 yaw + LPF/slew）：TARGET 3.31s，但 `max|lat|=77mm`；
- v3（恢复高 yaw + LPF/slew）：TARGET 7.57s，`max|eyaw|=21°`；
- 说明当前 LQR 的 **K、滤波、模型、状态** 没有同时匹配，继续盲调会一直互相打架。

建议按优先级：
1. **短期最稳**：x/y 用 PD+FF，yaw 单独用 2 状态 LQR（或先保持 PD），
   这是 RM 常用的“速度环 PID + yaw 跟随”思路的 LQR 版；
2. **若坚持 4 状态 LQR**：按 RM 的做法补
   - 全状态 `[x,y,yaw,vx,vy,omega]` + 参考轨迹/加速度前馈；
   - 重新辨识 1m/s 下的 `tau_v/tau_w`、延迟、饱和/打滑；
   - 重新用 Q/R 算 K，而不是手改 K；
   - 加入增益调度（速度/负载）、功率/轮速限幅；
   - 速度估计滤波，避免 EKF 丢拍时 LQR 输出抖；
3. **不要**再把 LPF/slew 硬塞进 LQR 反馈路径；v3 已证明低通相位滞后会把 yaw 放大。

## 参考

- rm-controls: <https://github.com/rm-controls/rm_control>
- rm_controllers: <https://github.com/rm-controls/rm_controllers>
- HNU YueLu: <https://github.com/HNUYueLuRM/basic_framework>
- BUPT infantry: <https://github.com/MAGMADIMSUM-RTX/RM-BUPT-INFANTRY-2025-CHASSIS>
- wheel-leg LQR: <https://github.com/ysp-021228/wheel_leg_chassis_public>
- RM2024 leg-wheel: <https://github.com/JerryGong0911/RM2024_Reborn_LegWheel_Chassis>
