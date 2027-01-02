# AGENTS.md — Mangguo AgriCore 长任务上下文

> **给后续 AI 会话：开始任何工作前先读完本文件。** 本文件是本项目的跨会话唯一事实来源，
> 记录用户需求、当前进度、已确认事实和待确认事项。每次推进后必须更新「当前进度」「下一步」
> 和「变更日志」；聊天里的结论不要只留在聊天里。标为「草稿/待确认」的内容不是已批准设计。

- 最后更新：2027-01-02（Asia/Shanghai）
- 工作区：`D:\micor_process_prj\mangguo\CoreBoard\Mangguo`
- Git 分支：`main`，跟踪 `origin/main`
- 角色：用户是项目负责人；K230 视觉部分由另一位队友负责，后续需要产出对接文件

## 1. 项目概况

**芒果农芯 Mangguo AgriCore**：STM32F407VET6 智慧农装控制主板固件，参加
「第十二届国际大学生智能农业装备创新大赛」B 类「芒果疏果机器人竞技」。当前固件 v0.1.0，
处于 bring-up 阶段，主控已集成 FreeRTOS + LVGL + SDIO/FatFs + LetterShell +
Emm42 步进驱动 + HWT101 实时接入 + LC307 光流驱动/接入 + 100 Hz 麦轮里程计/陀螺仪 EKF。

- 入口文档：[README.md](README.md)、[BSP/README.md](BSP/README.md)、[Drivers/README.md](Drivers/README.md)、**[上层底盘接口](Docs/Chassis_API.md)**、**[2026-12-29 最新交接摘要](Docs/Handoff_2026-12-29.md)**
- 硬件/软件结构、任务划分见上述 README；修改代码前务必读 [BSP/README.md](BSP/README.md) 的
  「CubeMX 重新生成后的检查清单」。

## 2. 用户定义的长期目标（三个阶段）

### 阶段 1：低 CPU 占用的 microSD 日志 + LVGL 显示

- 在 microSD 上用 **双 DMA + FatFs** 实现日志读写。
- 日志读写的 CPU 占用要**低于串口传输**。
- LVGL 屏幕要求显示**数据**和 **logo**。

### 阶段 2：定位与运动控制

- 定位：**麦克纳姆轮轮式里程计 + 单光流计 + HWT101 陀螺仪** 做 EKF 融合，
  目标精度 **cm 级**；**上地毯（软路面）不能丢失定位**。
- 控制：**LQR** 控制车体速度 `vx`、`vy`、`w`（角速度）和航向角 `yaw`；
  **速度较高时仍要保持精度和控制能力**。

### 阶段 3：梳果执行与预测

- 梳果结构类似**割草机线绳**（打草绳）结构：伸出机械臂，电机带动绳子旋转把果实梳下来
  （比赛只要求把芒果取下来）。
- 实现**预测式梳果流程**：小车梳果时**不停车**，需要利用 **K230 提前预测伸臂时间**。
- K230 由另一位队友负责，届时需要和对方写**对接文件**。
- 必须**避免取到黄色果实**。

## 3. 比赛规则硬约束

来源：[附件6：B类“芒果疏果机器人竞技”比赛及评审规则.docx](附件6：B类“芒果疏果机器人竞技”比赛及评审规则.docx)
（2026-09-10 发布）。

- 场地 460 cm × 300 cm，6 条田垄（1 条长 180 cm，其余长 220 cm；垄宽 30 cm、高 12 cm），
  垄间/垄侧通道宽 40 cm；四周 12 cm 围栏，只有一个 40 cm 出入口；场外 40 cm × 100 cm 启动区。
- 作业模式：垄间模式要遍历所有 7 条垄沟；跨垄模式作业幅宽只允许跨一个垄背、
  要遍历所有 6 个垄背。
- 现场随机抽两条垄沟铺 40 cm × 300 cm 卡其色地毯（厚约 5.5 mm），模拟松软路面。
- 每垄 2 棵 PETG 果树（高 410 mm），共 12 棵。芒果用磁铁吸在树枝上。
- 芒果分绿色、黄色；**绿色芒果和小芒果是必须疏掉的**（各 10 分/颗），
  黄色芒果**误疏扣 20 分/颗**，无效作业不得分不扣分。
- 专本组：10 绿 + 24 黄；硕博组：12 绿（含 5 个黄色小果）+ 31 黄。
- 损伤/损坏芒果 20 分/颗；损坏 3 颗及以上芒果或 1 棵及以上果树直接取消成绩。
- 限时 5 分钟（含违章加时），从跨起跑线开始计时，到所有部位离开场地止；必须驶出场地并
  自主停在启动区内。每队两次机会取最好成绩。全程自主，禁止遥控/电脑控制。
- 超围栏边界或触碰围栏、垄侧算违章（10 秒/次，连续刮擦按 20 秒）；触碰垄背不加时。
- 防抢跑：起跑命令前越线警告，抢跑两次判负。
- 其他：光照/噪声/电磁干扰需能承受；机器人任何部位不能超出围栏。

## 4. 当前进度（2026-12-30）

