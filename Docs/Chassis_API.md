# 底盘上层接口（Board_Chassis）

> 上层只包含 `BSP/Inc/Board_Chassis.h`。`Board_Control`、`Board_Localization`、`Board_Motor` 是下层实现，
> 上层不要直接调用；调试 Shell 可继续用 `control`/`ekf`/`yaw` 等命令排查问题。
>
> 当前下层：3 状态位置 EKF `[x,y,yaw]`（四轮里程计 + HWT101，光流仅诊断） + 默认 **PD+前馈** 控制。
> 本文档描述的是上层契约，不要求上层了解控制器状态机内部细节。

## 1. 初始化与职责边界

```text
上 层 任 务  ->  Board_Chassis  ->  Board_Control + Board_Localization  ->  Board_Motor / CAN
                                                       |
                                     调试 Shell / Board_ControlTest（仅调试）
```

- `App_Init()` 在 CAN、电机、IMU/光流初始化之后调用 `Board_Chassis_Init()`；
  它会依次创建定位 EKF 任务和控制任务，并保证重复调用不会重复创建任务。
- `Board_Chassis_Init()` 不自动打开 EKF。上层需要定位时调用 `Board_Chassis_EnableLocalization()`，
  然后等 `Board_Chassis_IsReady() == 1` 再发起运动。
- 上层调用 `Board_Chassis_EnableLocalization()` 时，如果 EKF 从停用变为启用，**原点会复位到当前位姿**；
  运行中需要重新建原点用 `Board_Chassis_ResetPose()`。
- `Board_Chassis_DisableLocalization()` 和 `Board_Chassis_ResetPose()` 都会先停止控制；
  不要在运动过程中把它们当作无扰动的开关。

## 2. 坐标系、单位与位姿

- 原点：最近一次 EKF 复位的位姿。若 EKF 停用后重新启用，原点为启用时的位姿。
- 正方向：`x` 向前、`y` 向左、`yaw` 逆时针为正。
- 单位：位置 m，角度 rad，线速度 m/s，角速度 rad/s。
- `Board_Chassis_Pose_t.vx/vy` 是车体系速度（前/左），不是世界系速度。

```c
typedef struct {
    float x, y, yaw;       // 世界系位姿，m / rad
    float vx, vy, omega;   // 车体系速度，m/s、rad/s
    uint8_t valid;         // 位姿有效
    uint8_t enabled;       // EKF 已启用
    uint8_t ready;         // 启用 + valid + wheel_ok，可直接起步预检
} Board_Chassis_Pose_t;
```

## 3. 接口分组

### 3.1 生命周期与定位

| 接口 | 说明 | 返回 |
| --- | --- | --- |
| `void Board_Chassis_Init(void)` | 初始化定位与控制任务；App 已调用；可重复调用 | 无 |
| `int Board_Chassis_EnableLocalization(void)` | 打开 EKF；从关到开会复位原点 | `OK` / 下层错误 |
| `int Board_Chassis_DisableLocalization(void)` | 先停控制，再关闭 EKF | `OK` / `NOT_READY` |
| `int Board_Chassis_ResetPose(void)` | 先停控制，再请求 EKF 原点归零 | `OK` / `NOT_READY` |
| `uint8_t Board_Chassis_IsReady(void)` | EKF 启用、位姿有效、四轮位置反馈齐 | 1=可起步 |
| `uint8_t Board_Chassis_GetPose(Board_Chassis_Pose_t *out)` | 读取位姿快照 | 1=读到；0=参数/下层失败 |
| `uint8_t Board_Chassis_GetStatus(Board_Chassis_Status_t *out)` | 读取控制状态 + 当前位姿 | 1=成功；0=参数/下层失败 |

### 3.2 运动命令

所有运动命令都是**非阻塞**的：返回 0 仅表示命令已通过预检并启动，不表示已经到位。
到位/失败用 `Board_Chassis_GetStatus()` 或 `Board_Chassis_IsBusy()` 查询。

