#ifndef BOARD_CONTROL_TEST_H
#define BOARD_CONTROL_TEST_H

#include <stdint.h>
#include "Board_ShapePath.h"

// 自动路径测试任务：方波（control test）以及矩形/五角星/心形（control shape）。
// 每段都调用 Board_Control_StartMove，到位后记录该段误差；每圈结束记录闭环误差，
// 全部结束后记录相对起点漂移。所有形状相对起点/当前 yaw 的局部坐标系：
// x=当前前方、y=当前左方；闭合形状最后回到起点。
// 通过 `control test ...` / `control shape ...` 启动，
// `control test status` 或 `control shape status` 查看，`... stop` 中止。

#define BOARD_CONTROL_TEST_MAX_LOOPS 10U

typedef enum
{
    BOARD_TEST_POSE,
    BOARD_TEST_START,
    BOARD_TEST_RUN,
    BOARD_TEST_CLOSURE
} Board_ControlTest_Phase_t;

typedef struct
{
    uint8_t active;
    uint8_t done;
    uint8_t failed;
    uint8_t shape;            // Board_Shape_t
    uint8_t loops_total;
    uint8_t loops_done;
    uint8_t leg;              // 当前段：方波 0=前 1=左 2=后 3=右；其他形状为路径点索引
    uint8_t legs_total;       // 每圈段数：方波/矩形 4、星形 5、心形 24
    uint8_t legs_done;
    uint8_t fail_loop;
    uint8_t fail_leg;
    int8_t fail_reason;       // Board_Control_Reason_t，或负数（启动失败）
    uint8_t phase;            // Board_ControlTest_Phase_t，失败后保持
    int8_t start_rc;          // 本段 StartMove 返回值

    uint32_t elapsed_ms;
    uint32_t leg_timeout_ms;
    uint16_t speed_mm_s;      // heart_vel 的设定速度；其他形状为 0
    float distance_m;         // 方波边长（兼容旧字段/测试）
    float size_a_m;           // 方波/矩形宽、星形直径、心形宽
    float size_b_m;           // 矩形高；其他形状为 0

    float start_x;
    float start_y;
    float start_yaw;
    float end_x;
    float end_y;
    float end_yaw;

    float closure_m;          // 全部结束后相对起点的位置误差
    float yaw_drift_rad;      // 全部结束后相对起点的 yaw 漂移
    float max_leg_err_m;      // 各段到位时控制状态 ex/ey 模的最大值
    float max_leg_yaw_rad;    // 各段到位时 eyaw 绝对值的最大值
    float loop_closure_m[BOARD_CONTROL_TEST_MAX_LOOPS];
    float loop_yaw_rad[BOARD_CONTROL_TEST_MAX_LOOPS];

    // 供电板/电机母线观测（轮序 FL,FR,RL,RR）：测试期间母线最低电压、最大相电流。
    // vbus_rest 为测试开始前（静止、电机未使能/零速）的母线电压；0 表示未采到。
    uint16_t vbus_rest_mv[4];
    uint16_t vbus_min_mv[4];
    uint16_t curr_max_ma[4];
} Board_ControlTest_Result_t;

int Board_ControlTest_Start(uint16_t loops, float distance_m, uint32_t leg_timeout_ms);
// 形状测试（固定 1 圈）：矩形 size_a=宽/size_b=高；五角星 size_a=外接圆直径；
// 心形 size_a=宽（size_b 忽略）。起点/方向为当前位姿与当前 yaw。
int Board_ControlTest_StartShape(Board_Shape_t shape, float size_a_m, float size_b_m,
                                 uint32_t leg_timeout_ms);
// 心形速度曲线：用心形方程取当前时刻参考点，按方程斜率给方向、速度幅值固定为 speed_mps，
// 当前实际位置参与误差修正；width_m 是左右总宽。走完曲线后回到心尖保持 500ms。
int Board_ControlTest_StartHeartVelocity(float width_m, float speed_mps);
void Board_ControlTest_Stop(void);
uint8_t Board_ControlTest_IsActive(void);
uint8_t Board_ControlTest_GetResult(Board_ControlTest_Result_t *out);

#endif /* BOARD_CONTROL_TEST_H */