> **2027-01-02 21:3x：底盘上层接口封装 Board_Chassis（已编译，测试通过；未烧录）**：
> - 用户要求把 EKF + PD+前馈控制封装成上层接口，专注下层控制，并上传 GitHub。
> - 新增 [BSP/Inc/Board_Chassis.h](BSP/Inc/Board_Chassis.h) / [BSP/Src/Board_Chassis.c](BSP/Src/Board_Chassis.c)：
>   - 上层只包含 `Board_Chassis.h`；接口覆盖 `Init`、`Enable/DisableLocalization`、`ResetPose`、`IsReady`、
>     `GetPose`、`GetStatus`、`Move`、`MoveTo`（世界系绝对点、保持 yaw）、`TurnTo/TurnBy`、`Hold`、
>     `SetVelocity`、`UpdateTarget/UpdateVelocity`、`IsBusy`、`Stop`。
>   - 结果码和状态机（IDLE/RUNNING/DONE/STOPPED/FAILED、reason）对上层公开，底层 `reason` 做映射；
>     `GetStatus` 附带位姿、误差、控制输出、ready、定位状态。接口无运行期 malloc；运动命令非阻塞。
>   - 新命令沿用下层“先停旧命令→预检→启动”的语义；失败时保持停车。上层约定单任务串行发运动命令，
>     Get* 可在其他任务读；调试 Shell 与上层运动互斥。文档见 [Docs/Chassis_API.md](Docs/Chassis_API.md)。
> - 下层新增 `Board_Control_StartYawTarget()`（原地绝对 yaw、auto_stop=1、yaw_only=1，供 `TurnTo/TurnBy`）；
>   `Board_Control_StartYaw()` 的持续调参语义不变。
> - `App_Init` 现在只调用 `Board_Chassis_Init()`（内部先 `Board_Localization_Init` 再 `Board_Control_Init`），
>   避免上层直接依赖两个下层模块。
> - 新增 `Test/chassis_api`（mock 下层）覆盖生命周期、位姿/状态映射、MoveTo 坐标变换、yaw 回绕、错误码；
>   结果 PASS。`Test/shape_path` PASS；`Test/control_trace` 的 localization PASS；`test_control` 仍因旧 `ms==20`
>   假设失败（非本轮）。固件构建无 warning：`text 169616 / data 41496 / bss 68232`。
> - **未烧录**；板上仍是 `3b6220d` 且上次诊断 CAN1 bus-off。
> - 已提交 `df45c0f` 并 **推送 origin/main**（GitHub 已同步）。
>
> **2027-01-01 23:0x：CAN1 bus-off 诊断 + 关闭测试周期电压查询（已编译，未烧录）**：
> - 用户 `control shape rect 1150 1150` 返回 STARTED 但车不动；`control shape status`：
>   `fail phase=START leg=1 start_rc=-2 reason=EKF`；`ekf status` `fresh=0A wheel_ok=0`（仅 CAN2 FR/RR），
>   `can` `CAN1 BOFF=1 LEC=2`、`TXQ used=128 full=62321`；CAN2 正常。
> - 根因链：**CAN1 bus-off** → CAN1 的 ID1/ID3 位置反馈缺失 → `wheel_ok=0` → 形状测试首段预检返回
>   `-2/EKF`，所以 STARTED 后不动；不是形状路径/速度曲线代码导致。CAN1 需复位清 BOFF 和满 TXQ。
> - 可能诱因：`Board_ControlTest` 的 `Test_SamplePower` 每 200ms 对四轮调用
>   `emm42_motor_query_voltage`；已知 ID1/ID2 无 ACK 的电压查询会拉高 CAN TEC（此前实测到 170，
>   甚至 bus-off）。已用 `BOARD_CONTROL_TEST_VBUS_QUERY` 默认 **0** 关闭测试任务的周期电压查询
>   （保留 snapshot 电流采样）；`vbus` 字段将为 0，需要电压请手动 `motor query`（注意 1/2 无 ACK）。
> - 构建 `text 169584 / data 41496 / bss 68232`，无 warning；主机 `Test/shape_path` PASS。
> - **未烧录**；当前板上仍是 `3b6220d`，且 CAN1 处于 bus-off。需复位/重新上电清 BOFF/TXQ；
>   复位后先看 `can`（CAN1 BOFF0/TEC0）和 `ekf status`（fresh=0F/wheel_ok=1），再 `ekf start`/shape。
>   若复位后短时间内再次 CAN1 BOFF，查 CAN1（ID1/ID3）线缆、终端和反馈设置。
>
> **2027-01-01 22:6x：heart_vel 心尖处前后跑修正（已编译并烧录，Verified OK）**：
> - 用户反馈“还是有点问题，你这里到心尖处开始前后跑了”；判断为闭合心尖处的问题：
>   - 原收尾条件要求“最后一段 u≥0.98 **且** 离起点<20mm”；EKF/横向误差在尖点大于 20mm 时永远不满足，
>     而心尖是尖点、切线方向会反向，继续追会让车在尖点前进-后退来回跑。
>   - 改为按进度收尾：最后一段 `u≥0.90` 即停；或已过顶部（prev_i>N/2）后离起点<5mm 即停；
>     不再要求在尖点达到某个距离。尖点停止在最后一段 90% 处，主机 mock closure 2.7mm。
>   - 起点最初半个采样段只用外向切线（`seg==0 && u<0.5`），不被位置误差拉回；
>     防止从心尖出发时也出现前后修正。
> - 构建 `text 169632 / data 41496 / bss 68232`，无 warning；主机 `Test/shape_path` PASS，
>   heart_vel mock closure 2.7mm / maxerr 4.6mm。
> - 用户说“烧录”后已烧录（Verified OK，代码 `3b6220d`），板子复位运行；
>   烧录后未发运动/串口命令。若实车是起点而非回到心尖时前后跑，再重点查起始段（本轮已加起始覆盖）。
>
> **2027-01-01 22:5x：heart_vel 改为当前位置判向（该版回到心尖可能前后跑，22:6x 已修正收尾）**：
> - 用户反馈“还是得通过位置判断走的方向，心形还有待加强”；把 heart_vel 从时间/弧长推进参考点改为：
>   - 每拍把**当前实际位置**变换到心形局部坐标，在 128 点心形采样表里找最近采样点 + 相邻线段投影，
>     由最近段和 u 得到参数 t，再用心形方程算精确参考点和切线斜率（尖点导数为 0 时用该段弦方向）。
>   - 速度幅值仍固定为 `speed_mm_s`；方向 = normalize(切线 + Kp·(参考-当前))；
>     当前实际位置决定走哪一段/哪个斜率，不再由时间推进参考点。
>   - 最近段 `u`/`next_i` 做前进步进；从 t=π 心尖出发，走到最后一段、u≥0.98 且离起点<20mm 即停车
>     （不再用 500ms settle）；控制层仍 `Board_Control_UpdateVelocity`，10ms 轮询，总超时 120s。
>     搜索窗口为上一采样点向后 4 点 / 向前 32 点；速度上限 0.9m/s，加速度限幅 0.5m/s² 未改。
> - 构建 `text 169552 / data 41496 / bss 68232`（+位置表约 1KB），无 warning；
>   主机 `Test/shape_path` PASS，heart_vel mock closure 1.5mm / maxerr 4.6mm；50/50 稳定。
> - 用户说“烧录”后已烧录（Verified OK，代码 `23ed8af`），板子复位运行；
>   烧录后未发运动/串口命令。
>
> **2027-01-01 22:2x：心形速度曲线 heart_vel（时间弧长版，已被 22:5x 位置判向版取代）**：
> - 用户要求心形按“形状方程 → 当前时刻/位置 → 斜率 → 速度填设定值”做速度曲线；已实现：
>   `control shape heart_vel [width_mm 300..1600] [speed_mm_s 50..900]`（默认 800/300）。
> - 方程：`x_std=16 sin^3 t`、`y_std=13cos t-5cos2t-2cos3t-cos4t`；映射
>   `forward=(y_std+17)*w/32`、`left=x_std*w/32`；`Board_Shape_HeartAt(width,t)` 输出位置与对 t 的导数。
> - [时间弧长版] 参考点按设定速度沿心形弧长表推进（128 点，t: π→3π）；方程切线归一化给方向，
>   **速度幅值固定为 speed**；当前实际位置误差只叠加到方向（`dir=tangent+Kp*error` 再归一化），
>   不改变设定速度幅值；曲线走完后再用 500ms 位置误差回心尖，最后 `StopWithReason(TARGET)`。
> - 控制层新增 `Board_Control_UpdateVelocity(vx,vy)`：速度模式运行中只更新前馈，不 Stop/预检；
>   总超时 120s；测试 10ms 轮询。速度上限 0.9m/s；加速度限幅 0.5m/s² 未改，尖点会按控制能力圆滑。
> - 构建 `text 169296 / data 41496 / bss 67176`（bss +512 是弧长表），无 warning；
>   主机 `Test/shape_path` PASS；`test_shape_run` 增加 heart_vel 模拟，完美 mock 下 closure 1.9mm / maxerr 5.4mm。
> - 用户说“烧录吧”后已烧录（Verified OK，代码 `0896bcb`），板子复位运行；
>   烧录后未发运动/串口命令。
> - 结果增加 `speed_mm_s`；`control shape status` 的 config 显示 speed（heart_vel 的 leg_timeout 固定 120000）。
>
> **2027-01-01 22:1x：形状测试段间连续换向（已编译并烧录，Verified OK）**：
> - 用户反馈“涉及换向，状态转换速度太慢，不能浪费时间在换向上”；本轮优化：
>   - `Board_Control_UpdateTarget(x_ref,y_ref,timeout)`：位置模式运行中只更新世界系目标，
>     **不 Stop / 不重新 Enable / 不 Preflight / 不 disable**；保留 yaw_ref 与速度斜坡连续性；
>     `cmd.epoch` 让控制任务在目标更新时清掉旧目标的 settle 和横向积分。
>   - `control shape` 连续执行：第一段 `StartMove` **只做一次预检**；到当前目标点 **20mm 内**
>     用 `UpdateTarget` 切下一段，不再等 TARGET/300ms settle/120ms；**只有最后一段**正常 TARGET 停车；
>     测试任务 10ms 轮询。极少数没赶上切换就 TARGET 的中间点退回 `StartMove`（含预检）保底。
>   - 只去掉段间状态切换，**未改加速度/减速度限幅或位置环参数**；拐点减速仍由现有 PD+FF 决定。
>     切换半径取 20mm（心形最短段约 27mm，避免跳过短段）；`max_leg_err` 会包含该 20mm 通过半径，
>     不是原来的 8mm 到位误差；最终 closure 仍按真实终点测。
> - 构建 `text 166664 / data 41496 / bss 66664`，无 warning；用户说“烧录吧”后已烧录
>   （Verified OK，代码 `8417273`），板子复位运行；烧录/复位后未再发运动命令。
> - 主机测试：`Test/shape_path` 两个测试 PASS（`test_shape_run` 用连续 UpdateTarget mock 验证 4/5/24 段）；
>   修了 host 测试 `vTaskDelete` 用 longjmp 的 Windows 偶发崩溃（改为任务函数自然返回），200/200 稳定。
>   `test_control` 仍因旧 `ms==20` 失败（非本轮）。
> - 用户之前先玩上一版逐段停车的形状，随后要求烧录；**本轮烧录后未发运动/串口命令**，
>   后续由用户测试连续换向版。
>
> **2027-01-01 21:5x：矩形/五角星/心形测试命令已上板（光流先放着）**：
> - 用户要求先不调光流，新增 `control shape` 测试；本轮**已编译并烧录（Verified OK）**，
>   本次烧录同时包含上一轮的光流 raw/calc 诊断。
> - 新增 `BSP/Inc/Board_ShapePath.h` / `BSP/Src/Board_ShapePath.c`：纯几何路径生成（矩形/五角星/心形）。
>   `Board_ControlTest` 新增 `Board_ControlTest_StartShape()`：形状测试相对**当前位姿/当前 yaw**，
>   局部 x=前方、y=左方；闭合回起点；矩形 4 段、五角星 5 段（起点=左下顶点，一笔画）、
>   心形 24 段折线（起点=下尖）。
> - Shell 命令（`control` 下）：
>   - `control shape rect [w_mm 200..2000] [h_mm 200..2000] [leg_ms 2000..120000]`
>   - `control shape star [diam_mm 300..1600] [leg_ms]`（五角星直径）
>   - `control shape heart [width_mm 300..1600] [leg_ms]`（心形宽）
>   - `control shape status` / `control shape stop`；默认 rect 1000×600、star/heart 800、leg_ms=30000。
>   - `control stop`/`yaw stop` 现在也调用 `Board_ControlTest_Stop()`，多段测试不会在下一段自动重启。
> - 构建 `text 165296 / data 41496 / bss 66664`，无 warning；已烧录 Verified OK；只读检查：
>   `control shape` help、`control shape status`、`control status`（复位后默认显示 PD+FF）、
>   `flow status`/`ekf status` 诊断字段、`can` TEC0；当前 control IDLE / EKF off，未发运动命令。
> - 主机测试新增 `Test/shape_path`（`make run`）：几何测试 PASS（闭合、星 5 段等长、心形宽/前方范围）；
>   `test_shape_run` 用完美 mock 控制器验证 4/5/24 段路径与坐标变换 PASS。
>   `test_control` 仍因旧 `ms==20`（实际 12ms）失败，**非本轮改动**。
> - 注意：**[初版]** `control shape` 是逐段 `StartMove`（每段到位后 120ms），不是连续轨迹；
>   22:1x 已改为段间连续换向（见上）。默认 rect 范围向前约 1m/向左 0.6m、star 约向前 0.72m/向右 0.62m、
>   heart 约向前 0.71m/左右 0.4m。测试前确认 `ekf start` 并清场；机器人起点就是形状的起点/定向。
>
> **2027-01-01 21:3x：光流消费诊断版（接替会话；已编译未烧录，暂时不实车）**：
> - 上一轮 5×1 实际 +4cm 已提交 `2635809`。车当前 control IDLE / EKF off / CAN TEC0 / LED ON，停在 5×1 终点。
> - AGENTS 待办仍是「0.5m/s 最终速度验证 + 光流/地毯」；当前速度上限是 `efca881` **临时提高**的 1.0m/s。
>   用户确认 **1m/s + 5×1m 已通过**，本轮暂时不实车，先做光流诊断。
> - 光流诊断已编译通过（`text 162184 / data 41492 / bss 66376`，无 warning；**未烧录**）：
>   - `flow status` 增加 `valid_frames/sum_x/sum_y/max|x|/max|y|/t_us`（只统计 valid 帧）和
>     `flow raw dist`；新增 `flow reset` 清零（不影响 `frames`/EKF）。
>   - `ekf status` 增加 `flow calc: frames/skipped/time/sum_fwd/sum_left`；**BOARD_FLOW_FUSION=0 也统计**，
>     用于不融合时的基线采集；`skipped` = 两次读取之间跳过的 valid 帧数（>1 帧/拍）。
>   - 目的：查 1m/s flow-on 时 EKF 1.007m vs 实际 1.25m / odom 1.241m 的 20% 缺口究竟是
>     **flow 原始值偏小**（高度/scale/高速饱和）还是 **EKF 拍间丢帧/时序**。
>   - 待验证假设：PMW3901/LC307 高速角速度上限；有效高度 0.15m 时 1m/s≈6.7rad/s、1.25m/s≈8.3rad/s，
>     可能超过约 7.4rad/s 的上限（**未证实，需要用 max|x|/max|y| 和原始累计确认**）。
> - 主机测试：`Test/control_trace` 的 **localization PASS**（补了 `mecanum_pos_ekf.c` 链接、
>   flow 诊断断言和 `Board_Flow_GetSnapshot` 桩）；`Model/KF/test` 的 EKF/flow-fusion PASS。
>   `test_control` 仍失败于旧假设 `ms==20`（控制周期已改 12ms），**非本轮改动**；待后续更新用例。
> - 下一步（清场后）：先 `flow reset`，记录 `flow status`/`ekf status` 基线 → `ekf start`（**保持
>   `BOARD_FLOW_FUSION=0`**）→ `control move 1000 0 30000` → 结束后 `flow status`/`ekf status`/`can`，
>   比较 raw dist、EKF flow sum、odom、实际。若 raw 距离也偏小 → 先查高度/饱和/scale；若 raw 对而
>   EKF sum 小 → 做 Phase 2（消费所有新帧/时间对齐）。之后再决定 6 状态速度 EKF。
>
> **2026-12-31 晚：开源融合调研 + 高度问题（先读这个，见 [Docs/OpenSourceFusion.md](Docs/OpenSourceFusion.md)）**：
> - ArduPilot Rover：轮式编码器 `EK3_SRC1_VELXY=7`、光流 `=5`，都是**速度观测**；位置由速度积分；
>   另有 `EK3_FLOW_DELAY`、`FLOW_FXSCALER/FYSCALER`、`FLOW_HGT_OVR`、innovation gate。
> - PX4：光流是**速度观测**，需下视距离传感器；`SENS_FLOW_SCALE`；PMW3901 工作距离 **80mm~∞**。
> - **当前离地 61.64mm < 80mm 下限**，很可能是 50cm flow 偏小的根因；先抬高到 ~10cm 复测。
> - 已把旧 6 状态 EKF 扩展 `mecanum_ekf_update_flow()` + 3σ gate，主机仿真：
>   两路好时 fused 优于 odom；flow 偏小 20% 时 fused 仍 -123mm/3m（gate 不拒），
>   flow 偏小 50% 更差；odom 打滑 20%+flow 好时 fused 有帮助但当前 R 权重仍偏 odom；
>   **flow scale 必须先标定**；HWT101 只有单轴陀螺、无加速度计，缺少独立速度参考。
> - 当前固件仍是 **odom-only 3 状态 EKF**；6 状态速度 EKF 仅主机仿真/代码，未接入未烧录。
> - 下一步：用户把光流模块抬高到 10cm → 手持前进30/右移19标定 → 对比 flow 幅值 → 再接入 6 状态融合。
> - **抬高后标定（已做）**：odom-only 30cm：odom 294mm，flow `sum_x=2471, sum_y=19518`，方向角 7.2°；
>   按 `raw/10000×height`，有效高度≈15cm 时 flow≈293mm，故暂设 `HEIGHT=0.15, SCALE=1.0, ROT=7.2, FUSION=1`；
>   50cm flow on：TARGET 6.3s，error 3/5mm，EKF 421,256 / odom 421,259，flow `sum=4243,32471`，used=1，
>   **首次 EKF/odom/flow 在 50cm 一致**；30→50cm flow 比 1.66 vs odom 1.68，线性良好。需用户量实际横向偏移。
> - **1m/s 首测（21:xx）**：`control move 1000 0 30000`；因 PD 只有位置 P=0.8，cmd 仅约111mm/s，
>   2.8s 时 EKF 0.88m、error 170mm，未 TARGET（手动 stop）；max curr=752/917/707/807mA，
>   ID3 vbus 23393mV（静 23521，drop≈128mV），CAN TEC0，flow used=1，EKF missed=155，
>   ID1/2/ID4 电压查询无 ACK（反馈关闭）查不到；需提高 PD P 或加梯形速度前馈后再测 1m/s。
>   **注意**：`motor query 1/2` 无 ACK 会把 CAN TEC 拉到 170，已 reset 清 TEC；不要重复查。
>
> - **ramp 修复后 5×1 往返：实际 +4cm（2027-01-02 01:0x）**：从起点连续 10 段（前进/倒车各
>   5 次，全程同一 EKF 帧、不 stop/reset）；**10/10 TARGET**，TEC 全程 **0**，fresh0F；
>   每段 T 3.684~4.103s；final target `37,8mm`，EKF `39,14mm`（3.9cm），odom `19,6mm`，
>   final error `-1/-6mm`，`sway lat6mm/eyaw1°/omega161`；**用户实测终点在起点前 +4cm**
>   （修复前 +41cm），ramp 对称化后倒车 1m 动作与前进一致，实际误差降到 cm 级。
>   仍待：0.5m/s 最终速度验证、地毯/光流；5×1 可再复测一次确认。
>
> - **ramp 修复验证：倒车 1m 刚好踩线（2027-01-02 00:9x）**：从起点 `control move -1000 0 30000`；
>   `TARGET` **3.611s**（修复前 5.973/6.113s），final error **ex=0 ey=-5mm**，`sway lat4mm/
>   eyaw1°/omega496`，TEC0，fresh0F；EKF `-0.157,-0.982 yaw80.64°` vs odom `-0.149,-0.983
>   yaw84.74°`。用户实测 **实际倒车 1m 刚好踩线**，过冲回退消失。根因/修复见下条；
>   `ACCEL=0.50 / DECEL=4.00` 保持，对称 ramp 生效。
>
> - **过冲根因找到：加减速限幅按符号选错方向（2027-01-02 00:8x）**：用户指出 decel 4.0 时也会
>   过冲。查 `Board_Control.c`：原逻辑用 `vx_cmd > last+dv_up` / `< last-dv_dn` 按**符号**
>   选加速/减速。倒车（vx_cmd 为负）时**刹车=向 0 增大**却被 `ACCEL=0.5` 限制（1m/s 需 2s），
>   而**起步=向负增大**反而用了 `DECEL=4.0` → 倒车先猛加速、再慢刹车 → 必过冲再回补；
>   所以改 decel 2/3/4 都只影响倒车起步，根本改不到倒车刹车。日志实证：2.1s 时 EKF 已过冲
>   `-969,-1187`（target `-624,-780`），error=+344/+406，但 `cmd vx` 仍为 `-400mm/s`
>   （ramp 仍把它当“加速”慢慢往正爬）。
>   **修复**：按速度矢量幅值选限幅：`new_mag >= old_mag` 用 ACCEL，否则用 DECEL；正反向对称。
>   同时 `DECEL` 恢复 **4.00**（ACCEL 仍 0.50）。构建 `text 161000/data 41492/bss 66312` 已烧录。
>   下一步从起点跑倒车 1m，量过冲峰值+最终误差；待验证。
>
> - **减速 2.0 倒车 3.5cm + 过冲回退（2027-01-02 00:7x）**：用户实测 decel2.0 倒车最终误差
>   **3.5cm**（92→96.5cm，明显改善），但**倒车出现超过目标再回退**；日志 EKF 在 2.2s 到
>   -1.166m（过冲约 16cm）后回到 -1.0m，TARGET 拖到 5.97s。判断：decel 2.0 刹车偏弱 →
>   过冲→倒车回补；上一轮 decel 4.0 无过冲但实际短 8cm。折中：`DECEL` 2.0→**3.00**
>   （accel 仍 0.5），构建 `text 160968` 已烧录；待跑倒车 1m 同时量“过冲峰值 + 最终误差”。
>   若 3.0 仍过冲→再升；若又变短→回到 2.x 并处理过冲/回补。
>
> - **减速 2.0 倒车 1m（2027-01-02 00:6x）**：accel 0.5 + decel 2.0；`TARGET` **5.973s**，
>   final error 5/2mm，`sway lat11mm/eyaw1°/omega581`，TEC0，fresh0F；EKF
>   `-0.630,-0.782 yaw51.22°` vs odom `-0.597,-0.807 yaw50.02°`（一致）。倒车横向从
>   51mm 降到 11mm，姿态更好；**实际倒车距离待测**：若从 92cm 变好 → 刹车/减速滑移；
>   若仍 92cm → 与加减速无关，查倒车机械/轮滑。
>
> - **加速 0.5 倒车实际 92cm + 改测减速（2027-01-02 00:5x）**：用户报倒车“8cm”（按差 8cm
>   即实际 **92cm** 理解）。对比：加速 1.0 倒车 95cm、加速 0.5 倒车 92cm → **降低加速反而
>   更差，排除加速段滑移**。下一步测**减速**：`BOARD_CONTROL_CMD_DECEL_MPS2` 4.0→**2.00**
>   （加速仍 0.5），构建 `text 160968/data 41492/bss 66312` 已烧录；待用户放回起点后
>   再跑倒车 1m，看是否从 92cm 变好；若仍差 → 倒车机械/轮滑差异，不再动加速。
>
> - **加速 0.5 倒车 1m（2027-01-02 00:4x）**：用户测前进 1m 实际 **1m 刚好**。随后从 +1m
>   目标倒车 1m：`TARGET` **6.113s**，final error 5/1mm，`sway lat51mm/eyaw3°/omega866`，
>   TEC0，fresh0F；EKF `-0.750,-0.667` vs odom `-0.757,-0.658`（一致）。倒车 TARGET 6.1s
>   比前进 3.6s 慢很多（accel 0.5 + 反向）；**实际倒车距离待测**：若仍 95cm → 不是加速；
>   若 99~100cm → 之前是加速/减速滑移。
>
> - **加速 0.5 前进 1m（2027-01-02 00:3x）**：用户放回起点后先跑前进：`TARGET` **3.633s**，
>   final error 5/1mm，`sway lat9mm/eyaw1°/omega495`，TEC0，fresh0F；EKF
>   `x=0.784,y=0.612` vs odom `x=0.793,y=0.599`（一致）。实际前进距离待用户测量；
>   车现在停在 +1m 目标处，量完前进后要再跑倒车 1m，才能对比“加速 0.5 是否让倒车
>   从 95cm 变好”。当前 EKF off、control IDLE、TEC0、LED ON。
>
> - **回退方向 scale / 加速 0.5 A/B（2027-01-02 00:2x）**：用户指出不能单纯按负方向缩放，
>   怀疑正反向**加速/减速滑移**不同。已**回退** `BOARD_ODOM_SCALE_REV` 和
>   `Board_Localization` 里的反向缩放，正反向统一 1.04；改测加速度：
>   `BOARD_CONTROL_CMD_ACCEL_MPS2` 1.0→**0.50**（减速仍 4.0），构建
>   `text 160968/data 41492/bss 66312` 已烧录。待用户放回起点后做 A/B：
>   前进 1m、倒车 1m 各测实际距离；若反向从 95cm 改善到 ~99cm → 加速滑移；
>   若仍 95cm → 不是加速，下一步测减速/机械方向差异。当前车仍在起点后方 1m。
>
> - **反向 95cm + 反向 odom scale（2027-01-02 00:1x）**：用户实测反向 1m 只走 **95cm**（EKF/odom
>   认为 1.00m）→ 倒车 odom 多计约 5%。已在 `Board_Config.h` 加 `BOARD_ODOM_SCALE_REV=0.99f`，
>   `Board_Localization` 仅在 `body_vx < -0.02m/s` 时把四轮 odom 增量再乘
>   `0.99/1.04`（前进仍 1.04）；构建 `text 161064/data 41492/bss 66312` 已烧录。
>   待把车放回起点后复测 5×1，看 +41cm 是否按 5×5cm≈25cm 缩回；若仍有剩余偏差，
>   再按每趟 EKF/odom/实际对比定位累积项（目标漂移/横向）。
>
> - **反向单测 1m（2027-01-02 00:0x）**：从起点只发 `control move -1000 0 30000`；
>   `TARGET` 3.992s，final error 5/-1mm，`sway lat24mm/eyaw1°/omega339`，TEC0，fresh0F；
>   EKF `-0.966,-0.276 yaw17.39°` vs odom `-0.949,-0.330 yaw17.97°`（**单次倒车两者基本一致**，
>   没有 5×1 那种 37 vs 6cm 分歧）；前 0.5s 轮速 `FL=-0.77 FR=-0.667 RL=-0.768 RR=-0.568`
>   → 倒车起步**左快右慢、RR 最慢**，但 yaw 闭环把姿态拉回、lat 24mm。实际反向距离/横向
>   待用户测量。5×1 的 +41cm 更像组合/累积问题，不是单次倒车的 EKF/odom 直接分歧。
>
> - **5×1 实际 +41cm / 倒车更易偏（2027-01-01 23:6x）**：用户实测最终离起点 **+41cm**，并
>   指出倒车更容易偏。对应日志：EKF 闭合仅 5.8cm，但**纯 odom 终点 x=0.122,y=0.350
>   （约 37cm）**，与实际 41cm 接近；EKF yaw=-9.3° vs odom yaw=-39.8°。说明 EKF/odom
>   对倒车位置明显分歧，EKF 可能低估了实际偏移；倒车段可能轮滑/侧滑，倒车 odom 不可靠。
>   下一步做**反向单测**（从起点只发 `control move -1000 0`）：同时记 `ekf status` 四轮
>   `wheel mps`、EKF/odom、实际前向/横向距离，确认是倒车距离偏短（odom 多计）还是横向
>   侧滑；再决定反向 scale/横向修正/是否开光流。不要继续盲调加速。
>
> - **四轮 addressed 同步 5×1 复测（2027-01-01 23:5x）**：四轮各发一次 addressed FF66
>   后 10/10 TARGET，TEC0，fresh0F；前向 T 3.1~3.6s、回向 T 3.6~3.7s；前向
>   `max|lat|` 11/15/12/13/16mm（比之前 18~22mm 改善），回程 `max|lat|`
>   51/34/24/53/73mm（仍大）；final EKF `x=-43,y=40` vs target `x=-38,y=36`，
>   error 4/3mm，target 漂移约 5cm。`YAW` 失败消失 → 四轮 addressed 触发可靠；
>   但**回程横向/实际终点问题未消失**，同步触发不是唯一原因。实际终点距离待用户测；
>   若仍 +30cm，下一步加四轮轮速/位置对比日志，并查回程横向/反向 odom。
>
> - **同步触发排查（2027-01-01 23:3x）**：用户怀疑左右轮不同步（部分趟次同步好）。检查
>   `Board_Motor_SetWheelRpmSync`：原流程=四轮 speed(sync=1) 后 CAN1/CAN2 各广播 FF66，
>   再单独给 ID1 补发一次 addressed FF66 → **FL/ID1 可能被触发两次，其余轮一次**。
>   先按“只广播”去掉 ID1 补发；结果首段 1m 直接 `reason=YAW`、yaw 偏 45°、lat416mm，
>   **广播会漏 ID1/FL**，不可靠。已改为**四轮各发一次 addressed FF66（不用广播）**，
>   每轮恰好一次、无漏触发/双触发；已编译烧录（text 160952）。该次失败车跑到
>   EKF x≈0.5m/y≈-0.14/yaw24°，**需用户放回起点后再跑 5×1**；不能拿失败段做精度数据。
>
> - **加速 1.0m/s² 后 5×1 往返（2027-01-01 23:1x）**：`BOARD_CONTROL_CMD_ACCEL_MPS2`
>   1.5→**1.00**（减速度仍 4.0），用户把车放回起点后复测。10/10 TARGET，TEC0，fresh0F；
>   前向 T≈3.1~3.6s、回向 T≈3.5~3.7s；final EKF `x=-36,y=38` vs target `x=-33,y=33`，
>   error 3/4mm；**target 自身已漂到 (-33,33)，闭合误差约 5cm**；**回程横向仍大**：
>   max|lat| 61/93/68/34/56mm，eyaw 4~7°、omega 最高 1107。降加速**没有消除回程横向误差**，
>   说明 +20cm 不单是起步冲；实际终点距离待用户测量。odom yaw=-91° vs EKF -37.5°（漂移 54°）。
>   下一步若实际仍偏大，重点查回程横向/航向耦合、反向 odom/scale，而不是继续降加速。
>
> - **5×1m 往返 + LED/按键固件（2027-01-01 23:0x）**：
>   - **LED**：新增 `Board_Led`（PC13 LED2 高=亮）+ shell `led [on|off|toggle|status]`；
>     启动默认点亮；**KEY1 切换、KEY2 强制亮、KEY3 强制灭**（EXTI 下降沿 + 60ms 消抖）。
>     先加了 LED 轮询任务导致 `vApplicationMallocFailedHook`（heap 太紧），改为纯 EXTI
>     中断后不再占 heap；`heap` 空闲 4688B。`led status/off/on/toggle` 已验证。
>   - **5×1 往返**（10 段，全程同 EKF 帧、不 stop/reset）：10/10 TARGET，TEC 全程 0，
>     fresh=0F；前向 T≈3.0~3.5s、回向 T≈3.1~3.2s；final EKF `x=-9,y=-9` vs target
>     `x=-13,y=-4`，闭合误差 3/4mm（约 1.3cm）；`odom yaw=-96.5°` vs EKF/gyro `-53.9°`
>     （odom yaw 累计漂移大，EKF yaw 正常）。
>   - **回程横向误差在累积**：max|lat| 回程 1~5 次为 26/51/51/54/**77mm**，eyaw 最高 5°、
>     omega 最高 863~1035；前向 lat 18~22mm 稳定。最终 EKF 闭合仍小，但实际终点距离
>     待用户测量；若实际也偏大，下一步查回程横向偏差/转向耦合。
>   - 构建 `text 160968/data 41492/bss 66312`，已烧录。当前 EKF off、control IDLE、TEC0、
>     LED ON。
>
> - **yaw I + scale1.04 1m 复测（2027-01-01 22:2x）**：`TARGET` **2.994s**，final error 3/4mm，
>   `sway lat22mm/eyaw2°/omega674`，TEC **0**（CAN1/CAN2 均 0），missed=125，fresh=0F，
>   loop=12ms/max=12ms；比原 10.466s 大幅改善。EKF 0.998m vs odom 0.987m；实际距离待用户测量
>   （scale=1.04，若实际≈1.00m 则 scale 定稿）。当前 control IDLE、EKF 仍开、车在 1m 目标处。
>
> - **同帧往返重测（2027-01-01 22:5x）**：EKF 全程不 stop/reset；`control move 1000 0` →
>   TARGET 3.034s → 直接 `control move -1000 0` → TARGET 3.167s。去程 EKF 到 209,-972 yaw-77；
>   回程 target -15,1 yaw-76，final EKF **-16,-4**，**EKF 闭合误差 ex=1/ey=5mm（约 1.6cm）**；
>   back `sway lat15mm/eyaw1°/omega315`；TEC0；fresh0F。**同一 EKF 帧往返闭合很好**，
>   说明之前 +8cm 主要是 `ekf stop/start` 重置位置 + 航向差 9.4° 的测试流程问题。
>   实际终点到起点距离待用户测量；若也在 1~2cm 级，1m 往返基线定稿。
>
> - **回程 +8cm 诊断（2027-01-01 22:4x）**：用户测得往返后离出发点约 **+8cm**。查日志发现：
>   去程结束 `gyro yaw=-103.1°`，回程开始 `gyro yaw=-93.7°`（差 **9.4°**）；且回程前
>   `ekf stop` 后又 `ekf start`，EKF 位置归零、yaw 重新对齐当时陀螺。回程不是沿原路，
>   而是偏 9.4° 的斜线，**8cm 含测试流程/航向偏差，不能全算成 odom 积累**。
>   下一步：同一 EKF 帧不 stop/reset，`control move 1000 0` → TARGET → 直接
>   `control move -1000 0` → TARGET，测终点到起点距离并单独量回程实际距离；若仍偏差，
>   再查反向轮滑/反向 odom scale。当前 scale=1.04 先不动（前进实际 99cm）。
>
> - **1m 回程 yaw I 复测（2027-01-01 22:3x）**：从 1m 目标 `control move -1000 0 30000`；
>   `TARGET` **3.119s**，final error 0/5mm，`sway lat30mm/eyaw2°/omega709`，TEC0，missed=1，
>   loop12/max12；EKF 0.998m / odom 0.987m。去程 2.994s/回程 3.119s，两向均 TARGET、无 yaw
>   极限环；实际距离待用户测量。
>
> - **yaw PID 调参完成（2027-01-01 22:1x）**：COM8 接通后做 30° step 扫参（每次 MCU reset 清 TEC，
>   再 `ekf start` + `control mode pd`）：
>   - 原默认 kp8/kd2.5/slew0.20/lpf0.50/db1.0/0.08：`omega` ±890~1000 持续极限环，`cmdw` 反复
>     打满 ±1000；这是之前 TARGET 拖到 10.5s 的根因。
>   - 扫描 A~J：slew 0.10 以上或 kp≥6/kd≥3.5 会重新振荡；kp4/kd2.5/slew0.08/lpf0.20 稳定但慢，
>     30° 约 2.9s 到 0；**最终选 I：kp5.0/kd3.0/ki0/slew0.08/lpf0.20/db1.5°/0.10**，
>     30° step 约 2.3s 到 0~1°、无过冲、max|omega|≈400~570mrad/s、无极限环。
>   - 200mm 平移验证（I）：`TARGET 2.192s`、final error 5~7mm、lat3mm、max|eyaw|0°、
>     max|omega|122mrad/s、TEC70；比原 10.5s 好很多。
>   - 已把 I 固化进 `BOARD_CONTROL_PD_*` 默认宏，`yaw reset` 也回到 I；`BOARD_ODOM_SCALE`
>     1.0→**1.04**（按 1.04m 实际/EKF 0.998 反算）；编译烧录 `text 160096/data 41492/bss 66312`。
>   - **TEC 注意**：本轮 yaw-only 短测 CAN1 TEC 升到 70~150（CAN2 0~8），未 bus-off；每次测前
>     MCU reset 清 TEC 后从 0 开始。可能仍是 CAN1/ID3 方向问题，后续 1m 跑要盯 `can`。
>   - 验证时做过 200mm 平移和多次 30° 原地转，**车现在不在原 1m 终点线上、朝向也变了**，
>     需用户重新摆正/放回起点后再跑 1m。当前已 reset：EKF off、control IDLE、TEC0。
>
> - **yaw 连续调参模式（2027-01-01 22:0x）**：用户反馈 `yaw hold 0` 转一段就停；原因：
>   ① `StartYaw` 原 `auto_stop=1`，到目标会 TARGET 停；② yaw-only 仍走 25°/500ms 大误差保护，
>   143°→0° 会在 500ms 被 `REASON_YAW` 停；③ 缺轮 500ms 也会 `REASON_EKF` 停。
>   已改：`yaw hold`/`yaw step` 持续闭环（auto_stop=0，不自动 TARGET，默认 timeout=0 无限，
>   `yaw stop` 才停）；`yaw_only` 跳过 yaw 大误差保护和缺轮 EKF 保护（yaw 仍用 HWT101；
>   位置可能漂移）；`yaw hold 0` = 转到绝对 0° 后持续保持；`yaw hold` 无参数 = 保持当前 yaw。
>   已编译烧录（text 160064/data 41492/bss 66312），待用户重试。
>
> - **yaw 环独立调参命令（2027-01-01 22:0x）**：新增顶层 shell `yaw`：
>   `yaw status | pid <kp> <kd> [ki] | dyn <slew> <lpf> | db <deg> <omega> | hold [deg] [ms] | step <delta> [ms] | stop | reset`。
>   运行期 kp/kd/ki/slew/lpf/db；`yaw hold` 绝对目标、`yaw step` 相对当前；`StartYaw` 只锁当前 xy 原地转 yaw，
>   仍走 preflight/EKF/超时。默认 kp=8/kd=2.5/ki=0/slew=0.20/lpf=0.50/db=1.0°/0.08。
>   已编译烧录（text 159632/data 41492/bss 66312）。**烧录后 COM8 shell 无回显**：SWD 读 PC 在 Idle/FreeRTOS 任务
>   在跑，回退 baseline 也复现；疑似 DAP UART/COM8 链路，待用户重插 DAP 后先 `yaw status` 验证。
>   用户实测上一轮 scale=1.0 实际 **1.04m**，按此 ideal scale≈1.04；等 yaw 调完再改 scale。
>
> - **80Hz 外推+死区+scale1.0 首测（2027-01-01 21:5x）**：`TARGET 10.466s`，final 0/0mm，
>   lat28/eyaw2/omega1076，TEC13，missed500；fresh 采样 0F 4 次 / 0B 7 次，外推 `1/12ms`、`1/24ms`
>   正常出现，**位置约 2.5s 已到点且无冻结**；但 yaw 在 141~145° 摆、omega ±1000，TARGET 拖到
>   10.5s。外推解决了位置冻结/过冲，**现在瓶颈回到 yaw 振荡**；实际距离待测（scale1.0）。
>
> - **缺轮外推 + yaw死区 + scale1.0（2027-01-01 21:4x）**：70Hz 那轮实际又约 **1.18m**、
>   EKF 0.997m / fresh=0B / missed1212：EKF 位置冻结 + 控制继续走是主因，`scale=0.91` 在缓启动
>   后也偏低。已做三件事并烧录：① yaw 死区 **0.5°/0.05rad/s → 1.0°/0.08rad/s**（TARGET 仍
>   2°/30mm/s）；② 缺轮时用上一拍有效车体速度**短时外推 EKF 位置**（最多 200ms），fresh 恢复
>   时用“实际增量 − 外推累计”替换，避免同一段位移重复计入；`ekf status` 增加
>   `extrap=%u/%ums`；③ `ODOM_SCALE` 暂回 **1.0**，先测 raw/actual 再重标。已编译烧录，待测。
>
> - **70Hz 级首测（2027-01-01 21:3x）**：**失败/无收益**。loop=14ms；fresh 采样 0F 6 次 / 0B 10 次；
>   missed=1212；位置约 2.6s 到点（final 2/3mm、eyaw0），但 omega 持续 ~1206、yaw 111~116°，
>   到 24.8s 仍未进 TARGET，手动 stop（reason=USER）；TEC0。**70Hz 比 80Hz 差**，已回退 80Hz
>   （12ms≈83Hz）并烧录。结论：继续降低控制频率不能解决 RL 0x36 延迟；下一步做位置查询
>   50Hz/错拍，而不是降到 70Hz。
>
> - **70Hz 级试验（2027-01-01 21:2x）**：control/EKF 改 14ms（≈71.4Hz；1ms tick 下最接近 70Hz），
>   sync 仍 50Hz 时间累计；缓启动 1.5m/s²、scale0.91、yaw slew0.20 不变。目标：0x36 回报窗口
>   12→14ms，看 RL fresh/位置冻结是否改善。已编译烧录，待清场测试。
>
> - **fresh 根因判断（2027-01-01 20:5x）**：用户判断是底层驱动板反馈不及时。结论：**主因是
>   Emm42 的 0x36 位置回报延迟/抖动**（RL/ID3 最明显），不是 CAN 带宽（TEC0、负载<10%）、
>   TEC、动作 ACK（已关）；80Hz 12ms 窗口下 RL 仍偶晚于采集，`fresh=0B/wheel_ok=0`；停车后
>   0F 证明回报本身存在。软件侧 12ms 消费窗口和“四轮同拍齐”放大了问题。下一步位置查询
>   50Hz/错拍，或加 per-wheel query/reply 时间戳定位 RL 延迟；若 50Hz 仍丢，再查 ID3 驱动板
>   通信/ID3 固件设置。
>
> - **缓启动首测+实际 1.18m（2027-01-01 20:4x）**：用户实测 **1.18m**，而 EKF 0.997m / odom 0.99m；
>   约 0.86s 及停车后 `fresh=0B`（RL 缺）/`wheel_ok=0`，EKF/odom 位置冻结在 ~0.99m，车继续走到 1.18m。
>   判断：① 之前快加速确实可能造成轮滑/odom 多算，缓启动后打滑减少、实际变大；② 但 1.18m 叠加了
>   fresh 丢失导致的位置冻结/过冲，**不能直接用于 scale 标定**；scale0.91 来自快加速 0.95/0.96 两轮，
>   需先修 fresh（位置查询 50Hz/错拍）再用缓启动重标。
>
> - **缓启动首测（2027-01-01 20:3x）**：80Hz + scale0.91 + 1.5m/s² 限幅；`TARGET 3.764s`，
>   final 0/3mm，**lat33mm/eyaw3°/omega1221**，TEC0，missed=157；`cmd` 在 0.5s 为 774mm/s、
>   0.86s 才到 1000mm/s，说明限幅生效、不再是 0→1 阶跃。EKF 0.997m；但 ~0.86s 及停车后仍
>   出现 `fresh=0B`（RL 缺）/`wheel_ok=0`，fresh 偶丢仍未根治。实际距离待用户测量（scale 0.91）。
>
> - **缓启动试验（2027-01-01 20:2x）**：用户指出误差主要在启动时。根因：1m 目标 FF 用
>   `sqrt(2*1.0*rem)` 在 rem=1m 直接给 1.0m/s 阶跃；`WHEEL_SLEW_RPM_S=8000` 约 31ms 到 1m/s，
>   起步打滑/yaw 冲击。已对最终 `vx_cmd/vy_cmd` 加加速度限幅：**加速 1.5m/s²（约 0.67s 到
>   1m/s）、减速 4.0m/s²**；`Begin/Stop/Abort` 重置限幅状态。已编译烧录，待清场测试；
>   看 TARGET/lat/yaw/实际距离，若还冲可再降加速或加 S 曲线 jerk 限幅。
>
> - **80Hz 级复测（2027-01-01 20:0x）**：F1 TARGET 4.180s/lat61/eyaw4/omega1084；F2 3.283s/lat23/eyaw2/omega997；
>   B1 3.633s/lat28；三次 TARGET，TEC0，missed=1/2/3，全程 fresh=0F/wheel_ok=1。
>   **80Hz fresh 稳、missed 极低**；lat 23~61mm，TARGET 3.3~4.2s。用户实测约 96cm，
>   EKF 0.998m 仍高估约 4%；`ODOM_SCALE=0.95` 偏大，按 0.96 反算 ideal≈0.914；
>   **已把 `BOARD_ODOM_SCALE` 改为 0.91 并编译烧录**，待复测实际距离。80Hz 目前是综合最优。
>
> - **80Hz 级首测（2027-01-01 19:5x）**：**TARGET 3.108s**，loop=12ms/max=12ms，final 1/3mm，
>   sway lat=33mm/eyaw=2°/omega=1104，TEC0，missed=153，全程 `fresh=0F/wheel_ok=1`。
>   对比 100Hz（8.686s/lat63/eyaw4/omega1343/missed434/fresh丢0B）明显改善；lat 33mm 还优于
>   50Hz+1cm死区的 47mm，但 TARGET 3.1s 比 50Hz 的 2.3s 慢。EKF yaw 54.5° vs odom 46.5°，
>   实际距离/航向待用户测量；EKF 位置 0.998m。
>
> - **80Hz 级试验（2027-01-01 19:4x）**：control/EKF 改 12ms（≈83Hz），sync 仍 50Hz（时间累计每
>   ≥20ms 发一次，非同步拍不占 CAN）；current off、四轮动作 ACK off、odom scale 0.95、slew 0.20。
>   目标：给 0x36 位置回报 12ms 窗口（100Hz 是 10ms），看 RL fresh 是否稳住；同步帧保留。
>   已编译烧录，待清场测试；若 TARGET 仍因 yaw 振荡变慢，下一步降 slew/LPF。
>
> - **去同步帧首测（2027-01-01 19:3x）**：**失败**。`control move 1000 0` 后约 1.04s `reason=EKF`；
>   sway `lat=328mm / eyaw=26° / omega=1250`，车实际 yaw 大幅偏转、只走约 0.2~0.4m；TEC0；
>   abort 时 `fresh=0F/wheel_ok=1`（不是位置 fresh 问题）。四轮 sync=0 不再同时触发，起步
>   轮速时序差在 1m/s+大电流下放大成 yaw 扰动。**同步帧不能省**，已恢复 50Hz sync 并烧录。
>   下一步仍是位置查询 50Hz/错拍 + 100Hz yaw slew/LPF，而不是去掉同步。
>
> - **去同步帧试验（2027-01-01 19:0x）**：用户提议去掉 FF66 同步帧；已把控制循环和 preflight 都改为
>   `Board_Motor_SetWheelRpmStream`（四轮 sync=0，收到即执行；`EnableAll(1,0)` 不等 ACK），
>   控制里不再发 FF66；bench 的同步 API 保留。已编译烧录，待清场测试；看 RL 的 0x36 fresh 是否
>   改善、yaw 是否因四轮不再同时触发而变差。若仍 fresh 缺后轮，下一步位置查询 50Hz/错拍。
>
> - **100Hz control+EKF + 关动作回复 首测（2027-01-01 19:2x）**：precheck `fresh=0F/wheel_ok=1`；
>   `TARGET` **8.686s**，loop=10ms/max=10ms，final error 0/1mm，sway lat63/eyaw4/omega1343，
>   TEC0，missed=434。**位置约 1.5s 已到 1m**（x=996mm），但 yaw/omega 在目标处 ±1000 振荡，
>   到 8.686s 才满足 TARGET 判据。约 1.5s 后 `fresh=0B`（RL 未回）/`wheel_ok=0`，EKF 位置停在
>   996mm；post EKF yaw≈0° vs odom yaw=-14.8°。**用户实测实际 0.94m、yaw 0°**：EKF yaw 正确，
>   odom yaw 偏 -14.8°（轮子侧滑/odom yaw 不可靠）；EKF 位置 0.998m 仍高估约 6%，当前
>   `ODOM_SCALE=0.95` 不够（按此轮 raw≈1.05，候选 scale 约 0.90，但需修好 fresh/yaw 后再标）。
>   关 ACK 未根治后轮
>   位置丢失；下一步需位置查询错拍/50Hz，并查 100Hz 下 yaw 振荡（slew 0.20 在 100Hz 是 50Hz 的 2 倍）。
>   **根因判断（不是带宽）**：每总线每 10ms 仅 2 位置帧+2 速度帧+1 同步帧，加上 2 个 0x36 回报，
>   约 7 帧≈0.8kbit→约 80kbps，1Mbps 不到 10%；TEC0。问题是 **Emm42 的 0x36 位置回报延迟/抖动**
>   大于 10ms，且 `emm42_motor_query_position()` 发下一轮查询时会清 `pos_fresh`，所以 RL 的迟到
>   回报在这个 10ms 窗口里被视为没有；EKF 要求四轮同一拍 fresh 才 `wheel_ok=1`；停车后 `fresh=0F`
>   证明应答本身有，只是来不及/被下一轮清掉。应做 50Hz 位置查询或 2 轮/10ms 错拍/带时间戳流水线。
>
> - **100Hz control+EKF 首测（2027-01-01 19:1x）**：**失败**。`control move 1000 0` 508ms 后
>   `reason=EKF`，`fresh=03`（仅 FL/FR，RL/RR 位置未回）、`wheel_ok=0`；EKF 位置停在 0,0 未跟上，
>   车实际只走约 0.557m；TEC0。停止后 EKF `-0.027,-0.557 yaw=-72°`，odom `-0.074,-0.555 yaw=-97°`。
>   初步原因：100Hz 四轮位置查询 + 100Hz 四轮速度/同步过密，后轮位置响应赶不上 10ms 窗口；
>   已把 sync 降回 50Hz（control/EKF 仍 100Hz、current 仍关闭）并烧录；用户准备把四轮
>   动作回复全部关闭以省 CAN 响应。已把 `BOARD_MOTOR_ACK_OPTIONAL_MASK` 扩到四轮，
>   避免 preflight 因无 F6/02 失败（位置查询 0x36 回报需保留，否则 EKF 无位置）。
>   待用户关闭回包后先看 `ekf status` 的 `fresh=0F/wheel_ok=1`，再跑；若仍缺后轮，
>   把位置查询降 50Hz/错拍，而不是继续加 CAN 帧。
>
> - **100Hz 控制+估计（2027-01-01 19:0x）**：用户要求 control 100Hz + EKF 100Hz + 双 CAN，关掉控制不用的
>   电流查询帧；已改 `BOARD_CONTROL_PERIOD_MS=10`、`LOC_PERIOD_MS=10`、sync 100Hz、current query=0；
>   另按用户实测 actual 0.95m / EKF≈0.994m 加 `BOARD_ODOM_SCALE=0.95`（odom/EKF 位置和速度同缩放）。
>   已编译烧录，待清场测试；重点看 loop/TEC/missed/实际距离。若 TEC 高再退 sync 50Hz。
>
> - **100Hz 控制试验（2027-01-01 18:9x）**：control 100Hz + EKF 50Hz + sync 50Hz（每 2 拍发一次）；
>   F1 3.242s/lat67/eyaw4/omega785、TEC0/missed0；F2 3.136s/lat44/eyaw3/omega813、TEC0/missed0；
>   B1 3.497s/lat30；B2 2.102s/lat66、TEC138/missed94；B2 后 TEC 高停止，未跑 F3，post TEC76。
>   **100Hz 无收益**：TARGET 3.14~3.24s 比 50Hz 慢、lat 44~67mm、TEC 更差（B2 138）；
>   已回退 50Hz（sync 每拍、slew 0.20）并 reset，TEC0、默认 PD。
>
> - **横向 1cm 死区 A/B（2027-01-01 18:8x）**：F1 1.847s/lat26/eyaw3/omega1035；F2 2.562s/lat37/eyaw6/omega942；
>   F3 2.553s/lat79/eyaw5/omega1056；B1 3.183s/lat65、B2 3.150s/lat31；TEC=21/43/25（post 0），missed=84/115/228。
>   3 次前进平均 lat≈47mm（无死区那次均值约 76mm）、TARGET 均值≈2.32s（无死区≈3.28s）、TEC 更低；
>   但 F3 仍 79mm，n=3 不足以定论；100Hz/flow 未改。当前默认 PD，安全。
>
> - **横向 1cm 巡航死区（2027-01-01 18:7x）**：用户提议横向 PD + 1cm 死区；已实现：
>   `rem<0.10m` 用 4mm、`rem>=0.10m` 用 10mm；TARGET 仍 8mm/2°/30mm/s，保证近目标收敛。
>   已编译烧录，待清场 A/B。**100Hz 与 flow 融合暂未改**：高速 flow 欠计约 20%
>   （1m/s 实际 1.25m/odom 1.241/EKF flow-on 1.007），贸然提高置信度会拉短 EKF；
>   需先 1m/s 标 flow 尺度（前向/横向分开）再提高权重。100Hz 需先试 control 100Hz +
>   EKF 50Hz + sync 50Hz，并盯 CAN TEC。
>
> - **PD 连测 3 次（2027-01-01 18:6x）**：`F1→B1→F2→B2→F3`（B 用于回起点，不重置 EKF）
>   F1 `TARGET` 5.218s、lat88、eyaw5、omega1209、TEC27；F2 2.586s、lat95、eyaw7、omega1078、TEC39；
>   F3 2.049s、lat45、eyaw7、omega1459、TEC111；B1 3.167s/lat56、B2 3.494s/lat58；final 都到点。
>   F3 后 TEC111 自动停止后续，reset 后 TEC0；missed 231→441 累积。**同 PD 前进 lat 45~95mm，
>   run-to-run 摆动差异大；TEC 连跑累积**；PD 38mm 不能当作稳定值。当前默认 PD，安全。
>
> - **PD 复测 1m（2027-01-01 18:5x）**：`TARGET` 2.373s、final 2/2、eyaw -1°；
>   sway `max|lat|=56mm, max|eyaw|=5°, max|omega|=1163`；max curr=780/680/741/760mA；
>   CAN1 TEC=61、missed=106；第一次 PD 为 38mm、本次 56mm，**同 PD 存在 run-to-run 摆动差异**；
>   已 reset，默认 PD。
>
> - **PD+FF 横向 PID 首测（2027-01-01 18:4x）**：KI 0.30、I 限 0.04m*s、vy D 0.35；
>   `TARGET` 2.818s、final 2/2、eyaw -1°；sway `max|lat|=55mm, max|eyaw|=6°, max|omega|=1187`；
>   max curr=817/797/718/788mA；TEC0、missed=128。PID 比 PI（63mm）好，但仍差于 PD（38mm），
>   且 TARGET 更慢；I 项在 1m/s 动态摆动下负收益。已恢复 PD（KI=0、vy D=0.35）并烧录。
>
> - **PD+FF 横向 PI 首测（2027-01-01 18:3x）**：`TARGET` 2.193s、final 2/0、eyaw 1°；
>   但 sway `max|lat|=63mm, max|eyaw|=4°, max|omega|=1105`（PD 基线 38mm/5°/993）；
>   max curr=726/716/780/826mA；CAN1 TEC=74、missed=98；PI（KI=0.70、无 vy D）横向明显变差。
>   判断：去掉 vy D 后阻尼不足 + 积分滞后；已恢复 PD（KI=0、vy D=0.35）并烧录，TEC 已 reset。
>
> - **回退 PD+FF + 横向 PI（2027-01-01 18:1x）**：用户决定不用 LQR；默认切回 **PD+FF**（yaw PD 保持，
>   前馈为 0 因为 yaw hold；x/y 梯形前馈）。横向位置改 **PI**：`KP=0.8, KI=0.70, I_limit=0.08m*s`，
>   暂不加 vy D；死区内 I 衰减 0.9/拍，防到点残余积分；纵向仍 `0.8*e_bx - 0.35*vx`。已编译烧录，
>   待车放回起点做 forward 1m A/B（对比 PD 2.287s/lat38mm）。v4 LQR 未跑、作废。
>
> - **RM 开源 LQR 调研（2027-01-01 18:2x）**：官方 `rm_chassis_controllers` 麦轮 = `OmniController` +
>   轮速 PID + 逆运动学 + 加速度斜坡 + 功率限制（README 明说 PID）；LQR 只在平衡 `balance.cpp`（10 状态）
>   和轮腿 `wheel_leg_chassis_public`（6 状态 + 腿长增益调度）；HNU/BUPT 麦轮也是轮速 PID。
>   结论：麦轮全状态 LQR 不是 RM 主流；本车 4 状态 LQR 缺模型/状态/功率限制，继续盲调 K 会一直互相打架。
>   详见 `Docs/RM_LQR_Research.md`。v4（去 LPF 保留 slew）已烧录，尚未跑。
>
> - **LQR 调参 v3（2027-01-01 18:1x）**：保留 LPF/slew，恢复 K_yaw=10.83/K_omega=1.97；`TARGET` 7.574s，
>   但 sway `max|lat|=65mm, max|eyaw|=21°, max|omega|=1560`（yaw 严重振荡），TEC0/missed347。
>   判断 LPF 相位滞后放大 yaw；v4 去掉 omega LPF、保留 slew，K 用 v1，已烧录待清场。
>
> - **LQR 调参 v2（2027-01-01 18:0x）**：默认 LQR；K_yaw 10.83→8.0、K_omega 1.97→2.5，LQR 加 omega LPF/slew/死区；
>   `TARGET` 3.307s（v1 13.5s 不进），final 0/0、eyaw -1°；但 sway `max|lat|=77mm, max|eyaw|=5°, max|omega|=1183`
>   （v1 23mm、PD 38mm）；max curr 601/645/789/643mA；CAN TEC=3、missed=150；EKF 0.999m / odom 1.01m。
>   已做 v3：保留 LPF/slew，恢复 K_yaw=10.83/K_omega=1.97，已烧录，待清场跑。
>
> - **PD 后退 1m 验证（2027-01-01 17:5x）**：`control move -1000 0`；`TARGET` 2.849s；final error -1/-3mm、
>   eyaw -1°；sway `max|lat|=47mm, max|eyaw|=4°, max|omega|=1022mrad/s`；max curr=592/939/645/786mA；
>   CAN TEC0、missed=132；EKF 0.032,-0.996（0.997m）/ odom -0.069,-0.998（1.000m）；实际距离待量。
>
> - **PD 刹车调参首测（2027-01-01 17:4x）**：D 0.20→0.35、减速段 `a=1.0`、前馈收尾 100→200mm；
>   `TARGET` 2.287s；final error 3/-2mm、eyaw -1°；sway `max|lat|=38mm, max|eyaw|=5°, max|omega|=993`；
>   max curr=688/887/680/731mA；CAN1 TEC=93、missed=103；EKF/odom≈1.001m；sway 基本没变，
>   brake 更快/没冲过目标（实际距离待量）；TEC 后已 reset。
>
> - **PD/LQR A/B（2027-01-01 17:3x）B=LQR+FF**：未 TARGET，active 13.46s 手动 stop；sway
>   `max|lat|=23mm, max|eyaw|=4°, max|omega|=1253mrad/s`（横向峰值比 PD 小、角速度更大）；
>   max curr=730/788/815/962mA；CAN1 TEC=51、missed=602；target 998,49，EKF 998,48，odom 991,128
>   （yaw EKF 5° / odom 10.8°）；位置 0/0 但 yaw/omega 不收敛。结论：LQR 横向略好但 TARGET 失败/角速度更差，
>   暂保留 PD+FF 默认；B 后已 reset，TEC0、默认 PD。
>
> - **PD/LQR A/B（22:3x）A=PD+FF**：`TARGET` 2.818s；sway `max|lat|=41mm, max|eyaw|=4°, max|omega|=988mrad/s`；
>   max curr=720/761/765/1057mA；TEC0；EKF missed=128；target 995,-91，EKF 998,-89，odom 989,-160
>   （odom yaw -17° vs EKF -5°，odom 位置约 1.00m）；B=LQR 待车放回起点/清场。
>
> - **PD/LQR A/B 准备（22:2x）**：实际 100.3cm 正常但有左右摆；LQR 可能改善 yaw/速度耦合型摆动，不保证根治机械侧滑。
>   已加 `sway: max|lat|/max|eyaw|/max|omega|` 峰值指标；LQR 位置模式复用同一梯形速度前馈（`rem<100mm` 收），
>   `control mode lqr|pd` 可切换；flow 暂关；已烧录。待车放回起点、清场后做 A/B。
>
> - **1m/s odom-only 复测（22:xx，用户确认电池 24V）**：`TARGET`，elapsed **3018ms**；control **loop=20ms/max=20ms**
>   （50Hz 正常）；target 722,-691，EKF 723,-688，odom 718,-708；error 0/2mm、eyaw -1°；max curr
>   841/719/692/771mA；CAN TEC0，missed137，flow 关闭 used=0；30.466V 未复现（motor query 3 返回 0）；
>   说明控制/odom 在 1m/s 可通过，yaw 极限环与 flow 高速欠计/前次 TEC 相关；实际距离待用户量。
>
> - **1m/s 调参后复测（22:0x，用户实测 1.25m）**：目标 1m，实际 **1.25m**；odom 终值 **1.241m**（准），
>   EKF 终值 **1.007m**（flow 高速欠计约 20%，EKF 被 flow 拉小）；在目标处 yaw 仍 143±2°、w ±0.3~0.7rad/s，
>   跑了 18.9s 仍未 TARGET（位置误差 0/0，但速度/姿态判据不满足），手动 stop。run 中 CAN1 TEC=52、EKF
>   missed=850、wheel_ok=0；ID3 母线电压读数 **30466mV**（此前 23.5V，异常；TEC104→52，待确认电池/供电）。
>   已做：临时关 flow 融合（先验证 odom 控制）、control 增加 `loop/max/omega_filt` 遥测；已烧录，待清场+确认电压后复测。
>
> - **1m/s 梯形前馈首测（21:5x）**：`control move 1000 0 30000`；EKF `wheel mps` 实测约 **0.99m/s**；
>   2.1s 时 pose 0.997m、error 6/12mm，3.52s 时 error 2/14mm，但 yaw 在 89~96.8° 振荡、w ±0.3~0.67rad/s，
>   **未进 TARGET**，4.12s 手动 stop（reason=USER）。odom y=1.235m vs EKF 0.998m（高速轮滑可能让 odom 偏大，
>   需用户实测 1m 实际距离确认）。max curr=733/855/1088/787mA，ID3 vbus 23497mV（静 23521，drop≈24mV），
>   CAN TEC0，EKF missed=186，flow used=1。原因：yaw/omega 死区 2°/0.2rad/s 形成极限环；位置前馈在
>   近目标未收掉，速度>30mm/s 进不了到位判定。已改：FF 在 rem<100mm 线性收掉；yaw 死区 0.5°/0.05rad/s、
>   kp=8/kd=2.5/LPF=0.5；已编译烧录，待清场复测。
>
> - **50cm 左移**：实际 49cm；EKF 494，odom 522；flow `sum_x=26786,sum_y=-2548` → 左向仅 403mm（偏小约18%，
>   需独立 lateral scale≈1.22）；前向漂移：target fwd 8.5、EKF 7.9、odom 1.8、flow 12.4mm，实际 10~20mm；
>   **EKF 测到约0.8cm不是0**，flow约1.2cm更接近；前向被 odom 拉低，待提高 flow 权重/切 6 状态速度 EKF。
>
> **2026-12-31 晚：光流轴标定 + 30cm 首次通过（先读这个）**：
> - 手持光流计（车不动）：前进 30cm `sum_x=+136, sum_y=+12679` → **forward=+flow_y**；
>   右移 19cm `sum_x=-4310, sum_y=+284` → **right=-flow_x、left=+flow_x**；两轴正交，**没有 28.5°**。
> - 配置：`FORWARD_SIGN=+1`、`LEFT_SIGN=+1`、`ROT_DEG=0`、`SCALE=2.0`、`FUSION=1`。
> - 30cm 验证：TARGET 4.995s；target `-286,-88`；EKF `-280,-86`；odom `-284,-86`；
>   error 6/0mm；yaw 保持；CAN 两路 TEC0；fresh0F；flow used=1。
> - 用户实测：**实际 30cm 正确、没有滑移、没有横向偏移**；车放在桌子边缘也没掉。
> - **50cm 对比**：flow fusion 开时实际 650mm、EKF 496、odom 656（flow 仍拉小）；关掉 flow
>   （odom-only）后 EKF/odom 493mm、实际 490mm，TARGET 5.2s/error 4/4mm，**odom-only 50cm 通过**。
>   当前 `BOARD_FLOW_FUSION=0`（已烧录）：control 用 odom-only，flow 仅监视；下一步先在 50cm
>   运动中同时记录 flow raw 与 odom 增量做尺度/时序拟合，再决定是否重新启用 flow。
> - **50cm 三组对照（用户实测）**：flow 关/odom-only 实际 50cm，EKF/odom 493；flow 开 scale 2.0
>   实际 65cm/EKF 496/odom 656；flow 开 scale 4.6 实际 60cm/EKF 494/odom 594。flow 在 50cm
>   累计位移仍偏小 15~25%，且已排除符号/轴向；当前保持 `BOARD_FLOW_FUSION=0`，flow 仅监视。
> - **安全教训**：这次 root 未提前告知就发 `control move`，车在桌边；以后任何运动命令必须先明确
>   告知用户并等待确认/清场，不得静默发车。
> - 下一步：在清空的地面跑 **1.5m** 复核 scale/flow，再重复 30cm、0.3→0.5m/s、5×1m。
>
> **2026-12-31 上午：Shell 整壳无回显根因已定位并修复（先读这个）**：
> - 复现：EKF 运行时连续 `help`/`ekf status`/`flow status` 压测，第 6 轮左右整壳无回显。
>   SWD 读到：PC 在 Idle，`USART1 SR=0xF8`（ORE+RXNE+IDLE）、`CR1=0x200C`
>   （RXNEIE=0）、`huart1.RxState=READY`、`gState=READY` → **RX 中断被 ORE 停掉**，
>   shell 卡在 `Board_Console_Read` 的 `xStreamBufferReceive(portMAX_DELAY)`；MCU 没死，
>   TX 正常。旧 `HAL_UART_ErrorCallback` 只在 `RxState==READY` 时重挂，但 ORE 标志未清，
>   重挂后会立即再进错误，最终留下 RXNEIE=0。
> - 修复（`BSP/Src/Board_Console.c` + `BSP/Inc/Board_Console.h`）：
>   TX 改 **4KB 环形缓冲 + 非阻塞 DMA**（`write` 只入环/启动，`TxCplt` ISR 续发下一块，
>   删除 1s mutex / 每 256B 等 2s 的同步 DMA）；RX 错误回调先清 ORE/NE/FE/PE 再重挂，
>   `RxCplt` 重挂失败时 abort+retry；USART1 IRQ 优先级 6→5（高于 CAN/DMA 的 6）；
>   新增 `console` 命令统计 TX/RX/drop/ore/err/rearm_fail。
> - 注意：RX StreamBuffer 保持 256B；试过 1024B 导致上电 `vApplicationMallocFailedHook`
>   （FreeRTOS heap 紧张），已改回 256B；TX 环是静态 BSS，不占 heap。
> - 验证：修复后同样压测 15 轮 `bad=0`；`console`：tx=47580B / rx=498B /
>   drop=0 / ore=0 / err=0 / rearm_fail=0；EKF 运行中两路 CAN TEC0；构建
>   `text 140600 / data 41100 / bss 66248`；已烧录，`EKF stop`、`control IDLE`、车未动。
> - 仍需注意：DAP 的 COM8 之前也出现过整壳无响应后重插恢复；本次已定位 MCU 侧 RX 根因，
>   但若再次无回显，优先看 `console` 计数和 SWD（`RxState/CR1/SR`）。CH340 仍未接。
>
> **2026-12-30 最终收工状态（先读这个）**：
> - **电机映射**：3/4 号对调后 `FL=ID1、FR=ID2、RR=ID4、RL=ID3`；物理
>   **CAN1=ID1+ID3（左前+左后）、CAN2=ID2+ID4（右前+右后）**，两路 1Mbps、各 60Ω。
> - **EKF 已重构为 3 状态位置 EKF `[x,y,yaw]`**（`Model/KF/inc/mecanum_pos_ekf.h`）：
>   四轮里程计位置增量预测、LC307 光流位置增量观测、HWT101 yaw；**不再有 vx/vy 速度状态**，
>   缺轮时位置保持，不再用旧速度积分。`vx/vy` 仅由 odom/光流滤波给控制 D 项。
> - **光流**：USART6（PC6/PC7，CN9）、19200；实测离地高度 **6.164cm**；轴向实测
>   **flow_y=车体向前、flow_x=车体向右**（`+flow_y`、`-flow_x`）；`BOARD_FLOW_SCALE=2.9`。
> - **标定数据**：10cm 实际 **101mm**（EKF≈92，odom≈126）；1.5m 实际约
>   **2060mm**、odom≈**2030mm**、EKF(scale=2.1)≈**1490mm**，因此把 flow scale 改为 **2.9**；
>   1.5m 最终 `TARGET` 11.26s，error 6/1mm，yaw 135° 保持；CAN 全程 TEC0；
>   后轮 ID3/ID4 仍间歇缺 fresh（`missed` 503，fresh 03/0B），但不再导致 EKF 过冲。
> - **最新构建**：`text 139784 / data 41100 / bss 62376`，无 warning；已合并
>   `shell-fs-dev` 的 LetterShell FatFs 命令/编辑器（305 主机测试通过）。
> - **烧录状态**：DAP 重插后 **`8bce375` 构建已烧录成功（Verified OK）**；上电 `can` 两路
>   TEC0，`flow` ready/valid，EKF 默认停。**`BOARD_FLOW_SCALE=2.9` 尚未实车验证**。
> - **Shell FS**：代码已上板；当前 SD `SD CD=yes init=no`、`sdmount` 返回 `f_mount=1`，
>   所以 `pwd/mkdir/touch/write/append/cat` 都只能报 "SD not mounted"；**未完成实机 FS 测试**，
>   需检查 SD 卡/卡座后 `sdmount` 再测。
> - **下一步（明天）**：先 `ekf start`/`can` 确认 scale=2.9 后跑 10cm → 1.5m/30cm 复测；
>   之后查后轮回包、光流 y 轴/lateral、odom 打滑、速度偏慢（1.5m 用 11.3s）；车未摆正时
>   `control move` 只保持起点 yaw，不会自动回正；SD 修好后测 `mkdir/touch/write/edit`。
> - 车当前保持停止；`control IDLE`、EKF 停；未再发运动命令。
> 完整记录见 [Docs/Handoff_2026-12-29.md 第 11/12 节](Docs/Handoff_2026-12-29.md)。
> - **3/4 号电机装反（用户确认）**：3 号现在左后(RL)、4 号现在右后(RR)；软件映射改为
>   `ID_RR=4、ID_RL=3`，物理 **CAN1=ID1(FL)+ID3(RL)，CAN2=ID2(FR)+ID4(RR)**（轮位即左/右分）。
>   注意：早期“1,4 在 CAN1”是装反前/接线误记；实测 1,3 在 CAN1、2,4 在 CAN2。
> - **双 CAN 实测**：CAN1/CAN2 均 1Mbps、各 60Ω；`can` 两路 TEC=0/REC=0/LEC=0/BOFF=0；
>   `motor query 1..4` 全部应答；EKF 8s `updates=427 missed=0 fresh=0F wheel_ok=1`，
>   yaw=128.18°/odom=127.73°/gyro=128.19° 一致；TXQ high=5/full=0。此前 CAN1 bus-off 由
>   接线/极性引起，改好后消失；`TXQ` 改为每路独立 128 帧（CAN1 故障不再堵 CAN2）。
> - **光流已改 USART6（PC6/PC7，CN9）**：`flow status` ready=1/valid=1，约 50Hz，
>   `csum_err=0/fmt_err=0`，`config_try=0`；x/y 符号、比例、高度未标定。
> - **几何更新**：`BOARD_TRACK_WIDTH_M=0.215`、`BOARD_WHEELBASE_M=0.1215`（21.5/12.15cm）。
> - **control hold 注意**：车被举起时跑过一次 yaw hold，`target=-136/pose=-123/error=-13°`，
>   输出 `w=-1000mrad/s`，四轮空转；已 `control stop`+`ekf stop`、四轮 disable，之后未再动。
>   举车时轮子无地面反力，yaw hold 不能作为有效测试；HWT101/EKF yaw 在载车 20s 内从
>   -139°→-156° 的漂移/闭环不收敛需放回地面复测。**车未落地/未清场前不要再跑 control**。
> - **待做**：车放地面后复测 `control hold`（yaw 方向/零漂/符号）→ 0.3m/s 1×300 → 1×1m →
>   5×1m → 0.5m/s；若后轮位置仍间歇缺拍（此前 trace 07/03），再查 ID3/ID4 回包/供电。
> - **子智能体 `shell-fs-dev` 正在做** LetterShell FatFs 新命令（mkdir/touch/cat/write/edit
>   简单文本编辑器）；完成后 root 复核/编译/上板。
> - 用户约束不变：最终 0.5m/s 不降、当前临时 0.3m/s、PD+FF 默认、ID1/ID2 反馈关闭、
>   EKF 精度优先、`control test`/`move` 120s。

> **99d516b 之后的诊断版，已编译和离线验证，未上车**。见 [定位文档第 4 节](Docs/Localization.md)。
> - 方波第 4 段报 EKF 有两类可复现的路径。起步或停车后的预检只缺一拍就会返回 -2，尚未启动该段。
>   进入运行循环后，快照读取失败、未使能、无效会直接停车，连续缺轮达到 500 ms 也会停车。
>   旧数据缺少阶段和连续缺轮时长，暂时无法判定当时是哪一种。
> - 新增 `control trace` 和测试失败阶段。每轮 fresh 和位置从同一份查询前快照读取。
>   保留 50 Hz、PD+FF、临时 0.3 m/s、500 ms、ID1/2 可选 ACK，未改 CAN 驱动或自动重试。
> - 诊断版 + 120s 段超时: text 126668 / data 41100 / bss 51960。**已合入并本地提交 `c011aaf`**；GitHub push 因网络 reset 暂未成功（待重试）。本机无 Horco DAP、COM8 为空，**未烧录/未实车**。
>   接车清场后先测 1×300 mm，停车后在复位或下一条运动命令前保存 `control test status`、
>   `control trace`、`control status`、`ekf status`、`can`，再决定下一步。

> **2026-12-29 最新交接状态（先读这个）**：完整版见 [Docs/Handoff_2026-12-29.md](Docs/Handoff_2026-12-29.md)。
> - 用户当前要求：**先不用 LQR，改用 PD+前馈（yaw PD+前馈）先测 EKF 精度**；最终底盘速度
>   仍 **0.5m/s 不降**，当前为定位问题**临时降到 0.3m/s**；ID1/ID2 反馈关闭（ID3/ID4 开）。
> - 已修：4 号驱动板/终端/bus-off；2/4 单轮 bench 确认能接收执行；CAN TX 队列 128 + TXQ 诊断，
>   `full=0/add_fail=0/txerr=0`、TX 完成中断及时；SerialShell 键盘问题（`7e6b59e`）。
> - 当前固件：50Hz 控制/EKF、PD+FF、临时 0.3m/s、800rpm、ACC=0+8000rpm/s 斜坡、
>   EKF 异步查询、yaw 25°/500ms 保护、死区/LPF/斜率（详细参数见交接文档）。
> - 已验证：0.3m/s PD 1×300 前 3 段完成，TEC=0；中止时位置误差 5/6mm、yaw 0°，第 4 段
>   EKF abort；0.5m/s PD 1×300 曾 TARGET 14mm/TEC0；1×1m 位置到 7mm 但 timeout。
> - 未解决（按优先级）：① 0.3m/s 第 4 段 EKF abort（TEC=0，missed 542，疑 wheel_ok 短暂丢）；
>   ② 0.5m/s 运动 TEC 112~164（ACK/bit 类，队列已排除；0.3m/s TEC=0）；③ 5×1m 精度未完成；
>   ④ 100Hz 仅 hold 不 abort（TEC 141），运动未过；双 CAN 未改线。
> - 当前板子：`control stop`、`ekf stop`、四轮 disable、`TEC=0`，无测试在跑；构建
>   `text 125344 / data 41100 / bss 50840`（99d516b 时；诊断版见上 126668）；工作区 clean。
> - 下一步：先在 0.3m/s 采集定位检查记录，完成 1×300/1×1m/5×1m；
>   再查 0.5m/s TEC（单轮 bench 1..4、终端 60Ω、1/2 反馈对比）；最后双 CAN/100Hz。

- [x] 用户提供三阶段目标并创建本文件。
- [x] 已熟悉工程结构、任务模型、BSP/驱动库、构建方式（2026-12-21）。
- [x] 已阅读比赛规则 docx 并提炼硬约束（见上）。
- [x] 2026-12-21 已从嘉立创 EDA 工程「智慧农装」读取核心板/底板网表，产出
  [Docs/HardwarePinout.md](Docs/HardwarePinout.md)：DDR4 260P 逐针接口、MCU 100 针全表、
  底板端子/排母/电源与 TOF 口说明。
- [x] 2026-12-21 已按 HardwarePinout.md 同步 `.ioc` / `Core/` / BSP：CAN1_TX=PD1、
  LCD DC/RST/BL=PC4/PC5/PA6、PB0 输出移除、新增 KEY1~3/LED2/LOAD_CN5~8、补齐 SPI1_TX DMA；
  详见 [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md)。
- [x] 工程恢复干净构建，无 warning / error（text 268696、data 41240、bss 47760）。
- [x] 已提交一版 git（中文提交信息，见 `git log -1`）。
- [x] 2026-12-25 添加核心板 LED 闪烁测试 [Test/led_blink](Test/led_blink/README.md)：
  裸机（无 HAL/RTOS）配置 PC13=LED2，以 1Hz（500ms 亮/500ms 灭）闪烁；编译通过
  （text 816 / data 12 / bss 1564）。
- [x] 2026-12-25 **LED 测试已上板验证**：ST-Link（V2J37S7）烧录 `Verified OK`；SWD 读
  `GPIOC->ODR`（`0x40020814`）多次采样在 `0x00000000` / `0x00002000`（bit13）之间变化，
  确认 PC13 翻转；目标复位运行中（随后已重新烧回主固件）。
- [x] 2026-12-25 **主固件上板**：烧录 `build/Mangguo.elf`（ST-Link，`Verified OK`）。
  - USART1 / CH340（COM17，115200 8N1）LetterShell 正常：`help`、`heap`、`can`、`sdinfo` 有响应。
  - SWD 读到 `GPIOA->ODR=0x50`（PA4=CS 高、PA6=背光=1）、`GPIOC->ODR=0x30`（PC4=DC=1、
    PC5=RST=1）；`s_lcd_idle`、`s_bar`、`s_heap_label`、`s_sd_label` 非空，说明 LCD 初始化与
    LVGL UI 对象已创建；**屏幕显示效果待用户目视确认**。
  - `can`：`CAN1 started, ESR=0`，TEC/REC/LEC/BOFF=0。
  - `sdinfo`：`SD CD=yes init=no`，`sdmount` 返回 `f_mount=3`（FR_NOT_READY）；SDIO 初始化待查
    （可能卡未插好/卡座/卡本身问题，需结合实物确认）。
- [x] 2026-12-25 屏幕旋转 90°：横屏 **160×80**、偏移 1/26，LVGL 横屏布局（标题/副标题居中、
  进度条、SD/heap 底栏左右）。实机确认 rotation 1（MADCTL 0x68）上下颠倒，已改为
  **rotation 3（MADCTL 0xA8）**（即再转 180°），用户确认方向正常；已重新编译并烧录
  （`Verified OK`），PA6 背光/UI 对象正常，shell 正常。
- [x] 2026-12-25 屏幕条纹/黑斑排查：用户反馈处理板子时出现条纹+大块黑斑；已通过 `lcdtest`
  纯色/彩条/SPI 分频诊断排除软件（详见 [BSP/README.md](BSP/README.md) 屏幕/LVGL 节）。
  用户最终确认**面板一半损坏、无法修复**，保留好的一半使用。
- [x] 2026-12-25 **半屏大肥鱼 logo + 停用 LVGL**：
  - 最初源图 `资料/肥鱼图.png` 最左侧正面视图（x=81..450, y=97..595），补 499×499 后缩到
    80×80；后来用户改指定 **`资料/肥鱼图2.png`**（486×486 方图）直接映射到 80×80（当前）。
    生成脚本 [Tools/make_fatfish_logo.py](Tools/make_fatfish_logo.py)，预览
    [Docs/Board_Logo_preview.png](Docs/Board_Logo_preview.png)，数据在 `BSP/Src/Board_LogoImage.c`。
  - 新增 `Board_Logo`（黑底 + 80×80 logo）与 `Board_Lcd_DrawImage`；`App.c` 不再创建
    `lvgl` 任务，改为 `logo` 任务（画完退出）；`Board_Lvgl.c`/LVGL 库无调用者，链接器已移除
    （`nm` 无 `lv_*`/`Board_Lvgl` 符号）。
  - 当前默认 `BOARD_LOGO_SIDE=0`：logo 画在**左侧** `(0,0)..(80,80)`，其余区域**涂黑**；
    `BOARD_LCD_Y_OFFSET=23`（原 26 -3，整体上移 3 px）；Shell `logo [left|right|both]` 可切换；
    `lcdtest` 保留作纯色/彩条/棋盘格/方向角标/分频诊断。
  - **右半屏硬件拉扯**：同一张图 `logo left` 正常、`logo right` 拉伸变形，确认右半屏坏了；
    所以默认放健康左半屏（`BOARD_LOGO_SIDE=0`），不要放右侧。
  - 编译：text 83988 / data 41092 / bss 7668（LVGL 移除前 270944 / 54488）；ST-Link 烧录
    `Verified OK`；`heap` 空闲 27816 字节（此前约 15424）。
- [x] 2026-12-25 **屏幕颜色/反显修正**：用户反馈“背景是白色，屏幕上是黑色”。执行
  `lcdtest fill white` 实测全黑，确认 `BOARD_LCD_INVERSION=0x21`（INVON）反了；改为
  **0x20（INVOFF）**；`Board_Logo_Show` 背景后来随图2改回黑色（见下）。已编译烧录 `Verified OK`。
- [x] 2026-12-25 **方向确认测试**：用户反馈不清楚屏幕方向，要求 `(0,0)` 黑、对角白、其余蓝。
  新增 `Board_Lcd_FillRect` 与 `lcdtest orient`：蓝底 + 逻辑 `(0,0)` 黑 20×20 + 对角
  `(159,79)` 白 20×20（当前横屏 160×80）。用户确认**白色在右下** → 当前横屏坐标方向正确
  （左上=0,0，右下=159,79）。
- [x] 2026-12-25 **图2 映射左上 + 其余黑**：按用户要求把 `资料/肥鱼图2.png`（486×486）直接
  映射到 80×80 RGB565，放在左上 `(0,0)..(80,80)`，其余区域涂黑；`BOARD_LOGO_SIDE` 由 2 改为
  **0**（左上），`Board_Logo_Show` 背景由白改回黑。已重新生成 `Board_LogoImage.c`、编译
  （text 83988 / data 41092 / bss 7668）并烧录 `Verified OK`。
- [x] 2026-12-25 **图2 头发偏暗修正 + logo 默认侧修正**：用户反馈头发蓝但在屏上像黑色。
  颜色测试：`lcdtest bars` 顺序正常（白黄青绿品红红蓝黑）、`lcdtest fill blue` 整屏蓝，证明
  反显/颜色顺序已正确，不是反了；用户确认轮廓完整、只是头发深蓝偏暗。生成脚本对图2 做阴影
  提亮（gamma 0.65）和饱和度 ×1.2，头发蓝色均值由约 (80,102,154) 提到 (114,138,190)。
  同时修正 `logo` 命令无参数时默认应为 `BOARD_LOGO_SIDE` 而不是 both。重新生成、
  编译（size 不变）并烧录 `Verified OK`。
- [x] 2026-12-25 **图2 移到右侧 + Y 偏移调整**：`BOARD_LOGO_SIDE` 0→**1**（右侧），logo 画在
  `(80,0)..(160,80)`，其余涂黑。先按“+3”把 `BOARD_LCD_Y_OFFSET` 26→29（下移），用户纠正
  “是向上移 3”，改为 **23**（26-3，上移 3 px）；重新编译并烧录 `Verified OK`。
- [x] 2026-12-25 **右半屏拉扯诊断**：用户反馈右侧图2 有拉扯感。用同一固件执行 `logo left` 对比，
  用户确认**左边正常、只有右边拉扯** → 不是缩放/偏移，是**右半屏硬件损伤**。默认改为
  `BOARD_LOGO_SIDE=0`（左侧健康半屏），Y 偏移保持 23；左图正常。右半屏无法软件修复。
- [x] 2026-12-25 **1 GB microSD 卡 + FatFs 修通**：用户装入 1 GB 卡。初期 `sdmount` 失败；
  排查发现 SDIO DMA 每块收尾剩 4 个 word（读 NDTR=4、FIFO 残留 16B；写 NDTR=4、DCOUNT=16）。
  对照 **RM0090 31.3.2** 确认根因：SDIO DMA 必须用 **`PFCTRL=1`（SDIO 作流控制器）+ 4-beat 突发**；
  HAL 默认用 DMA 流控（PFCTRL=0）时 SDIO 半满请求会提前停。`Core/Src/sdio.c` 的 RX/TX DMA
  改为 `Mode=DMA_PFCTRL`、FIFO ENABLE/FULL、`MemBurst/PeriphBurst=INCR4`，4-bit/24MHz；
  `Board_Sd` 改用 `HAL_SD_ReadBlocks_DMA/WriteBlocks_DMA`；`sdmount`/`sdtest`（38B）通过。
  同时保留 `MX_DMA_Init()` 早于 `MX_SDIO_SD_Init()`、`HAL_SD_MspInit` 先开 DMA2 时钟、
  DMA2 Stream3/6 中断优先级 5（高于 SDIO 6）的修正。**当前是纯 DMA，无需 CPU 补尾字。**
  注意：只按 1 块（512B）调用 DMA；多块 DMA 未启用/未验证。
- [x] 2026-12-25 **日志工具函数 + SRAM 环形缓冲**：新增 `BSP/Src/Board_Log.c`、
  `BSP/Inc/Board_Log.h`、`BSP/Src/Board_ShellLog.c`、`Docs/Logging.md`：
  - 32 KB 主 SRAM 环形缓冲，`Board_Log_Write/WriteText/WriteSensor` 短互斥入队；满则丢弃计数；
  - 低优先级 `log` 任务（prio 1，2048 字）4 KB 批量写 FatFs，`LOGxxxx.BIN` 每 4 MB 分段，
    每 16 KB 或 flush 时 `f_sync`；新开机扫描最大编号新建文件；
  - 12 字节记录头（magic `0x4C47`/version/type/timestamp_ms/length/flags）+ payload；
    `Board_Log_ReadFile()` 回读；Shell `log info/write/flush/ls/dump/bench`；
  - 上板验证（**纯 DMA**）：`sdtest PASS (written=38 read=38)`；`log write dma test` →
    `LOG0003.BIN` 20B、`log dump` 正确；`log bench 300` 接受 300 / 丢弃 0；
    `log bench 1000` 接受 927 / 丢弃 5548B（4kHz 突发下环满）、`LOG0003.BIN` 93272B。
- [x] 2026-12-26 **日志 CPU 占用实测 + 100Hz 控制余量**：开启 FreeRTOS run-time stats
  （`configGENERATE_RUN_TIME_STATS=1`、`configUSE_TRACE_FACILITY=1`，DWT CYCCNT 168MHz 时基，
  新增 `BSP/Src/Board_Perf.c`）并加 `cpu [ms]`、`lograte [hz] [seconds]` 命令：
  - 空载 `cpu 2000`：CPU busy 0.1%（IDLE 99.9%）；
  - `lograte 100 5`（500 条 × 76B，38KB）：shell 0.1%、log 0.2%、IDLE 99.5% → **CPU busy 0.5%**；
  - `lograte 500 5`（2500 条，228KB）：shell 0.7%、log 1.1%、IDLE 98.0% → **CPU busy 2.0%**；
  - 同速率串口 115200 发 64B/条约占 56% 带宽/每帧阻塞 5.6ms（加 12B 头约 66%），无法承载全量；
  - 结论：100Hz LQR/EKF 周期 10ms，日志 0.5% CPU 且 `log` 任务优先级 1（控制/EKF 应 ≥4），
    不会成为瓶颈；控制任务中不要调用 `FlushWait`/`f_sync`，只调用非阻塞 `Board_Log_WriteSensor`。
  - 编译：`text 91736 / data 41092 / bss 46568`；heap 空闲 19248B；无 warning。
- [x] 2026-12-26 **LC307 光流模块驱动 + USART3 接入**：按用户提供
  `资料/光流计/WHEELTEC LC307光流模块附送资料`（手册 UP-FLOW-LC-307 V1.1、配置表
  `U30_Flow_sensor_cfg-60hz.c`、STM32F4 官方例程）核对实际协议：
  - UART **19200 8N1**、50 Hz、14 字节帧：`FE 0A`、`flow_x/y` int16 小端、
    `timespan_us`、`ground_distance`（预留，实测 999）、`valid/quality`（0 或 0xF5）、
    `version`、`[2..11]` XOR、帧尾 `0x55`；与旧 F570 资料（`bufcount`/`0xAA`）不同；
  - `Drivers/LC307/{inc,src}`：纯 C 解析器 + 162 组寄存器配置命令构造（不依赖 HAL/RTOS）；
    新增 `Drivers/LC307/README.md`，更新 `Docs/OpticalFlow_LC307.md` 为实料版本；
  - `BSP/Src/Board_Flow.c` + `BSP/Inc/Board_Flow.h`：绑定 **USART3（PD8/PD9，CN10）**，
    19200；RX 中断只写 StreamBuffer；`flow` 任务（prio 2、1024 字栈）先监听 1.5s，
    无帧则发 `0xAA→0xAB→0xBB×162→0xDD` 配置，失败 1s 重试；无数据 2s 重新初始化；
    `USART3_IRQHandler` 定义在 `Board_Flow.c`；快照互斥量整块拷贝；
  - `BSP/Src/Board_ShellFlow.c`：`flow status|test [ms]|init|decode <28 hex>`；
  - 验证：离线合法帧 `flow decode FE0A0100FEFF204EE703F5017E55` → `frames=1`、
    `x=1 y=-2 wx=0.005 wy=-0.010 rad/s q=245 valid=1 t=20000us dist=999 ver=1`；
    错帧尾被拒（`fmt_err=1`）；构建 `text 95688 / data 41092 / bss 46696`，heap 空闲 14640B，
    无 warning；上板 `flow status` 未接模块时 `ready=0`、`config_try` 递增（正常重试）；
  - **待接线**：把模块接 CN10（+5V、GND、模块 TX→PD9/RX3、模块 RX→PD8/TX3），上电后
    `flow status`/`flow test 1000`；若实际接 CN2(UART4)/CN9(USART6) 则需改绑定。
- [x] 2026-12-26 **HWT101 实时接入 + 电机/传感器自动台架测试**：
  - `BSP/Src/Board_Imu.c` + `Board_Imu.h`：USART2（PA2/PA3，U14）115200 8N1；RX 中断只写
    StreamBuffer，`imu` 任务（prio 2、512 字栈）解析 HWT101 并发布互斥量快照
    `Board_Imu_Snapshot_t`；`USART2_IRQHandler` 定义在 `Board_Imu.c`；无数据 3s 标记不 ready。
  - `imu` 命令：`test`（离线 +90°/1000dps）、`decode <22 hex>`（修复 LetterShell 8 参数上限，
    改为连续 22 个 hex）、`status`/`live [ms]`（实时）、`init`（重新初始化 USART2）。
  - `bench` 命令（`Board_ShellTest.c`）：`bench sensors [ms]` 同时采样 LC307 + HWT101，
    输出帧率/质量/校验错误/PASS/FAIL（未 ready 时最多等 6s）；`bench motor <id> [rpm] [ms]`
    自动 enable→speed→query→stop/disable，默认 60 rpm/1s，rpm ±1..600，查询后用
    `ack_fresh` 给出 reply/PASS/FAIL；执行前需确认机构安全。
  - 验证：构建 `text 99852 / data 41092 / bss 46792`，无 warning；当前板子未连接
    （COM18/ST-Link 均未枚举），实机 `imu`/`bench` 结果待上板后补测；离线 `imu test/decode`
    与 `flow decode` 的解析逻辑已自测。
- [x] 2026-12-27 **100Hz 麦轮里程计 + HWT101 EKF（光流未接）**：
  - `Model/KF/inc/mecanum_ekf.h`、`src/mecanum_ekf.c`：纯 C99；X 型麦轮正/逆运动学、
    中点积分里程计、6 状态 EKF `[x,y,yaw,vx,vy,omega]`；轮速 `[vx,vy,omega]` 与
    HWT101 `omega/yaw` 作为测量（yaw ±π 包裹）；5.18 减速比/65536/轮径已含在换算里。
  - `Board_Config.h`：增加车宽 0.20912 m、车长 0.1214 m、轮径 0.077 m、5.18、65536、
    ID 映射（FL1/FR2/RR3/RL4）及轮向/陀螺仪方向符号宏（默认 +1，实车标定）。
  - `Board_Motor`：4 个 Emm42 共享实例；`Board_ShellTest` 的 `motor`/`bench motor` 改为
    共用，避免同一 ID 重复注册。`App_Init()` 启动 CAN 后注册 4 电机。
  - `Board_Localization`：`ekf` 任务（prio 4、1024 字栈、100 Hz）；最终为每拍 4 位置 +
    10Hz 电流查询，轮速由位置差/实际采样间隔；位置差→纯里程计，HWT101→EKF 陀螺仪；
    失败 1 s 重试；互斥量发布快照；`ekf stop/start/reset`。
  - `Board_ShellEkf`：`ekf status/reset/start/stop`；`Docs/Localization.md`。
  - 主机仿真 `Model/KF/test/test_mecanum_ekf.c`（35 s，轮速噪声、左右 1% 打滑、陀螺偏置/
    噪声、yaw 跨 ±π）：纯里程计 pos RMS **0.354 m**/yaw **11.80°**；纯陀螺 yaw **0.56°**；
    EKF pos **0.0132 m**/yaw **0.14°**/v **0.011 m/s**（仿真，非实车）。
  - 构建 `text 112500 / data 41092 / bss 47256`，无 warning。
  - **上板（2026-12-27，远程 CMSIS-DAP）**：识别到 Horco CMSIS-DAP v2（VID:PID `0xFAED:0x4870`，
    serial `700414658454`，自带 UART=COM8）；`flash.sh -i cmsis-dap --no-build` 修正 MSYS
    `/mnt/<drive>` 路径后烧录 `Verified OK`。`heap` 空闲 **7784 B**；HWT101 `imu status`
    ready=1、csum_err=0（无 EKF 查询时）；`flow` 未接 ready=0。
  - **实测问题与修正**：`ekf` 上电自动查询时无电机应答/CAN 错误被动，`ekf` 任务约 **60.2% CPU**，
    同时把 `imu` 任务饿到出现 checksum 错误；改为 **默认 `BOARD_EKF_AUTO_START=0`**、
    查询失败 1 s 重试后，`cpu 1000` 为 **CPU busy 1.9%（ekf 0.3%）**、11 s 内 `imu` csum_err=0。
    手动 `ekf start` 但无电机时约 **CPU busy 8.3%（ekf 6.4%）**，所以默认关闭；
    接好 4 电机后再 `ekf start`；当前 `can` 无 TX 时 REC=255/LEC=1（总线无电机/终端，待接车）。
  - **四轮动作实测（2026-12-27 第二轮）**：2/3/4 上电后四个电机全部应答（ID1/2/3/4 `en=1`、
    23.5V 左右）。**发现右侧 FR=ID2、RR=ID3 电机正转方向与左侧相反**：原始“四轮 +80rpm”
    时电机计数全为正，但 HWT101 yaw 从 133° 变到 -168°（约 +59°，原地逆时针转）；把右侧
    两轮命令取反后重测：
    - 前进：yaw 152.30°→150.62°（-1.68°）；
    - 后退：143.52°→145.56°（+2.04°）；
    - 左移（raw FL1-/FR2-/RR3+/RL4+）：145.56°→143.55°（-2.0°）；
    - 右移（raw FL1+/FR2+/RR3-/RL4-）：143.55°→143.20°（-0.35°）。
    已把 `BOARD_WHEEL_SIGN_FR/RR` 改为 **-1.0f**；四轮计数方向与命令一致；停止后复查四轮
    speed=0。物理“前进/左移”方向是否正确需用户目视确认（yaw 已基本直）。
  - **用户确认方向定义（2026-12-27）**：前进时所有轮方向为正；**FL=ID1 正、FR=ID2 负、
    RR=ID3 负、RL=ID4 正**。与配置 `BOARD_WHEEL_SIGN_FL/FR/RR/RL = +1/-1/-1/+1` 一致。
    Shell `motor speed` 是原始电机方向：前进时 `FL1 + / FR2 - / RR3 - / RL4 +`。
  - **EKF 已跑通（2026-12-27 第三轮，位置查询模式）**：每拍只查 4 个位置 `0x36`，电流
    10Hz 查 `0x27`，轮速改为**位置差/实际采样间隔**；修复 CAN 丢帧时用固定 10ms dt 放大
    速度的问题（间隔 >100ms 跳过轮速更新）。实测 `ekf start` 后 `wheel ok=1`；80rpm、
    1.2s 四向（轮序 FL1/FR2/RR3/RL4）车体系位移：
    - 前进 `1+ 2- 3- 4+`：EKF +0.117m / 侧 +0.008m，odom +0.115m / -0.004m，missed=0；
    - 后退 `1- 2+ 3+ 4-`：EKF -0.114m / +0.013m，odom -0.114m / +0.002m，missed=0；
    - 左移 `1- 2- 3+ 4+`：EKF 前 +0.006m / 侧 +0.115m，odom -0.013m / +0.114m，missed=100；
    - 右移 `1+ 2+ 3- 4-`：EKF 前 +0.013m / 侧 -0.114m，odom -0.007m / -0.115m，missed=0。
    CAN 最终 `TEC=0~8`；`text 110148 / data 41092 / bss 47256`。EKF 与纯里程计差约 1cm 级；
    这是短距离、无打滑地面结果，继续验证长距离/原地转/地毯。此前 EKF 失败原因是每拍
    12 帧查询 + 速度测量在 CAN 丢帧时放大误差；已由位置查询+实际 dt 修复。
  - 仍待实车：长距离/原地转/地毯、轮径/轮心距精确标定、光流接入、CAN 线束/终端复核。
