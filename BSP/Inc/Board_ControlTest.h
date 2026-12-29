#ifndef BOARD_CONTROL_TEST_H
#define BOARD_CONTROL_TEST_H

#include <stdint.h>

// 自动方波测试任务：前进 D -> 左移 D -> 后移 D -> 右移 D，循环 N 次。
// 每段都调用 Board_Control_StartMove（相对当前位姿），到位后记录该段误差；
// 每 4 段结束后记录一次闭环误差，全部结束后记录相对起点漂移。
// 通过 `control test [loops] [dist_mm] [leg_timeout_ms]` 启动，
// `control test status` 查看进度/结果，`control test stop` 中止。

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
    uint8_t loops_total;
    uint8_t loops_done;
    uint8_t leg;              // 当前段 0=前 1=左 2=后 3=右
    uint8_t legs_done;
    uint8_t fail_loop;
    uint8_t fail_leg;
    int8_t fail_reason;       // Board_Control_Reason_t，或负数（启动失败）
    uint8_t phase;            // Board_ControlTest_Phase_t，失败后保持
    int8_t start_rc;          // 本段 StartMove 返回值

    uint32_t elapsed_ms;
    uint32_t leg_timeout_ms;
    float distance_m;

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
void Board_ControlTest_Stop(void);
uint8_t Board_ControlTest_IsActive(void);
uint8_t Board_ControlTest_GetResult(Board_ControlTest_Result_t *out);

#endif /* BOARD_CONTROL_TEST_H */