| 接口 | 语义 | 自动停车 |
| --- | --- | --- |
| `int Board_Chassis_Move(float dx, float dy, uint32_t timeout_ms)` | 相对当前车体移动：`dx` 前，`dy` 左，m；保持当前 yaw | 到位 + 300ms settle 后 TARGET |
| `int Board_Chassis_MoveTo(float x, float y, uint32_t timeout_ms)` | 移动到世界系绝对点；保持当前 yaw；内部按当前位姿换成车体系增量 | 同上 |
| `int Board_Chassis_TurnTo(float yaw_rad, uint32_t timeout_ms)` | 原地转到绝对 yaw；位置保持 | 到位 + settle 后 TARGET |
| `int Board_Chassis_TurnBy(float delta_rad, uint32_t timeout_ms)` | 相对当前 yaw 转 `delta_rad`；内部处理 ±π 回绕 | 同上 |
| `int Board_Chassis_Hold(uint32_t timeout_ms)` | 位置保持；`timeout_ms=0` 一直保持 | 超时或 Stop 才停 |
| `int Board_Chassis_SetVelocity(float vx, float vy, uint32_t timeout_ms)` | 车体系速度模式，`vx` 前、`vy` 左；保持当前 yaw | 超时或 Stop；不会自动 TARGET |
| `int Board_Chassis_UpdateTarget(float x, float y, uint32_t timeout_ms)` | 位置模式运行中只更新世界系目标，不重新 Stop/预检 | 仅当前在位置模式有效 |
| `int Board_Chassis_UpdateVelocity(float vx, float vy)` | 速度模式运行中只更新车体系速度前馈，不重新 Stop/预检 | 仅当前在速度模式有效 |
| `int Board_Chassis_Stop(void)` | 立即停车并失能四轮 | — |
| `uint8_t Board_Chassis_IsBusy(void)` | 控制任务是否正在执行命令 | — |

**命令抢占语义**：新的 `Move/MoveTo/TurnTo/TurnBy/Hold/SetVelocity` 会先停止正在执行的命令，再预检并启动。
如果预检失败，车会保持停止，不会恢复旧命令。需要“不打断、改目标”时使用
`UpdateTarget` / `UpdateVelocity`，或上层自己做状态管理。

**到位判据**（下层控制环）：位置误差 < 8mm、平移速度 < 30mm/s、yaw 误差 < 2°，
并连续满足 300ms 后自动 TARGET 停车。`TurnTo/TurnBy` 是原地 yaw 目标模式，
大角度起步不会触发 25°/500ms 的 yaw 保护；位置模式仍要求四轮位置反馈齐全才预检通过。
`timeout_ms` 单位 ms；`Move/MoveTo/TurnTo/TurnBy/SetVelocity` 需 >=100ms（`Hold` 允许 0 表示无限），
超时后底层按 `TIMEOUT` 停车。

**速度与加速度**：下层当前车体速度上限为 1.0m/s（`BOARD_CONTROL_MAX_VEL_MPS`），
加速度/减速度限幅由低层配置决定（当前约 0.5 / 4.0 m/s²）；上层应按场景自行限速并给足超时。
最终比赛速度目标不是接口自动保证的约束。

## 4. 状态与原因

```c
typedef enum {
    BOARD_CHASSIS_STATE_IDLE = 0,
    BOARD_CHASSIS_STATE_RUNNING,
    BOARD_CHASSIS_STATE_DONE,
    BOARD_CHASSIS_STATE_STOPPED,
    BOARD_CHASSIS_STATE_FAILED
} Board_Chassis_State_t;

typedef enum {
    BOARD_CHASSIS_MODE_IDLE = 0,
    BOARD_CHASSIS_MODE_POSITION,  // Move/MoveTo/Turn/Hold
    BOARD_CHASSIS_MODE_VELOCITY
} Board_Chassis_Mode_t;
```

状态映射：

| 状态 | 含义 |
| --- | --- |
| `IDLE` | 无动作、无历史结果（复位后尚未发命令） |
| `RUNNING` | 控制任务正在执行 |
| `DONE` | 位置/转向命令自动 TARGET 到位 |
| `STOPPED` | 被 `Board_Chassis_Stop()`（或 Disable/Reset 的前置停止）停止 |
| `FAILED` | 超时、EKF/缺轮、CAN 预检失败、yaw/控制保护等异常停车 |

`Board_Chassis_Status_t.reason` 给出停止原因：
`NONE / TARGET / STOPPED / TIMEOUT / LOCALIZATION / BUS / CONTROL / YAW`。
`SetVelocity` 和 `Hold` 没有位置 TARGET 语义：超时会变成 `FAILED + TIMEOUT`，
显式 `Stop()` 会变成 `STOPPED`。

`GetStatus` 还会返回目标 `x_ref/y_ref/yaw_ref`、当前位姿、误差 `ex/ey/eyaw`、
控制输出 `vx_cmd/vy_cmd/omega_cmd` 和 `ready/localization_enabled/localization_valid`。
这些字段用于上层监控；不要依赖内部控制器模式或调试字段。

## 5. 返回码

| 返回码 | 含义 |
| --- | --- |
| `BOARD_CHASSIS_OK (0)` | 成功（命令已通过预检并启动，或读取成功） |
| `BOARD_CHASSIS_ERR_ARG (-1)` | 参数非法（NaN/超范围/timeout 过短等） |
| `BOARD_CHASSIS_ERR_LOCALIZATION (-2)` | EKF 未启用/无效/缺轮/位姿读取失败，或预检时 EKF 拒绝 |
| `BOARD_CHASSIS_ERR_BUS (-3)` | CAN/电机预检失败 |
| `BOARD_CHASSIS_ERR_NOT_READY (-4)` | 底盘未初始化或下层未就绪 |
| `BOARD_CHASSIS_ERR_FAULT (-5)` | 其他内部错误 |