- [x] 2026-12-27 **SerialShell 串口终端（子智能体交付）**：`Tools/SerialShell/`，Python 3 +
  Tkinter + 随附 pyserial；每键立即发送，Tab=`09`、Backspace=`7F`、Delete=`ESC[3~`、
  方向键=`ESC[A/B/C/D`、Enter 仅 CR；ANSI 清屏/颜色/滚动/日志/复制粘贴。49 项测试 + smoke
  全过；主智能体用其 SerialLink 在真实 COM8 验证 Delete（`helpp`←Delete→`help`）和 Tab
  （`im`→`imu`）。启动 `Tools/SerialShell/start_serial_shell.bat`；详见 README/TEST_REPORT。
- [x] 2026-12-27 **Emm42 多机同步控制（板级 + 台架）**：新增 `Board_Motor_SetWheelRpmSync`
  （轮序 FL/FR/RL/RR、轮端 rpm、轮向符号、逐轮 `sync=1` 并等 `F6/02` ACK 后才广播
  `FF 66`；任一 ACK 失败不触发）、`Board_Motor_EnableAll/StopAll`；Shell 新增
  `bench move <fwd|back|left|right> [rpm] [ms]`、`bench trigger [0..255]`、
  `motor speed <id> <rpm> [acc] [sync]`。
  - 单电机同步已验证：`motor speed 1 80 10 sync` 得 `ack=F6/02`，`bench trigger 1`
    后位置/速度变化，`bench trigger 0` 也能触发；`motor stop 1` 停止。
  - **四轮 `bench move` 暂被 CAN 长帧丢包阻塞**：enable/sync 速度帧（DLC5/7）在
    TEC 126~182 时丢失，`bench move` 报 `sync ACK/trigger failed (no motion)`、位置不变；
    只有绕过 ACK 的一次试验出现仅 ID2 转（已恢复 ACK 门禁）。位置查询 DLC2 仍稳定
    （EKF missed=0）；需先查 CAN 120Ω 终端/线束/电机电源。
  - 远程 CMSIS-DAP 烧录 2MHz 曾卡住，`flash.sh --speed 500` 可恢复（本次用 500k 烧录）。
  - 构建 `text 112500 / data 41092 / bss 47256`。
- [x] 2026-12-27 **直行/横行 LQR + 控制任务（用户确认场景：基本不拐弯、跨垄横移、保持 yaw）**：
  - `Model/Lqr`（子智能体 `lqr-model-dev`）：内环状态 `[vx,vy,yaw,omega]`、输入
    `[vx_cmd,vy_cmd,omega_cmd]`；一阶执行器 tau=0.10s、DARE `Q=diag(25,25,200,10)`、R=I；
    默认 `K_v=3.1648428`、`K_yaw=12.353309`、`K_omega=2.3140104`；外环位置 P kp=2.5；
    限幅 0.4/0.4/1.5。主机 100Hz 仿真：API 32/32、9 场景×5 种子、速度模式、K=0 对比
    全部 PASS（直行 0.6m 位置 0.89mm/yaw 0.04°；横移 0.35m 0.69mm；初始 yaw 28.65°
    可恢复；yaw 扰动恢复 0.32s）。详见 `Model/Lqr/README.md`。
  - `Board_Control` 控制任务（prio 5、768 字；50Hz）+ `control status/stop/hold/move/vel`；
    启动预检四轮 enable + 零速 sync ACK；控制循环 50Hz 不等 ACK；合成轮速超 600rpm 按比例
    缩放；`move` 到位/超时自动停，`vel` 超时停。EKF 查询 15ms/100ms 重试、wheel_ok 允许
    500ms 丢失；控制发送失败下一拍重试（不立即 abort）。
  - **实车修正**：HWT101 的 yaw/omega 正方向与 LQR 的 CCW 约定相反（raw 四轮 +40 时
    HWT101 yaw +16°，物理上左前/右后反向 = CW）；**用户已确认 HWT101 确实装反/反了**；
    `BOARD_IMU_YAW_SIGN/OMEGA_SIGN` 改 **-1**。
  - **指令应答反馈**：用户确认为减少 CAN 占用，主动关闭了部分电机的指令应答（Emm42 协议层
    `F6 02`），不是 CAN 链路层 ACK；实测 ID2（FR）=00/00 但执行，ID1/3/4 仍 F6/02。
    当前仅 ID2 特判为可选 ACK；若还关闭了其他 ID，需扩展 `BOARD_MOTOR_ACK_OPTIONAL_ID`
    为掩码/列表。**用户准备重新打开所有电机应答**；Emm42 菜单 `Response` 选
    `None/Receive/Reached/Both/Other`，本工程速度+同步推荐 **`Receive`**（若用位置模式到位
    回报用 `Both`），不要 `None/Reached`；校验保持 0x6B、CAN 1M、ID1~4。改完先确认
    `motor query 2` 为 `F6/02`，再回归 bench/50Hz LQR，最后试 100Hz。
    50Hz 用 dt=0.02s 重算 K（`K_v=2.4495/K_yaw=10.834/K_omega=1.9707`）、外环 `kp=1.0`、
    限速 0.25m/s。之前 10ms K/kp2.5/0.4m/s 在延迟下超调 42mm，100Hz CAN 负载更差。
  - **实车闭环通过**（60Ω 终端；`bench move fwd 60 800` PASS）：
    - `control move 100 0 8000`：TARGET 3.20s，误差 5mm，yaw -105.9→-105.3°，TEC 29；
    - `control move 0 100 8000`：TARGET 3.50s，误差 5mm，yaw -104.8→-104.4°，TEC 0；
    - `control move 300 0 12000`：TARGET 8.97s，误差 5mm，yaw 0.6°，TEC 0；
    - `control move 0 300 12000`：TARGET 9.14s，误差 3mm，yaw 0.5°，TEC 25。
    四轮到位后自动 disable；EKF wheel_ok=1，missed 累计 100；heap 空闲 4512B。
  - 构建通过（无 warning）：`text 119540 / data 41096 / bss 47512`；已烧录（`--speed 500`）。
  - **TX 队列改为 TX 邮箱空中断驱动（2026-12-27 晚，已上电验证）**：`emm42_send_packet` 只入
    32 帧队列并立即 kick；`Board_Can` 打开 `CAN1_TX_IRQn` + `CAN_IT_TX_MAILBOX_EMPTY`，
    `HAL_CAN_TxMailbox0/1/2CompleteCallback` 调 `emm42_motor_tx_isr()` 继续泵队列。
    **避免用户踩过的坑**：队列空时 ISR 直接返回、不留常驻 active 状态；每次 enqueue 重新
    kick；3 邮箱满时由 TX 空中断接力。上电验证：连续 query、空闲 2s 再 query、`bench move`
    均正常，无发送死锁。构建 `text 119828 / data 41096 / bss 48288`，无 warning。
  - **四轮应答全开（Response=Receive）实测**：`bench move` PASS；**50Hz**（`canrx` prio 6、
    EKF query wait 15ms）`control move 100 0 8000` → **TARGET 3.29s、误差 5mm、TEC=0**；
    missed 280，wheel_ok=1。**100Hz**：`canrx` prio 2 时 TEC=81；prio 6 后 **TEC=0**，但 EKF
    位置仍丢（missed 110/260），control 1~2.5s 后 `reason=EKF`、几乎没动；query wait 25ms 更差。
    **100Hz LQR 未通过**，当前回退 50Hz；下一步需改 EKF 查询调度（EKF 50Hz/control 100Hz）
    或减少控制帧。
  - **100Hz 试验（2026-12-27 晚）**：控制任务/EKF 100Hz、`canrx` prio6/EKF prio4、sync 每 2 拍（50Hz）
    + 50Hz actuator 时闭环可 TARGET：两次 `control move 100 0 8000` → 3.30s/5mm（TEC0）、
    3.88s/7mm（TEC101）；`missed` 270~330。**全 100Hz 同步**（每拍 6 帧 + 四轮应答 + EKF 4 帧）
    仍导致 EKF 位置查询丢拍、control 1~2s 后 reason=EKF（TEC0~53）；试过 `canrx`7/EKF6、
    EKF 50Hz/control100、非同步 100Hz（4 速度无触发）均未通过。当前保留 **100Hz 控制/LQR/EKF +
    50Hz 同步执行器**；完整 100Hz 执行器需异步 EKF 查询或降低 EKF/查询帧数。
  - **自动方波精度测试任务（2026-12-27 晚）**：`control test [loops] [dist_mm] [leg_ms]`
    默认 5 圈×1000mm、每段 60s；顺序 前→左→后→右，每段相对当前位姿；`control test status`
    输出每段/每圈闭环误差、最终漂移、max leg error；`control test stop` 中止。
    `Board_ControlTest.c` 按需创建 512 字任务，结束自删（heap 4512→2352→4512）。
    短测 `control test 1 300 30000`（四轮全开、50Hz）：前进 300mm 到位误差 2mm，左移段
    `reason=EKF` 中止；单测 `control move 0 300` 也 EKF abort（missed=460，TEC=0）；
    对比 ID2 应答关闭时 0.3m 直/横均 TARGET（missed=100，TEC0~25）。**长距离 all-ACK 目前
    不可靠，建议精度测试先把 ID2 Response 改回 None**（ID1/3/4 保持 Receive）；全开长跑
    EKF 漏拍原因待查（疑似 ID2 反馈/总线应答负载）。当前 50Hz；构建 `text 123148`。
    **canrx prio 2 对比**：单测 0.3m 左移 TARGET 9.1s/7mm/TEC29（missed=800）；但 `control test 1 300` 前进段 7s 时 EKF abort（TEC65），all-ACK 长跑仍不可靠。**建议把 ID2 Response=None 后再跑精度测试。**
  - **EKF 异步查询（2026-12-27 晚）**：`Loc_SendQueries` 只发位置查询不等待；下一拍开头收上一轮
    `pos_fresh`，4 轮齐才更新轮速；`wheel_ok` 可短暂 0，控制 500ms 容忍。修复了此前同步等
    15ms 在 100Hz/all-ACK 下卡住 EKF 的问题。50Hz、四轮全开下：
    - 1×300mm 方波：TARGET，4 段；closure **14mm**，max leg 5mm；TEC=0（async 前同条件失败）；
    - 5×1m 0.5m/s 首测：前 1m 段 30s timeout，yaw 118°→93°（碰撞/障碍导致），**该次作废**；
    - 提速：`BOARD_MOTOR_MAX_RPM=750`、`BOARD_CONTROL_MAX_MOTOR_RPM=750`、LQR max 0.5m/s；
      0.5m/s 1×300mm 闭环 6mm/TEC=141（曾被碰撞，暂不作为定论）。
  - **当前 0.5m/s 测试建议**：清场后先 `control test 1 1000 90000`，再 `control test 5 1000 90000`；
    `control test` 默认每段 60s。100Hz 全同步 + 异步 EKF 尚未在清场后验证，等测试完成再升级。
  - 试过 CAN TX 队列状态机（32 帧队列 + canrx 1ms + prio 6）：bench PASS 但 EKF 漏拍
    （TEC 63、missed 858），已回退直发；ID2 action ACK 恒 00/00 但执行 → 仅 ID2 重发 3 次后
    放行；触发为广播 FF66 + addressed ID1。**仍待做：100Hz（控制帧队列/EKF 直发）、地毯/
    高速、tau 辨识、ID2 ACK 根因。**