对于 `MoveTo`/`TurnBy` 需要当前位姿的命令，如果 EKF 未启用或快照无效，会直接返回
`ERR_LOCALIZATION`，不会启动控制。`Move`/`TurnTo` 需要当前位姿时由下层预检处理，
同样会返回 `ERR_LOCALIZATION`。`can` 中出现 CAN bus-off 时，四轮反馈缺失，预检会失败；
先看 `can` 的 `BOFF/TEC` 和 `ekf status` 的 `fresh/wheel_ok`。

## 6. 最小使用示例

上层任务示例（假设 `App_Init` 已执行；不要在 Shell 调 `control` 的同时运行）：

```c
#include "Board_Chassis.h"
#include "FreeRTOS.h"
#include "task.h"

void Navigation_Task(void *arg)
{
    Board_Chassis_Status_t st;
    (void)arg;

    if (Board_Chassis_IsReady() == 0U)
    {
        (void)Board_Chassis_EnableLocalization();
    }
    while (Board_Chassis_IsReady() == 0U)
    {
        vTaskDelay(pdMS_TO_TICKS(20U));
    }

    if (Board_Chassis_MoveTo(1.0f, 0.5f, 30000U) == BOARD_CHASSIS_OK)
    {
        while (Board_Chassis_IsBusy() != 0U)
        {
            vTaskDelay(pdMS_TO_TICKS(10U));
        }
        if ((Board_Chassis_GetStatus(&st) != 0U) &&
            (st.state == BOARD_CHASSIS_STATE_DONE))
        {
            // 到位
        }
        else
        {
            // st.state == FAILED，st.reason 表示超时/EKF/CAN/yaw 等
        }
    }
    // 上层应持续检查失败原因并决定停车/重试/复位
    vTaskDelete(NULL);
}
```

连续速度示例（上层自行闭环时）：

```c
(void)Board_Chassis_SetVelocity(0.3f, 0.0f, 60000U);
while (Board_Chassis_IsBusy() != 0U)
{
    // 每 20~50ms 可 UpdateVelocity 调整前馈，不重新预检
    (void)Board_Chassis_UpdateVelocity(0.3f, 0.0f);
    vTaskDelay(pdMS_TO_TICKS(20U));
}
(void)Board_Chassis_Stop();
```

## 7. 并发与安全约束

- **运动命令串行发起**：建议一个上层导航任务负责发命令；状态/位姿读取可以从其他任务调用。
  下层命令接口本身不做上层命令锁，不要两个任务同时发不同运动命令。
- **调试 Shell 与上层互斥**：`control move/vel/test/shape`、`yaw hold/step`、`ekf stop` 等会直接改变下层状态；
  上层运行时不要用调试 Shell 发运动命令。需要停车用 `Board_Chassis_Stop()`，不要靠 Shell。
- **不要直接调用下层**：上层不要包含/调用 `Board_Control_*`、`Board_Localization_*`、`Board_Motor_*`；
  需要新能力时在底盘接口上增加，保持下层实现可替换。
- **EKF 失效/缺轮**：`IsReady()` 会变 0；运行中 EKF 缺轮/保护会由下层自动停车并给出 `failed`。
- **CAN1/CAN2 健康**：CAN1 上有 FL/RL（ID1/ID3），CAN2 上有 FR/RR（ID2/ID4）；任意一条总线 bus-off 都会导致
  起步预检失败（`ERR_LOCALIZATION` 或 `ERR_BUS`）。测试任务默认关闭周期电压查询，避免无 ACK 查询再次拉高 TEC。
  上层应把 `Board_Chassis_GetStatus` 的失败原因上报给诊断/安全策略。
- **实时性**：命令调用内部可能做一次四轮预检（短时间完成）；不要在高频控制循环里每个周期都调用
  `Move`/`MoveTo`，连续控制用 `UpdateTarget` / `UpdateVelocity`。
- **无运行期动态内存**：接口不在运行期 malloc；任务栈/队列/互斥量在初始化阶段由下层固定分配。

## 8. 构建与测试

```text
mingw32-make -C Test/chassis_api run CC=gcc
mingw32-make -j8
```

`Test/chassis_api` 用模拟的下层模块验证生命周期、位姿/状态映射、命令参数转换、yaw 回绕和错误码映射。
`Test/shape_path` 仍用真实路径/控制测试代码验证形状测试；它不属于上层运动接口。