- **2026-12-28 最新状态（4号驱动/CAN bus-off）**：
  - 4 号（ID4/RL）带载尖啸、稍加力保护、校正抖动，最大电流 **3.17A**（其他轮 1.1~1.9A）；
    0.5m/s 时母线 24V→23.2V，压降仅 0.2~0.34V，供电板正常；换驱动板后仍复现。
    用户拆减速器/断电排查后确认**电机本体正常，是驱动板问题**，已更换/修复。
  - 修复后首次复测立即 **CAN bus-off**：`ESR=0x25、BOFF=1、LEC=2、TEC=0`；`vbus_rest` 只有
    FL/FR，RL/RR=0；`control test` 299ms `reason=EKF`。当前停在 bus-off，需检查 4 号驱动
    CANH/CANL、120Ω 终端、插头/供电后重新上电恢复。
  - 当前固件：50Hz、ACC=0 + 8000rpm/s 软件斜坡、800rpm、`max_omega=1.0`、yaw 偏差 >25°
    持续 500ms 自动停车、异步 EKF、四轮全开、ID1/ID2 可选 ACK 掩码、canrx prio6；
    `control test` 已加 `vbus_rest/vbus_min/drop/curr_max` 与 60s 默认段超时。
  - 0.5m/s 的 1×300 曾过（闭环 6mm）但伴随 TEC；1m/5×1m 尚未通过；ACC=0 曾导致 yaw 震荡，
    已加斜坡/限幅/保护但尚未在电机/总线恢复后复验。
  - SerialShell 键盘吞键已修复（NumLock 状态位 0x8 被误判为 Alt + 焦点兜底），59 项测试过，
    提交 `7e6b59e`；诊断版/120s 超时构建 `text 126668 / data 41100 / bss 51960`（2026-12-30 合入，未烧录）。
- [ ] 待用户确认：TOF 实际插哪个 6P 口（H4/H5/H6）、时钟 HSE/HSI、TIM1 通道/频率、
  HWT101 波特率、I2C 上拉等（见第 7 节）。
- [ ] 上板验证：LCD 背光/刷屏、CAN1 PD0/PD1、SD 热插拔、按键/LED、TIM1 波形。
- [~] 阶段 1：日志子系统与 CPU 占用实测（100Hz 0.5%）已完成；LVGL 数据显示待换屏恢复；
  接入真实传感器与 100Hz LQR/EKF 后需复测。
- [~] 阶段 2：正在排查 0.3 m/s 方波第 4 段中止。5×1 m、最终 0.5 m/s、光流与地毯验证尚未完成。
- [ ] 阶段 3：未开始。

### 4.1 当前 git / 编译状态

- 近期提交（见 `git log`）：新板硬件适配 `6442ac7`、光流选型资料 `d02dc0a`、核心板 LED 测试
  （本次提交）；更早为 `f0599b6 chore: keep shell scripts and makefiles on LF`。
- 本次提交内容：`Mangguo.ioc`、`Core/`（CubeMX 重新生成 + 手工补丁）、`BSP/Src/Board_Lcd.c`、
  `BSP/Inc/Board_Lcd.h`、`BSP/Inc/Board_Config.h`、`README.md`、`BSP/README.md`、
  `Drivers/README.md`、`.gitignore`、`AGENTS.md`、`Docs/HardwarePinout.md`、
  `Docs/CubeMX_Sync_2026-12-21.md`、比赛规则 docx。`Makefile` 只有 CubeMX 生成的日期行变化
  （`OPT = -O2` 与 `include Makefile.extra` 未变）。
- 构建：`mingw32-make -j8` 构建通过，**无 warning / error**；产物
  `build/Mangguo.{elf,hex,bin}`；`arm-none-eabi-size`（停用 LVGL + 大肥鱼 logo + 日志后）：
  **text 127344、data 41100、bss 51960**（2026-12-30 双 CAN；诊断版为 126668；LVGL 移除前为 270944 / 41240 / 54488；83988 含 orient 测试）。
  `nm` 已无 `lv_*`/`Board_Lvgl` 符号；上板实测 `heap` 空闲 **7784 B**（2026-12-27，
  默认 `ekf` off、无电机；加 `ekf` 前约 12KB）。
- **CPU 测量工具**：FreeRTOS `configGENERATE_RUN_TIME_STATS=1`、`configUSE_TRACE_FACILITY=1`
  （DWT CYCCNT 168MHz，`BSP/Src/Board_Perf.c`）；Shell `cpu [ms]`、`lograte [hz] [seconds]`。
  100Hz 64B 日志总 CPU busy 0.5%；500Hz 2.0%；空载 0.1%。
- **SDIO 传输现状**：`Board_Sd` 使用 `HAL_SD_ReadBlocks_DMA/WriteBlocks_DMA`，4-bit 24MHz；
  DMA 配置 `PFCTRL=1` + FIFO ENABLE/FULL + `MemBurst/PeriphBurst=INCR4`（`Core/Src/sdio.c`）。
  `sdmount`/`sdtest`/日志写读全部通过；按 1 块调用，多块 DMA 未启用。
- 已静态验证：`Core/Src/can.c` 的 CAN1 GPIO 为 PD0/PD1；`Core/Inc/main.h` 有
  `LCD_DC/RST/BL`、`LED2`、`KEY1~3`、`LOAD_CN5~8` 宏；`stm32f4xx_it.c` 的
  `SVC_Handler/PendSV_Handler/SysTick_Handler` 只剩 FreeRTOS port 定义；
  `DMA2_Stream5_IRQHandler`、`hdma_spi1_tx` 已链接进来。
- 2026-12-25 主固件已上板：LED 最小系统测试通过；USART1 LetterShell 正常；LCD 背光/控制线
  与 LVGL UI 对象已确认；CAN1 已启动；SD 卡已换成 1GB 卡，`sdmount`/`sdtest` 通过（DMA 模式）；
  日志子系统已验证。按键/LED、TIM1 波形等仍待验证。
  上板检查项见 [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md) 第 7 节。
- 时钟：`.ioc` 的 PH0/PH1 仍是 HSE 8MHz 引脚，但 `RCC.PLLSourceVirtual` 未设置，实际 PLL 源
  仍是 HSI（`Core/Src/main.c` 生成 `RCC_PLLSOURCE_HSI`，PLLM=8）。本次未改，待用户确认。
- CubeMX 生成注意：`generate code` 的路径必须传 `<工程根>\Core\`（传工程根会写到根
  `Src/`/`Inc/` 并丢失 USER CODE）；`-s` 脚本里用 `config load` 在本机报
  `NumberFormatException`，用 `-i <ioc>` 启动；生成后要重新应用第 9 节的手工补丁。
  详见 [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md) 第 4、5 节。

### 4.2 待用户提供/确认

- 硬件映射已由 [Docs/HardwarePinout.md](Docs/HardwarePinout.md) 给出并完成同步；剩余确认项
  见第 7 节。
- 上板时请优先验证：LCD 背光/显示、CAN1 PD0/PD1、SD 卡、按键/LED、TIM1 四路波形。

## 5. 现有代码地图

| 路径 | 作用 |
| --- | --- |
| [Core/](Core/) | CubeMX 生成：时钟、GPIO、CAN、SDIO、SPI、USART、TIM、中断；手工修改点见 README，注释用 ASCII |
| [BSP/Src/App.c](BSP/Src/App.c) | 创建 `canrx`(prio 6, 512 字；当前 50Hz 长测配置)、`logo`(prio 2, 1024 字，画完退出)、`flow`(prio 2, 1024 字)、`imu`(prio 2, 512 字)、`ekf`(prio 4, 1024 字)、`ctrl`(prio 5, 768 字)、`shell`(prio 3, 2048 字)、`log`(prio 1, 2048 字) 任务；启动 CAN1/CAN2、`Board_Motor_Init()`、`Board_Flow_Init()`、`Board_Imu_Init()`、`Board_Localization_Init()`、`Board_Control_Init()`；**不再创建 `lvgl` 任务** |
| [BSP/Src/Board_Sd.c](BSP/Src/Board_Sd.c) | SDIO 卡检测/初始化、512 B 乒乓；`HAL_SD_ReadBlocks_DMA/WriteBlocks_DMA`（4-bit 24MHz，PFCTRL + 4-beat）读写、FatFs `disk_*`；单块 DMA，多块未启用 |
| [BSP/Src/Board_Storage.c](BSP/Src/Board_Storage.c) | FatFs 挂载/容量查询 |
| [BSP/Src/Board_Log.c](BSP/Src/Board_Log.c) / [Board_Log.h](BSP/Inc/Board_Log.h) | 日志子系统：32 KB 环形缓冲、4 KB 批量、4 MB 分段 `LOGxxxx.BIN`、trace 记录头、低优先级 `log` 任务；API `Board_Log_Write*`/`FlushWait`/`ReadFile` |
| [BSP/Src/Board_ShellLog.c](BSP/Src/Board_ShellLog.c) | `log info/write/flush/ls/dump/bench`、`lograte`、`cpu`；`log write` 手动日志立即 flush，`log dump` 回读解析 |
| [BSP/Src/Board_Perf.c](BSP/Src/Board_Perf.c) / [Board_Perf.h](BSP/Inc/Board_Perf.h) | DWT CYCCNT 作为 FreeRTOS run-time stats 时基；`cpu`/`lograte` 计算任务 CPU% |
| [BSP/Src/Board_Flow.c](BSP/Src/Board_Flow.c) / [Board_Flow.h](BSP/Inc/Board_Flow.h) | LC307 光流绑定 USART3（PD8/PD9，CN10，19200）；RX ISR→StreamBuffer，`flow` 任务监听/配置/解析/快照；`USART3_IRQHandler` 在此 |
| [BSP/Src/Board_Imu.c](BSP/Src/Board_Imu.c) / [Board_Imu.h](BSP/Inc/Board_Imu.h) | HWT101 绑定 USART2（PA2/PA3，U14，115200）；RX ISR→StreamBuffer，`imu` 任务解析/快照；`USART2_IRQHandler` 在此 |
| [BSP/Src/Board_ShellFlow.c](BSP/Src/Board_ShellFlow.c) | `flow status/test [ms]/init/decode <28 hex>` 台架命令 |
| [BSP/Src/Board_ShellTest.c](BSP/Src/Board_ShellTest.c) | `motor`/`can`（CAN1+CAN2）/`imu`（实时/离线）/`bench sensors`/`bench motor` 台架测试 |
| [BSP/Src/Board_Motor.c](BSP/Src/Board_Motor.c) / [Board_Motor.h](BSP/Inc/Board_Motor.h) | 四轮 Emm42 共享实例（FL1/FR2/RR3/RL4）；双 CAN 映射 FL/RL→CAN1、FR/RR→CAN2；EKF 与 Shell 台架共用；同步触发两路广播 + ID1 |
| [BSP/Src/Board_Localization.c](BSP/Src/Board_Localization.c) / [Board_Localization.h](BSP/Inc/Board_Localization.h) | 50 Hz `ekf` 任务，四轮位置异步查询，约 5 Hz 电流，HWT101 和六状态 EKF。快照含位置 fresh 及查询失败掩码 |
| [BSP/Src/Board_Chassis.c](BSP/Src/Board_Chassis.c) / [Board_Chassis.h](BSP/Inc/Board_Chassis.h) | 上层底盘 façade（只依赖控制/定位公共接口）：EKF 开关/复位、位姿/状态快照、位置移动/世界系绝对点/原地 yaw/速度/保持/停止、失败原因/状态映射；上层只包含本头文件，契约见 [Docs/Chassis_API.md](Docs/Chassis_API.md) |
| [BSP/Src/Board_ShellEkf.c](BSP/Src/Board_ShellEkf.c) | `ekf status/reset/start/stop` |
| [Model/KF](Model/KF/README.md) | 纯 C EKF/麦轮运动学/里程计 + 主机仿真；`test/` 可独立编译；已接入固件 |
| [Drivers/LC307](Drivers/LC307/README.md) | LC307 光流解析器 + 162 组配置命令表（纯 C，无 HAL/RTOS）；共享库副本 `D:\micor_process_prj\OpenLib\驱动\LC307` |
| [Docs/Logging.md](Docs/Logging.md) | 日志格式、API、Shell 命令、上板验证、SDIO DMA 收尾 4 word 根因与 PFCTRL 修复 |
| [BSP/Src/Board_Lcd.c](BSP/Src/Board_Lcd.c) / [Board_Lvgl.c](BSP/Src/Board_Lvgl.c) | ST7735S SPI1 驱动（新板 DC=PC4、RST=PC5、BL=PA6，`Board_Lcd_SetBacklight()`）；当前 160×80 横屏（`BOARD_LCD_ROTATION=3`、MADCTL 0xA8），新增 `Board_Lcd_DrawImage/FillScreen` 等阻塞接口。`Board_Lvgl.c`/LVGL **当前停用**（无任务/无引用，链接器已移除）；旋转/竖屏布局由 `Board_Config.h` 的 `BOARD_LCD_ROTATION` 切换 |
| [BSP/Src/Board_Logo.c](BSP/Src/Board_Logo.c) / [Board_LogoImage.c](BSP/Src/Board_LogoImage.c) | 大肥鱼 logo：`肥鱼图2.png` 映射到 80×80，黑底，默认左侧 `(0,0)..(80,80)`（右半屏硬件拉扯），其余黑；Y 偏移 23；`logo [left|right|both]` 可切；数据由 [Tools/make_fatfish_logo.py](Tools/make_fatfish_logo.py) 生成，预览 [Docs/Board_Logo_preview.png](Docs/Board_Logo_preview.png) |
| [BSP/Src/Board_ShellLcdTest.c](BSP/Src/Board_ShellLcdTest.c) | `lcdtest` 命令：全屏纯色/彩条/棋盘格、SPI1 分频 2/4/8/16、面板 re-init；`logo [left|right|both]` 重画大肥鱼；配合 `Board_Lcd` 诊断函数；不再依赖 LVGL |
| [BSP/Src/Board_Console.c](BSP/Src/Board_Console.c) | USART1 115200；RX 中断 + StreamBuffer，TX DMA |
| [BSP/Src/Board_Shell.c](BSP/Src/Board_Shell.c)、[Board_ShellTest.c](BSP/Src/Board_ShellTest.c) | LetterShell 命令：sdinfo/sdmount/sdtest/ls/cd/heap；motor/can/imu 台架测试 |
| [BSP/Src/Board_Can.c](BSP/Src/Board_Can.c) | CAN1/CAN2 1 Mbps、FIFO0 pass-all（bank0/bank14）、启动、CAN2 RX0/TX 向量、HAL RX/TX 回调转给 Emm42 |
| [Drivers/Emm42](Drivers/Emm42/README.md) | Emm42 V5.0 CAN 驱动库，ISR 入队、任务解析、快照读取 |
| [Drivers/HWT101](Drivers/HWT101/README.md) | HWT101 单轴陀螺仪字节流解析；**接 USART2(PA2/PA3，U14)，已由 `Board_Imu` 绑定** |
| [Docs/BenchTest.md](Docs/BenchTest.md) | 电机/传感器台架测试步骤、预期输出、结果记录表（HWT101/LC307/bench） |
| [Docs/Localization.md](Docs/Localization.md) | EKF 数据流、参数、`ekf` 命令、实车标定顺序（轮向/X 手性/陀螺方向/轮径/轮心距） |
| [Tools/SerialShell](Tools/SerialShell/README.md) | **LetterShell 实时串口终端**（Python/Tkinter + 随附 pyserial）：每键立即发送、Tab 补全、Delete/Backspace/方向键/历史、ANSI、日志；49 测试 + 真机 COM8 Delete/Tab 验证；启动 start_serial_shell.bat |
| [OpenLib/](OpenLib/) | FreeRTOS V11.1.0、LVGL 8.3（**当前停用，未链接**）、FatFs R0.16、LetterShell |
| [Model/Lqr](Model/Lqr/README.md) | **直行/横行 LQR**：内环 LQR `[vx,vy,yaw,omega]` + 外环位置 P；DARE 默认 K、9 场景×5 种子主机仿真 `TEST PASS`（直行/横移/保持/初始 yaw 0.5rad/扰动） |
| [BSP/Src/Board_ControlTest.c](BSP/Src/Board_ControlTest.c) / [Board_ShapePath.c](BSP/Src/Board_ShapePath.c) | 自动路径测试任务：方波（`control test`）与矩形/五角星/心形（`control shape`）；位置形状段间用 `Board_Control_UpdateTarget` 连续换向（20mm 内切点、最后一段 TARGET），心形速度曲线用 `Board_Control_UpdateVelocity`（按当前位置找心形最近线段/斜率、固定速度幅值）；几何/心形方程纯函数在 Board_ShapePath（无 HAL/RTOS）；记录每段/每圈/最终精度；按需创建、结束自删；主机测试在 `Test/shape_path` |
| [BSP/Src/Board_Control.c](BSP/Src/Board_Control.c) / [Board_ShellControl.c](BSP/Src/Board_ShellControl.c) | `ctrl` 任务（prio 5、768 字；当前 50Hz、PD+FF 默认、0.3m/s 临时调试；LQR 可选）：EKF 快照 → LQR → 麦轮逆运动学 → 四轮同步；`control status/stop/hold/move/vel`；启动四轮 ACK 预检；0.1m/0.3m 直行横移闭环通过 |
| [Docs/Lqr.md](Docs/Lqr.md) | LQR 架构、模型、`control` 命令、预检/安全、主机与构建结果、实车验证步骤与限制 |
| [Docs/HardwarePinout.md](Docs/HardwarePinout.md) | **2026-12-21 从嘉立创 EDA 网表读取的硬件映射**：DDR4 260P 逐针对照、MCU 100 针全表、外设/端子/排母/电源、TOF 口与风险清单 |
| [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md) | **2026-12-21 新板引脚同步说明**：`.ioc` 变更、CubeMX 命令行生成方法/踩坑、手工补丁清单、验证结果与待确认项 |
| [Test/led_blink](Test/led_blink/README.md) | **2026-12-25 核心板 bring-up 测试**：独立裸机 PC13=LED2 1Hz 闪烁（不依赖 HAL/FreeRTOS/LVGL），含 Makefile 与烧录说明 |

关键配置：

- `configTICK_RATE_HZ=1000`、`configTOTAL_HEAP_SIZE=40KB`（heap_4 的 `ucHeap` 在 CCMRAM，
  [BSP/Src/FreeRTOS_Heap.c](BSP/Src/FreeRTOS_Heap.c)）。
- DMA 不能访问 CCM；SD/Console 等 DMA 缓冲在**主 SRAM**；LVGL 已停用（不再占 draw buffer）。
- DMA：SDIO_RX=Stream3、SDIO_TX=Stream6、SPI1_TX=Stream5（2026-12-21 补）、USART1_TX=Stream7。
- HAL 时基 TIM6，优先级 4；调用 FreeRTOS FromISR 的外设中断优先级为 6（`configMAX_SYSCALL` 5）。
- 构建：`Makefile` + `Makefile.extra`；工具 `arm-none-eabi-gcc 9-2020-q2-update`，
  `C:\Program Files\JetBrains\CLion 2024.2.3\bin\mingw\bin\mingw32-make.exe`；
  产物 `build/Mangguo.{elf,hex,bin}`；烧录 [flash.sh](flash.sh)（OpenOCD）。
- `.github/memory/` 尚未建立；本文件同时充当项目记忆入口。

### 5.1 新板硬件映射摘要（2026-12-21 网表，完整表见 [Docs/HardwarePinout.md](Docs/HardwarePinout.md)）

核心板 U3=STM32F407VET6；核心板 J1（260P DDR4 SO-DIMM 金手指）↔ 底板 CN1（260P 座），
实际跨板 56 信号 + 7×+5V + 7×GND。

| 功能 | MCU 引脚 | 去向 / 说明 |
| --- | --- | --- |
| USART1 | PA9 TX / PA10 RX | CH340N（USB-C）+ 核心板 H1（调试/日志；不能串口烧录，烧录用 SWD） |
| USART2 | PA2 TX / PA3 RX | 底板 HWT101（U14） |
| USART3 | PD8 / PD9 | 底板 CN10；底板网络改名 `TX3/RX3` |
| UART4 | PA0 / PA1 | 底板 CN2（`TX4/RX4`） |
| USART6 | PC6 / PC7 | 底板 CN9（`TX6/RX6`） |
| CAN1 | PD0 RX / PD1 TX | 底板 U10 → CN3（核心板网络 `RXD1/TXD1`，不是串口） |
| CAN2 | PB12 RX / PB13 TX | 底板 U11 → CN4（`RXD2/TXD2`） |
| I2C1 | PB6 SCL / PB7 SDA | 底板 H4/H5/H6（3 个 6P；pin5=INT、pin6=SHUT，**实际 TOF 口待确认**） |
| I2C2 | PB10 SCL / PB11 SDA | 底板 H1/H2/H3（3 个 4P，预留其它传感器） |
| SPI1/LCD | PA4 CS、PA5 SCK、PA7 MOSI、PC4 DC、PC5 RST、PA6 背光 | 核心板 U5 HS096T01H13 |
| SDIO/TF | PC8~PC11 D0~D3、PC12 CLK、PD2 CMD、PA15 CD | 核心板 SDCARD1 |
| SWD | PA13 SWDIO / PA14 SWCLK | 核心板 H1（H1 另有 TX1/RX1、+5V、GND） |
| TIM1 | PE9/PE11/PE13/PE14 = CH1~CH4 | 底板 J1~J4 舵机（VOUT_SERVE_5V 供电） |
| 12V 低边开关 | CN5=PE1、CN6=PE0、CN7=PB8、CN8=PB9 | 底板 CN5~CN8；PE0/PE1 无硬件 PWM，PB8/PB9 可 TIM4 |
| 按键/LED | PC0/PC1/PC2=KEY1~3，PC13=LED2 | 核心板 SW1~SW3、LED2；SW5=NRST |
| TOF 6P 候选 | H4=PE8/PE7，H5=PB1/PB2，H6=PB0/PE10 | pin5=INT，pin6=SHUT（用户说明）；三个口待确认 |

- **命名陷阱**：`TX1/RX1`=USART1，但 `TXD1/RXD1`=CAN1；`RXD2/TXD2`=CAN2；
  `TX2/RX2`=USART2；`PD8/PD9` 在底板改名 `TX3/RX3`。
- **已同步（2026-12-21）**：CAN1_TX=PD1（PA12 已移除）；LCD DC/RST/BL=PC4/PC5/PA6（BSP 已拆分）；
  PB0 输出已移除；KEY1~3/LED2/LOAD_CN5~8 已配置；SPI1_TX DMA（Stream5/Channel 3）已补。
  详见 [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md)。
- **仍待确认**：TOF 实际插哪个 6P 口；时钟 HSE/HSI；TIM1 CH2/CH3 模式与频率；HWT101 波特率；
  I2C 上拉；CAN 收发器电平/终端。
- **风险/待确认**：I2C1/2 无板载上拉；BOOT0=GND、SWD 在核心板 H1；HWT101 U14-8 VCC
  在网表中未连；核心板 VBAT 浮空；TJA1050 5V 供电与 3.3V 逻辑电平需核对；Type-C 只走 CH340N。

## 6. 初步技术路线（草稿，未评审，不要当作已批准设计）

### 阶段 1

- 已完成：日志子系统 [Board_Log.c](BSP/Src/Board_Log.c) + [Docs/Logging.md](Docs/Logging.md)：
  32KB SRAM 环形缓冲、低优先级 `log` 任务 4KB 批量、4MB 分段 `LOGxxxx.BIN`、手动/传感器 API、
  `log dump` 回读；SDIO 4-bit 24MHz **纯 DMA**（PFCTRL + 4-beat，根因见进度/日志文档）；
  1GB 卡已上板验证。
- 现状：DMA 读写与 FatFs/日志全部通过；`Board_Sd` 逐块 512B 调用 DMA；FatFs R0.16
  `FF_FS_REENTRANT=1`（FreeRTOS 互斥量）。日志任务不阻塞传感器生产者。
- 已测 CPU：100Hz 64B 日志总 busy 0.5%、500Hz 2.0%（空载 0.1%）；方法/串口对比见
  [Docs/Logging.md](Docs/Logging.md) 6.1。
- 下一步：接入真实传感器（HWT101/编码器/光流）数据；接入后可在 100Hz LQR/EKF 任务存在时再跑
  `cpu`/`lograte` 复核优先级与抖动。
- LVGL：换屏后恢复数据 + logo 显示；刷屏不能阻塞日志任务。
- 待确认：日志内容/格式/速率/保留策略、掉电安全要求、「比串口传输 CPU 占用低」的基线。

### 阶段 2

- 需要的输入（用户/硬件表）：麦克纳姆轮几何尺寸、4 个编码器接法（定时器/引脚/PPR）、
  电机控制接口（CAN Emm42 还是 PWM/其他）、光流计型号与接口（I2C/串口/SPI、量程、
  安装高度、坐标系）、各传感器更新率、上电零位/校准流程。
- 已确定：**HWT101 走 USART2（PA2/PA3）**；舵机走 TIM1 CH1~CH4（PE9/PE11/PE13/PE14）；
  CAN1=PD0/PD1、CAN2=PB12/PB13（见 [Docs/HardwarePinout.md](Docs/HardwarePinout.md)）。
- **已知机械参数（2026-12-26/27 用户提供）**：Emm42 电机输出加装 **5.18:1 减速器**；麦轮按
  **X 型**（左前/右后同型号、右前/左后同型号）规划；**车宽 20.912 cm、车长 12.14 cm、麦轮直径
  7.7 cm**；**左前 ID=1、右前 ID=2、右后 ID=3、左后 ID=4**（CAN1）。Emm42 的
  `real_speed`/`real_position` 是电机轴量（65536 counts/电机圈），轮端要除以 5.18：
  - `wheel_rpm = motor_rpm / 5.18`；
  - `v_wheel(m/s) = (motor_rpm / 5.18) × πD / 60`（D 为轮径，m）；
  - `Δs_wheel = (Δposition / 65536) / 5.18 × πD`；
  - 速度指令 `motor_rpm = wheel_rpm × 5.18`；
  - 电流是电机侧量，不能除以 5.18；轮端扭矩 ≈ 电机扭矩 × 5.18 × 减速器效率；
  - 车宽/车长暂按**轮心距**使用（`BOARD_TRACK_WIDTH_M=0.20912`、`BOARD_WHEELBASE_M=0.1214`），
    若量的是外廓要重测；轮径/有效滚动半径、减速器效率、电机最高转速仍待实车标定。
  - CAN 查询时间不受减速比影响（仍为每电机 3 条查询，1 Mbps 约 0.6 ms/电机总线时间，
    4 电机约 2.4 ms，100 Hz 周期需批量发查询、异步收应答）。
- EKF 已实现（2026-12-27）：`[x, y, yaw, vx, vy, omega]`；轮速 `[vx,vy,omega]` +
  HWT101 `omega/yaw` 测量；光流尚未接入。后续加光流 `[vx,vy]` 测量、打滑门控/自适应 R、
  轮速比例因子/陀螺零偏，以及地毯测试。
- **比赛运动模式（2026-12-27 用户确认）**：场地内**基本没有拐弯**；跨垄用**横移**；
  主要就是**直行或横行 + 保持 yaw**。因此 LQR 可聚焦直行/横向位置与 yaw 保持，
  不需要复杂曲线/原地转路径；转向能力保留但不作为主场景。
- **LQR 方案（用户已同意）**：内环状态 `[e_vx, e_vy, e_yaw, e_ω]`，输入
  `[vx_cmd, vy_cmd, ω_cmd]` → 麦轮逆运动学 → `Board_Motor_SetWheelRpmSync` 同步下发；
  外环只做车体系 x/y 位置误差（P 或 LQR）生成 `vx_ref/vy_ref`，`yaw_ref` 恒定（≈0 误差）；
  直行/横行/停车保持三类动作即可。`Model/Lqr` 先做纯 C 算法 + 主机仿真；硬件接回、
  CAN 终端修好后再上车闭环；高速/地毯用增益调度/限幅/电流门控。
- 注意 `Model/` 下已有 `KF`、`Lqr` 空目录，可能用户希望把模型代码放那里。

#### 6.1 光流计（LC307，2026-12-26 实料落地）

- 用户已购买并给出 `资料/光流计/WHEELTEC LC307光流模块附送资料`；不再只是选型。实际协议以
  手册 UP-FLOW-LC-307 V1.1 + `U30_Flow_sensor_cfg-60hz.c` + `STM32F4_LC307_Demo.zip` 为准：
  UART **19200 8N1**、**50 Hz**、14 字节帧，`[0]=0xFE`、`[1]=0x0A`、`[2..3]` flow_x int16、
  `[4..5]` flow_y int16（小端）、`[6..7]` timespan_us、`[8..9]` ground_distance（预留 999）、
  `[10]` valid/quality（0 或 0xF5）、`[11]` version、`[12]` XOR([2..11])、`[13]=0x55`。
- 旧 F570 资料里的 `bufcount`/`0xAA` 帧尾不再使用；驱动按本资料严格校验。
- 速率换算 `rad/s = raw / 200`、`m/s = rad/s × height(m)`；模块不测高度，`ground_distance`
  不能当高度，需 TOF/其他高度源；X/Y 符号与投影方向装车后标定。
- 驱动 [Drivers/LC307](../Drivers/LC307/README.md)（纯解析 + 配置命令）与
  `Board_Flow`（USART3/CN10、19200、后台配置/重试/快照）已落地；`flow` 命令可离线/实机验证。
- 官方例程策略：先监听 1.5 s，已有帧则跳过配置；否则 `0xAA → 0xAB → 0xBB×162 → 0xDD`；
  配置后再等约 128 帧（约 2.6 s）才有有效光流。
- 关键约束：PMW3901 类传感器最大约 7m/s@离地 1m；离地 10/20/30cm 约 0.7/1.4/2.1m/s；
  地毯纹理弱时靠 quality/新息门控/自适应 R，不能低质量帧硬积分。
- 待接线/待标定：CN10 实机确认；高度/比例、X/Y 符号、quality 阈值、地毯可用速度；
  K230 与光流串口分配（LC307 占 USART3，K230 用 UART4/USART6 之一，待定）。

### 阶段 3

- 机械：线绳梳果臂 + 旋转电机。**TIM1 CH1~CH4 已确认接底板 J1~J4 舵机接口**
  （PE9/PE11/PE13/PE14），底板 CN5~CN8 另有 4 路 12V 低边开关（PE1/PE0/PB8/PB9）。
  运动控制/动作执行状态机需与车体速度、EKF 位置联动；具体机械动作仍待用户确认。
- 视觉：K230 检测芒果颜色/大小/位置（世界坐标或相对车体坐标），预测伸臂时刻；
  需要和 K230 负责人约定接口（物理层、帧格式、坐标系、时间戳、更新率、置信度、
  超时/复位）；对接文件要包含协议和时序。
- 安全：只对绿果/小果触发；黄果高置信度时抑制；视觉丢帧/超时收回手臂；
  保护车体不碰围栏/垄。
- 待确认：K230 与主控的实际链路、现有 K230 输出、梳果机构电机控制方式、
  单次梳果动作周期与预测提前量。

## 7. 待确认问题（用户）

1. ~~新硬件完整引脚/外设表~~：已读取并同步，见 [Docs/HardwarePinout.md](Docs/HardwarePinout.md)
   与 [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md)。仍需确认：**TOF 实际插
   哪个 6P 口**（H4/H5/H6，pin5=INT、pin6=SHUT）；确认后把对应 INT 配成输入、SHUT 配成输出。
   LCD 已按 0.96" 80×160、PC4/PC5/PA6 迁移；是否保留 native USB（PA11/PA12 未接 Type-C）。
2. 时钟：`.ioc` 的 PH0/PH1 是 HSE 8MHz 引脚，但 `RCC.PLLSourceVirtual` 未设置，实际 PLL 源仍是
   HSI；是否切 HSE（需 `RCC.PLLSourceVirtual=RCC_PLLSOURCE_HSE`、PLLM 8→4，保持 168MHz）。
3. TIM1：CH2/CH3 当前是 Output Compare（TIMING，无波形），是否改成 PWM Generation；当前
   Prescaler=0、Period=65535（约 2.56kHz）是否匹配 J1~J4 负载（标准舵机通常要 50Hz）。
4. HWT101：已绑定 USART2/115200（`Board_Imu`）；待实机确认模块默认波特率、U14-8 VCC 供电；
   `imu status/live` 的 yaw/omega/帧率。
5. 「双 DMA」具体含义（SDIO 双流 / 乒乓缓冲 / 其他）；日志频率、内容、掉电要求。
   现状：日志已用「32KB 环形缓冲 + 4KB 批量 + 4MB 分段」，SDIO 传输是 **4-bit 24MHz 纯 DMA**
   （PFCTRL + 4-beat）；DWT run-time stats 实测 100Hz 总 CPU busy **0.5%**、500Hz **2.0%**；
   串口 115200 同速率（64B/条）约 56% 带宽/每帧阻塞 5.6ms。
6. logo 素材、数据展示的具体内容与刷新率；屏幕是否仍是 0.96" 80×160。
7. 定位/机械：已给 **5.18:1 减速器、X 型麦轮、车宽 20.912 cm、车长 12.14 cm、轮径 7.7 cm、
   ID FL1/FR2/RR3/RL4、HWT101 USART2**；轮向已确认：前进时 FL/RL 电机正转、FR/RR 反转
   （`BOARD_WHEEL_SIGN_FL/FR/RR/RL=+1/-1/-1/+1`）；EKF 短距离四向已跑通。仍需确认：
   - 车宽/车长量的是**轮心距**还是外廓；轮径的有效滚动半径；
   - 地面打滑/长距离/原地转/地毯；HWT101 yaw 零漂；
   - 减速器效率、电机最高转速；`Model/Lqr` 用途、控制周期/最高速度。
8. K230 接口与对接文件格式；梳果机构电机、线绳臂动作时序；PB8/PB9 是否要用 TIM4 PWM
   （当前按 GPIO 开关配置）。
9. 硬件风险待确认（详见 [Docs/HardwarePinout.md](Docs/HardwarePinout.md) 第 5 节）：
   HWT101 U14-8 VCC 网表未连；核心板 VBAT 浮空；TJA1050 +5V 供电与 3.3V MCU 逻辑电平；
   I2C1/I2C2 无板载上拉；CAN 终端电阻取值；6P 排母 pin1 是 +5V 而 I2C/INT/SHUT 是 3.3V。
10. LC307 光流：已按 WHEELTEC 资料落地驱动/配置；待确认/执行：
    - 模块是否已接到底板 **CN10（USART3）**（+5V、GND、TX/RX 交叉）；若接 CN2(UART4)/
      CN9(USART6)，需要改 `Board_Flow` 的串口绑定；
    - 实机 `flow status` 的 ready/帧率/quality、`flow test` 的 x/y 方向与比例；
    - 离地高度来源（板载 TOF050C？）与 `ground_distance` 是否可作辅助校验；
    - 光流安装高度/最高速度、地毯上的 quality/丢帧率；K230 占用的串口（UART4/USART6 待定）。
11. 大肥鱼 logo（已基本确定）：方向测试白块在右下 → 横屏方向正确；右半屏硬件拉扯、左半屏正常，
    所以图2 放在左侧 `(0,0)..(80,80)`、其余黑，`BOARD_LOGO_SIDE=0`；`BOARD_LCD_Y_OFFSET=23`
    （26-3）。待确认：左图画面/位置是否满意；是否需要保留 `lcdtest` 诊断命令。

## 8. 下一步（按顺序）

当前优先：**双 CAN 改线后烧录并复测**。确认 CAN1 只留 ID1/ID4、CAN2 接 ID2/ID3、各总线两端
120Ω 后，按“`can` 两路 TEC0 → EKF 10s → `can`/`ekf status` → `control hold 10000` →
`control trace` → `can`”执行；确认 RL4/TEC 是否改善，再按 [定位文档第 4 节](Docs/Localization.md)
从 0.3m/s 1×300 mm 开始，通过后 1×1 m、5×1 m 并尺量偏差，最后回到 0.5m/s 和 100Hz。

其他阶段待办如下。

1. 核心板 bring-up：LED 测试与主固件已上板（2026-12-25）；USART1 shell 正常；屏幕右半损坏
   （硬件拉扯）、左半正常，已停用 LVGL，`肥鱼图2.png` 映射到左侧 80×80、其余黑，Y 偏移 23；
   1GB microSD 已挂载、`sdtest` 通过、日志子系统已上板验证；SDIO DMA 收尾 4 word 已由
   PFCTRL + 4-beat 修复。剩余待验证/排查：CAN1 实车、按键/LED、TIM1 四路波形；
   结果写入本文件。如遇生成/引脚问题，按
   [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md) 排查。
2. 阶段 1：日志工具函数 + CPU 占用实测已完成（`Board_Log` + `log`/`cpu`/`lograte`，见
   [Docs/Logging.md](Docs/Logging.md)）；下一步接入真实传感器数据、在 LQR/EKF 任务存在时复核
   100Hz 抖动；LVGL 显示待换屏恢复。
3. 阶段 2：**机器接上后先按 [Docs/Localization.md](Docs/Localization.md) 标定定位**：
   `ekf stop` → 单轮 `bench motor` 方向 → X 手性 → HWT101 yaw 方向 → 轮径/轮心距 →
   `ekf status` 看 EKF/纯里程计；同时跑 `imu status`、`flow status`、`bench sensors 2000`。
   定位标定通过后再接 LC307 光流（加 `[vx,vy]` 测量/打滑 R）→ LQR 仿真/台架 → 实车（含地毯）。
4. 阶段 3 K230 对接文件 → 预测梳果状态机 → 实车联调与安全验证。
5. 每个阶段完成后更新本文件；重要决定写进「变更日志」。

## 9. 工程约定（必须遵守）

- `Core/` 由 CubeMX 生成，业务代码放 `BSP/`；不要手改生成代码区的用户注释（CubeMX 会覆盖
  中文 UTF-8 注释），新代码中文注释写在 `BSP/`。
- 重新生成后按 [BSP/README.md](BSP/README.md)「CubeMX 重新生成后的检查清单」逐项恢复
  （FreeRTOS 中断向量、TIM6 时基、SDIO 非致命返回、链接脚本命令段、`Makefile.extra`、
  CAN、SPI1 1-line、SPI1_TX DMA2_Stream5 等）。
- CubeMX 命令行生成：`-i <工程根>\Mangguo.ioc -s <script>`，脚本 `generate code <工程根>\Core\`
  + `exit`；不要传工程根（会写到根 `Src/`/`Inc/` 并丢 USER CODE）；`config load` 放脚本里会报
  `NumberFormatException`。详见 [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md)。
- 无运行期 malloc；队列/缓冲静态分配；ISR 只搬运（入队），协议解析在任务上下文；
  跨任务共享数据用快照/互斥量，不裸读半更新结构。
- DMA 缓冲不能放 CCM；DMA 中断优先级与 FreeRTOS FromISR 约束要满足。
- 新驱动放入 `Drivers/<Name>/{inc,src}` 并在 [Makefile.extra](Makefile.extra) 加源文件和头路径；
  README 同步更新。
- 修改/新增文件后要编译验证；不能只看代码声称通过。
- 每个新功能完成后，更新本文件进度，并在聊天里给出验证证据（编译、测试、实测数据）。

## 10. 变更日志

- **2027-01-02（底盘上层接口封装）**：新增 `Board_Chassis.h/.c`（上层只含本头文件；封装 EKF 开关/复位、
  位姿/状态、Move/MoveTo/TurnTo/TurnBy/Hold/SetVelocity/Stop/UpdateTarget/UpdateVelocity）；
  `App_Init` 改为只调用 `Board_Chassis_Init()`；下层新增 `Board_Control_StartYawTarget()`；
  文档 `Docs/Chassis_API.md`；新增 `Test/chassis_api` PASS。构建 `text 169616/data 41496/bss 68232`，
  **未烧录**；`test_control` 旧 `ms==20` 失败仍在。提交 `df45c0f`，已推送 origin/main。
- **2027-01-01（CAN1 bus-off 诊断 + 测试电压查询关闭）**：`control shape rect 1150 1150` STARTED 后不动；
  日志显示 CAN1 `BOFF=1`、TXQ `used=128/full=62321`，EKF 仅 CAN2 FR/RR fresh、`wheel_ok=0`，
  首段预检 `start_rc=-2/EKF`。已默认关闭形状/方波测试任务每 200ms 的四轮电压查询（避免 ID1/2 无 ACK
  拉高 CAN TEC）；构建 `text 169584/data 41496/bss 68232`，**未烧录**；需复位清 CAN1 bus-off。
- **2027-01-01（heart_vel 心尖收尾修正）**：心尖尖点处切线反向；收尾从“最后一段 u≥0.98 且离起点<20mm”
  改为按进度“最后一段 u≥0.90 或过顶部后离起点<5mm”停止，避免 EKF/横向误差不满足距离条件时在尖点前后追；
  起点最初半段只用外向切线。构建 `text 169632/data 41496/bss 68232`，**已烧录 Verified OK**；
  heart_vel mock closure 2.7mm / maxerr 4.6mm。
- **2027-01-01（heart_vel 当前位置判向）**：心形速度曲线改为每拍用当前实际位置找最近采样点/相邻线段，
  由最近段/参数取心形方程参考点和切线斜率；速度幅值固定，位置误差只修正方向；走到最后一段并回到心尖
  20mm 内即停车。构建 `text 169552/data 41496/bss 68232`，**已烧录 Verified OK**；主机 heart_vel mock closure 1.5mm / maxerr 4.6mm。
- **2027-01-01（心形速度曲线）**：新增 `Board_Shape_HeartAt()`（心形方程位置/导数）、`Board_Control_UpdateVelocity()`；
  `control shape heart_vel [width_mm] [speed_mm_s]` 用弧长表按固定速度推进参考点、方程切线方向 + 位置误差方向修正，
  速度幅值固定；最后 500ms 回心尖。构建 `text 169296/data 41496/bss 67176`，**已烧录 Verified OK**；
  `Test/shape_path` PASS（heart_vel mock：closure 1.9mm / maxerr 5.4mm）。
- **2027-01-01（形状连续换向）**：新增 `Board_Control_UpdateTarget()`（运行中更新位置目标，不 Stop/预检/disable），
  `control shape` 改为第一段一次预检、之后 20mm 内连续切下一段、最后一段 TARGET 停车；`Board_ControlTest`
  保留方波原行为。构建 `text 166664/data 41496/bss 66664`，**已烧录 Verified OK**；
  `Test/shape_path` 两个测试 PASS，修 host longjmp 偶发崩溃后 200/200 稳定。
- **2027-01-01（形状测试命令）**：新增 `Board_ShapePath` 纯几何路径与 `control shape rect|star|heart|status|stop`；
  `Board_ControlTest` 支持 4/5/24 段形状并保持 `control test` 方波行为；`control stop`/`yaw stop` 也会停测试任务。
  构建 `text 165296 / data 41496 / bss 66664`，已烧录 Verified OK；`Test/shape_path` 几何与 mock 路径执行测试 PASS；
  `test_control` 仍因旧 `ms==20` 失败（非本轮）。
- **2027-01-01（光流消费诊断，提交 `6df4d16`）**：`Board_Flow` 增加 valid 帧 raw 累计/最大幅值/总 timespan，
  `flow status` 显示、`flow reset` 清零；`Board_Localization`/`ekf status` 增加 `flow calc`
  （proc_frames/skipped/time/sum_fwd/sum_left），**FUSION=0 也统计**用于基线。构建
  `text 162184/data 41492/bss 66376` 无 warning；localization 主机测试 PASS、KF/flow-fusion 测试 PASS；
  `test_control` 因旧的 `ms==20` 假设失败（控制周期已 12ms），待更新。**未烧录**（用户暂时不实车）。
- **2026-12-30（复检诊断版）**：复核 EKF 读取顺序与 control trace 状态机；修 `control vel` 超时上限/usage 不一致（恢复 60s，`control test`/`control move` 保持 120s）；每个测试段开始清零 `start_rc`；同步 1m 复测命令为 90000ms、构建 126668/41100/51960。主机回归全部通过；仍未烧录/实车（无 DAP）。
- **2026-12-29（定位检查记录，基于 99d516b）**。控制层保留最近 40 次定位判定，停车后用
  `control trace` 读取。测试失败清理时保留原因，报告失败阶段和启动返回码。修正异步查询前后
  重复读取电机快照的问题。主机注入新应答，原版把 FL 本拍 100 读成下一拍 9999，修改后保持 100。
  [Test/control_trace](Test/control_trace) 的 7 个控制场景与定位任务测试通过，原有 EKF、LQR
  主机测试通过。ARM GCC 9.3.1 两次完整构建无告警，较原版 text +1324 B、bss +1120 B，data 不变。
  此处均为离线结果，未确认上次实车中止原因。
- **2026-12-21**：创建本文件；记录用户三阶段目标、比赛规则硬约束、工程当前状态
  （未提交的 CubeMX 硬件适配、编译失败原因）、代码地图、初步技术路线和待确认问题。
- **2026-12-21（硬件读取）**：从嘉立创 EDA 工程「智慧农装」读取核心板/底板网表，新增
  [Docs/HardwarePinout.md](Docs/HardwarePinout.md)（DDR4 260P 逐针对照、MCU 100 针全表、
  外设/排母/端子/电源、TOF 口）；更新进度与待确认。发现：CAN1_TX 应为 PD1（`.ioc` 仍 PA12）、
  LCD DC/背光/RST 为 PC4/PA6/PC5、TOF 的 3 个 6P 口歧义、HWT101 U14-8 VCC 未连、
  核心板 VBAT 浮空、I2C 无上拉、TJA1050 5V/3.3V 电平待核对。
- **2026-12-21（硬件同步 + git 提交）**：按 HardwarePinout.md 同步 `.ioc`/Core/BSP：
  CAN1_TX→PD1、LCD DC/RST/BL→PC4/PC5/PA6、PB0 输出移除、新增 KEY1~3/LED2/LOAD_CN5~8、
  补齐 SPI1_TX DMA2 Stream5/Channel 3（原缺 DMA 会让 `HAL_SPI_Transmit_DMA` 解引用空句柄）；
  恢复 FreeRTOS 三中断/TIM6/SDIO 非致命返回手工补丁；拆分 `Board_Lcd` 的 DC/RST/背光；
  更新 README/BSP README/Drivers README；新增
  [Docs/CubeMX_Sync_2026-12-21.md](Docs/CubeMX_Sync_2026-12-21.md)；`.gitignore` 忽略
  `MXTmpFiles/`、`*_save`；干净构建通过（text 268696 / data 41240 / bss 47760）并提交 git。
  CubeMX 生成踩坑已记录：用 `-i` 启动、`generate code <工程根>\Core\`、脚本 `config load` 会失败。
- **2026-12-21（阶段 2 光流选型调研）**：对比用户给的两个光流计：① PMW3901（SPI，裸 sensor/模块）；
  ② 轮趣光流计（从 F570 开源代码确认为优象 **LC307** 同协议，UART **19200 8N1**、**50Hz**、
  14 字节定长帧，含 flowX/flowY、distance、quality、XOR）。从公开仓库
  <https://github.com/molqzone/wheeltec-f570-dev> 找到 `WHEELTEC_BSP/bsp_LC307.c`（帧格式、
  初始化表、速度换算 `flow/200 × height`）并新增 [Docs/OpticalFlow_LC307.md](Docs/OpticalFlow_LC307.md)。
  建议**首选第二个（轮趣/LC307）**；记录 PMW3901 速度-高度限制（7m/s@1m；10/20/30cm 约
  0.7/1.4/2.1m/s）与待确认项（SKU/波特率/distance 单位/镜头补光等）。
- **2026-12-25（核心板 LED 测试）**：新增 `Test/led_blink/`：独立裸机程序（无 HAL/RTOS/LVGL），
  只配 GPIOC PC13 为推挽输出，高电平点亮，SysTick 500ms 延时，1Hz 闪烁；编译通过
  （text 816 / data 12 / bss 1564），反汇编确认 RCC AHB1ENR.GPIOCEN、PC13 输出与 BSRR 翻转。
  随后 ST-Link（V2J37S7，`VID_0483:PID_3748`）烧录成功（`Verified OK`，exit 0）；SWD 读
  `GPIOC->ODR`（`0x40020814`）采样到 `0x00000000` / `0x00002000` 交替，确认 PC13 翻转，
  目标复位运行中。烧录与验证说明见 [Test/led_blink/README.md](Test/led_blink/README.md)。
- **2026-12-25（主固件上板）**：ST-Link 烧录主固件 `build/Mangguo.elf`（`Verified OK`）。
  CH340 串口 COM17/115200 上 LetterShell 正常（`help`/`heap`/`can`/`sdinfo`）；
  `heap` 空闲约 15.4KB。SWD 读到 `GPIOA->ODR=0x50`（PA4=CS 高、PA6 背光=1）、
  `GPIOC->ODR=0x30`（PC4=DC=1、PC5=RST=1），`s_lcd_idle`/`s_bar`/`s_heap_label`/`s_sd_label`
  非空（LVGL UI 已创建）；`can` 显示 CAN1 已启动、ESR=0；`sdinfo` 显示 CD=yes、init=no，
  `sdmount` 返回 `f_mount=3`（FR_NOT_READY），SDIO 初始化待查。屏幕显示效果待目视确认。
- **2026-12-25（屏幕旋转 90° + 方向修正）**：`Board_Config.h` 增加 `BOARD_LCD_ROTATION`
  （0=竖屏 80×160 0xC8/26,1；1=横屏 160×80 0x68/1,26；2=竖屏 180° 0x08/26,1；
  3=横屏 270° 0xA8/1,26）；`Board_Lvgl.c` 按横屏重排 UI（标题/副标题居中 y=2/20、
  bar y=38 120×8、SD 左下与 heap 右下）。实机确认 rotation 1 上下颠倒，改为 **rotation 3**
  （再转 180°）后用户确认正常；编译通过（text 268712 / data 41240 / bss 54160），
  ST-Link 烧录 `Verified OK`，PA6 背光=1、s_bar/s_sd_label/s_heap_label 非空、shell 正常。
- **2026-12-25（屏幕异常诊断）**：用户反馈处理板子后屏幕出现条纹 + 大块黑斑（怀疑余热）。
  新增 `BSP/Src/Board_ShellLcdTest.c`（`lcdtest`）与 `Board_Lcd_FillScreen/DrawColorBars/
  DrawCheckerboard/SetSpiPrescaler`、`Board_Lvgl_SetPaused/Resume`；编译通过
  （text 270944 / bss 54488）并烧录 `Verified OK`。当前已执行 `lcdtest fill white`（LVGL 暂停），
  屏幕应为全白，等待用户观察是纯白还是仍有黑斑/条纹；串口因枚举从 COM17 变为 COM18。
  后续按现象判读并决定软件降频/全屏刷新或硬件处理。
- **2026-12-25（半屏大肥鱼 logo + 停用 LVGL）**：用户确认面板一半损坏、无法修复。新增
  `Board_Logo`/`Board_LogoImage`/`Board_Lcd_DrawImage`，从 `资料/肥鱼图.png` 最左侧正面视图
  （x=81..450, y=97..595）补 499×499 后缩到 80×80 RGB565；`App.c` 改为 `logo` 任务，画完退出，
  不再创建 LVGL 任务，`Board_Lvgl.c`/LVGL 库被链接器移除。编译 text 83600 / data 41092 /
  bss 7668（原 270944 / 41240 / 54488），烧录 `Verified OK`；heap 空闲 27816 字节；Shell 新增
  `logo [left|right|both]`、`lcdtest` 保留；默认两侧都画，待确认好的一半和画面。
  生成脚本 [Tools/make_fatfish_logo.py](Tools/make_fatfish_logo.py)、预览
  [Docs/Board_Logo_preview.png](Docs/Board_Logo_preview.png)。
- **2026-12-25（屏幕反显/白底修正）**：用户反馈白底显示成黑色。`lcdtest fill white` 实测全黑，
  确认面板反显设置错误：`BOARD_LCD_INVERSION` 由 `0x21`（INVON）改为 **`0x20`（INVOFF）**；
  `Board_Logo_Show` 背景由黑色 `0x0000` 改为白色 `0xFFFF`。重新编译（text 83600 不变）并
  烧录 `Verified OK`，待用户确认颜色；布局仍为白底 + 80×80 大肥鱼 logo（默认两侧）。
- **2026-12-25（方向角标测试）**：用户不清楚屏幕方向，要求 `(0,0)` 黑、对角白、其余蓝。
  新增 `Board_Lcd_FillRect` 与 `lcdtest orient`（蓝底、逻辑 `(0,0)` 黑 20×20、`(159,79)`
  白 20×20；当前横屏 160×80）。编译 text 83988 / data 41092 / bss 7668，烧录 `Verified OK`。
  用户确认白色在右下 → 横屏坐标方向正确（左上=0,0，右下=159,79）。
- **2026-12-25（图2 映射左上 + 其余黑）**：按用户要求，将 `资料/肥鱼图2.png`（486×486 方图）
  直接映射到 80×80 RGB565，放左上 `(0,0)..(80,80)`，其余区域涂黑。`BOARD_LOGO_SIDE` 由 2
  改为 0（左上），`Board_Logo_Show` 背景由白改回黑；重新生成 `Board_LogoImage.c`，编译
  （text 83988 / data 41092 / bss 7668）并烧录 `Verified OK`。此前图1/白底/两侧方案已被替代。
- **2026-12-25（图2 头发提亮 + logo 默认侧修正）**：用户反馈图2 头发蓝但屏上接近黑色。
  `lcdtest bars` 顺序正常、`lcdtest fill blue` 全屏蓝 → 反显/颜色顺序正常；用户确认轮廓完整、
  仅深蓝头发偏暗。`Tools/make_fatfish_logo.py` 增加 gamma 0.65 阴影提亮 + 饱和度 ×1.2，头发
  蓝色均值约 (80,102,154)→(114,138,190)；同时 `logo` 无参数默认改用 `BOARD_LOGO_SIDE`(0=left)
  而不是硬编码 both。重新生成并烧录 `Verified OK`（text 83988 不变）。
- **2026-12-25（图2 移到右侧 + Y 偏移修正）**：按用户要求 `BOARD_LOGO_SIDE` 0→1（右侧），
  `BOARD_LCD_Y_OFFSET` 先由 26→29（下移 3 px，用户原话“高度偏移量加 3”），随后用户纠正
  “是向上移 3”，改为 **23**（26-3，上移 3 px）。logo 改画 `(80,0)..(160,80)`，左半屏全黑。
  编译并烧录 `Verified OK`。
- **2026-12-25（右半屏拉扯诊断）**：用户反馈右侧图2 有拉扯感。保持固件不变执行 `logo left`
  对比，用户确认**左图正常、右图拉扯** → 右半屏硬件损伤导致，与缩放/Y 偏移无关（左图同样
  Y=23 正常）。默认 `BOARD_LOGO_SIDE` 改回 **0**（左侧健康半屏），Y 保持 23；编译并烧录
  `Verified OK`。右半屏无法软件修复。
- **2026-12-25（1GB SD 卡 + FatFs 修通）**：用户装入 1GB microSD。`sdinfo`：CD=yes、SDSC、
  1966080 块（约 960MB）；`sdmount` 初期失败。逐层排查：
  1. 阻塞轮询 `HAL_SD_ReadBlocks` 读扇区 0/1 正常（0x55AA），说明卡/线/时钟 OK；
  2. `HAL_SD_ReadBlocks_DMA`/`WriteBlocks_DMA` 每块收尾 NDTR=4、超时；1-bit/8MHz、
     4-bit/8MHz、4-bit/24MHz 均复现；DMA 缓冲对齐 32、FIFO、优先级、SDIO IRQ 屏蔽均未解决；
  3. 修正 `MX_DMA_Init()` 必须在 `MX_SDIO_SD_Init()` 之前、`HAL_SD_MspInit` 先开 DMA2 时钟、
     DMA2 Stream3/6 优先级 5（高于 SDIO 6）；
  4. `Board_Sd` 读/写改用 `HAL_SD_ReadBlocks_IT`/`WriteBlocks_IT`，4-bit/24MHz；
     `sdmount` OK、`sdtest PASS`。
  当前 SDIO DMA 未解决、未用于日志；后续可把 `StartRead/StartWrite` 切回 DMA。
- **2026-12-25（FatFs 日志子系统）**：新增 `BSP/Src/Board_Log.c`、`BSP/Inc/Board_Log.h`、
  `BSP/Src/Board_ShellLog.c`、`Docs/Logging.md`。32KB 环形缓冲 + 4KB 批量 + 4MB 分段
  `LOGxxxx.BIN`，`log` 任务优先级 1、栈 2048 字；12B 记录头 + payload；`Board_Log_Write/WriteText/
  WriteSensor/FlushWait/ReadFile`；Shell `log info/write/flush/ls/dump/bench`。
  验证：`log write test1` 写 `LOG0001.BIN` 17B、`log dump` 正确；`log bench 1000` 接受 985 条、
  丢弃 1140B（4kHz 突发）、`LOG0002.BIN` 74860B；`heap` 空闲 19360B；构建
  text 89236 / data 41092 / bss 45680，无 warning。
- **2026-12-26（SDIO DMA 收尾 4 word 根因 + 纯 DMA 日志）**：继续定位后，用 `sddma` 诊断读到
  读方向 NDTR=4、SDIO FIFO 残留 4 词（读 FIFO 得到块尾 16B，含 0x55AA）；写方向 NDTR=4、
  DCOUNT=16、`TXFIFO` 空、卡等 16B。对照 **RM0090 31.3.2**：SDIO DMA 必须用 **`PFCTRL=1`**
  （SDIO 作流控制器）并配置 **4-beat 突发**；HAL 的 `HAL_SD_*_DMA` 默认 PFCTRL=0（DMA 流控），
  SDIO 的 FIFO 半满请求会提前停。改为 `Mode=DMA_PFCTRL`、`FIFOMode=ENABLE`、
  `FIFOThreshold=FULL`、`MemBurst/PeriphBurst=INCR4`，4-bit/24MHz；`Board_Sd` 切回
  `HAL_SD_ReadBlocks_DMA/WriteBlocks_DMA`。验证：`sdmount` OK、`sdtest PASS (38B)`、
  `log write dma test`/`log dump`、`log bench 300` 接受 300/丢弃 0、`log bench 1000` 接受 927/
  丢弃 5548B；`heap` 19360B；构建 `text 89692 / data 41092 / bss 45680`；无 CPU 补尾字。
  多块 DMA 未启用（`Board_Sd` 逐块 512B 调用）。
- **2026-12-26（日志 CPU 占用实测 + 100Hz 余量）**：开启 FreeRTOS run-time stats
  （`configGENERATE_RUN_TIME_STATS=1`、`configUSE_TRACE_FACILITY=1`，DWT CYCCNT 168MHz 时基，
  新增 `Board_Perf.c`），新增 `cpu [ms]`、`lograte [hz] [seconds]` 命令。实测：
  空载 0.1%；`lograte 100 5`（500 条 × 76B）CPU busy **0.5%**（shell 0.1%、log 0.2%）；
  `lograte 500 5`（2500 条）CPU busy **2.0%**（shell 0.7%、log 1.1%）；100Hz 无丢包。
  串口 115200 同速率 64B/条约占 56% 带宽（加头 66%）/每帧阻塞 5.6ms；对比见
  [Docs/Logging.md](Docs/Logging.md) 6.1。结论：100Hz LQR/EKF（10ms 周期）下日志 0.5% CPU、
  优先级 1，不构成瓶颈；控制任务不要调用 `FlushWait`/`f_sync`。构建
  `text 91736 / data 41092 / bss 46568`；heap 空闲 19248B；无 warning。
- **2026-12-26（LC307 光流驱动 + USART3 接入）**：按 `资料/光流计/WHEELTEC LC307光流模块附送资料`
  核对实际协议（19200、50 Hz、14 B 帧：`FE 0A`、int16 flow_x/y、timespan、预留 ground_distance=999、
  valid/quality 0/0xF5、version、XOR[2..11]、尾 0x55；旧 F570 的 bufcount/0xAA 不再使用）。
  新增 `Drivers/LC307`（解析 + 162 组配置命令）、`Board_Flow`（USART3 PD8/PD9 CN10，RX ISR→
  StreamBuffer，flow 任务 prio 2/1024 字，监听 1.5s → 配置 → 重试；无数据 2s 重初始化）、
  `Board_ShellFlow`（`flow status/test/init/decode`）；更新 README/BSP README/Drivers/AGENTS/
  Docs OpticalFlow。验证：离线合法帧解析正确、错尾被拒；构建 `text 95688 / data 41092 / bss 46696`、
  heap 14640B、无 warning；上板未接模块时 `ready=0`、`config_try` 递增。实机模块待接 CN10
  后验证 `flow status`/`flow test` 并标定高度/符号。
  共享库副本已放到 `D:\micor_process_prj\OpenLib\驱动\LC307`（与工程 `Drivers/LC307` 源码同步），
  并更新该目录 `README.md`（三项驱动库说明）。
- **2026-12-26（HWT101 实时接入 + bench 台架测试）**：新增 `Board_Imu`（USART2/115200，
  `imu` 任务 + 快照，`USART2_IRQHandler`）；`imu` 命令补实时 `status/live/init`，修复
  `imu decode` 为 22 个连续 hex；`bench sensors [ms]` 同时采样 LC307+HWT101 并给 PASS/FAIL，
  `bench motor <id> [rpm] [ms]` 自动 enable/speed/query/stop/disable 并给 reply/PASS/FAIL；
  新增 [Docs/BenchTest.md](Docs/BenchTest.md)。构建 `text 99852 / data 41092 / bss 46792`，
  无 warning；主机侧 HWT101/LC307 解析样例通过（yaw=90、omega=1000、flow x=1 y=-2 q=245）。
  当前板子未连接（COM18/ST-Link 未枚举），`imu`/`bench` 实机结果待上板补测。
- **2026-12-27（100Hz 麦轮里程计 + HWT101 EKF）**：新增 `Model/KF` 纯 C 6 状态 EKF + X 型
  麦轮运动学/里程计、`Board_Motor`（4 电机共享）、`Board_Localization`（100 Hz 任务，配置
  FL1/FR2/RR3/RL4、5.18、轮径 7.7 cm、车宽 20.912 cm/车长 12.14 cm 暂按轮心距）、
  `Board_ShellEkf`（`ekf`）。主机仿真 35 s：纯里程计 pos/yaw RMS 0.354 m/11.80°，
  纯陀螺 yaw 0.56°，EKF 0.0132 m/0.14°（仿真非实车）。构建
  `text 110100 / data 41092 / bss 46936`，无 warning；机器未连，实车标定/验证待做；
  光流尚未接入。新增 [Docs/Localization.md](Docs/Localization.md)。
- **2026-12-27（远程 CMSIS-DAP 烧录 + EKF 上板排查）**：识别 Horco CMSIS-DAP v2
  （VID:PID `0xFAED:0x4870`，serial `700414658454`，UART=COM8）；OpenOCD 用
  `interface/cmsis-dap.cfg` + `target/stm32f4x.cfg`；修复 `flash.sh` 的 MSYS `/mnt/<drive>`
  路径转换后 `bash flash.sh --no-build -i cmsis-dap` 烧录 `Verified OK`。上板实测
  `heap` 空闲 7784 B、HWT101 `imu status` ready=1/csum_err=0、`flow` ready=0（未接）。
  **发现并修正**：`ekf` 上电自动查询在无电机时让 `ekf` 占 60.2% CPU 并导致 `imu` checksum
  错误；改为 `BOARD_EKF_AUTO_START=0` 默认不查询、失败 1 s 重试；默认关闭时 `cpu 1000`
  CPU busy 1.9%（ekf 0.3%），11 s 内 IMU csum_err=0；手动 `ekf start` 无电机仍约 8.3%
  （ekf 6.4%）。当前 `can` 无电机/总线悬空：REC=255/LEC=1；接车后再标定 `ekf start`。
- **2026-12-27（四轮方向实测 + 右侧电机取反）**：四个电机上电后全部应答；原始四轮同向
  命令下 HWT101 yaw 转动约 59°，确认右侧 FR/RR 方向与左侧相反。`BOARD_WHEEL_SIGN_FR/RR`
  改 -1；修正后前/后/左/右 yaw 变化分别 -1.68°/+2.04°/-2.0°/-0.35°，四轮计数方向一致。
  同时 `EMM42_RX_QUEUE_SIZE` 16→32、`LOC_QUERY_WAIT_MS` 3→5（bss 47256）。EKF 使能时
  仍 `wheel ok=0`、CAN TEC≈149~182；EKF 关闭时 txerr=0，说明 EKF 轮速链路受 CAN 丢帧/
  物理层制约，尚未验证；期间 stop 命令丢失一次，已重复 stop 确认四轮 speed=0。
- **2026-12-27（EKF 位置查询模式跑通 + 四向实测）**：把 100Hz 查询从 12 帧/拍（位置+速度+
  电流）改为 4 位置/拍 + 10Hz 电流；轮速由位置差/实际采样间隔算，修复 CAN 丢帧时用固定
  10ms dt 把速度放大数倍的问题（间隔 >100ms 跳过轮速更新）。实车 `wheel ok=1`，80rpm/1.2s
  前/后/左/右车体系位移约 +0.117/-0.114/+0.115/-0.114m，与纯里程计差约 1cm；CAN TEC 回
  0~8；构建 `text 110148 / data 41092 / bss 47256`。用户确认轮向定义：FL/RL 正、FR/RR 负，
  与 `BOARD_WHEEL_SIGN_FL/FR/RR/RL=+1/-1/-1/+1` 一致。
- **2026-12-27（SerialShell 串口终端）**：子智能体交付 `Tools/SerialShell`（Python/Tkinter +
  随附 pyserial）：每键立即发送、Tab/Delete/Backspace/方向键/历史、ANSI、日志；49 项测试 +
  smoke 全过；主智能体用 SerialLink 在真实 COM8 验证 Delete/Tab；启动
  `start_serial_shell.bat`。详见 `Tools/SerialShell/README.md`、`TEST_REPORT.md`。
- **2026-12-27（Emm42 同步控制）**：新增 `Board_Motor_SetWheelRpmSync`（逐轮 sync=1、
  ACK 后 `FF 66` 触发）、`bench move`/`bench trigger`/`motor speed ... sync`；单电机 sync
  已验证（F6/02、地址/广播触发）；四轮 `bench move` 因 CAN 长帧丢包 ACK 不齐，安全门禁
  阻止触发，待查 120Ω 终端/线束；`flash.sh --speed 500` 可恢复 2MHz 卡住的烧录。
- **2026-12-27（直行/横行 LQR + `control`）**：`Model/Lqr` 纯 C 内环 LQR + 外环 P，
  DARE 默认 K，主机 9 场景×5 种子 `TEST PASS`；`Board_Control` 100Hz 任务 + `control`
  `status/stop/hold/move/vel`，启动四轮 ACK 预检；构建 `text 119376 / data 41096 / bss 47512`。
  实车闭环待 CAN 终端修复后验证；`control` 与 `bench move` 同样受四轮长帧 ACK 约束。
- **2026-12-30（地线复测 + 双 CAN 实现）**：地线重做后 EKF 单独仍 `TEC=105`、零速 hold 仍
  RL4 7/8 丢（`fresh=0B`、`missed+397`、`lost_ms≤160`），无改善。手册确认 ZDT_CAN 无信号地、
  同步触发为广播 `00 FF 66 6B`（只有 ID1 回复）。用户确认左/右双 CAN 后：`Board_Config.h`
  加 `BOARD_MOTOR_CAN_*`；`Board_Can` 支持 CAN2（bank14、RX0/TX 向量、两路 NVIC）；
  `Core/Src/can.c` + `.ioc` CAN2 改 1Mbps/ABOM/NART；`Board_Motor` 按 ID 选总线、两路广播触发；
  `can` 打印两路、`bench trigger 0` 两路广播。构建 `text 127344 / data 41100 / bss 51960`
  无 warning；`Test/control_trace`、`Model/KF`、`Model/Lqr` 全过；**待改线后烧录实测**。
