// 自动方波测试任务：前/左/后/右各 D 米，循环 N 次，记录每段/每圈/最终精度。
#include "Board_ControlTest.h"
#include "Board_Control.h"
#include "Board_Localization.h"
#include "Board_Motor.h"
#include "emm42_motor.h"
#include "FreeRTOS.h"
#include "task.h"
#include <math.h>
#include <string.h>

#define TEST_TASK_STACK_WORDS 512U
#define TEST_TASK_PRIO        4U
// 形状连续路径：离目标点小于该半径就切到下一段（不再等 TARGET/预检/120ms）。
// 心形最短段约 27mm（默认 800mm 宽），20mm 可保留这些短段不跳过。
#define TEST_SHAPE_SWITCH_M   0.02f
#define TEST_SHAPE_POLL_MS    10U
// 形状/方波测试的周期母线电压查询：默认关闭。ID1/ID2 无 ACK 的电压查询会把 CAN TEC 拉高
// （之前已实测到 TEC≈170 并可能 bus-off）；测试任务只保留 snapshot 的电流统计，不再发包查电压。
#ifndef BOARD_CONTROL_TEST_VBUS_QUERY
#define BOARD_CONTROL_TEST_VBUS_QUERY 0
#endif
// 心形速度曲线：用当前位置找心形上最近点/斜率，速度幅值固定为设定值。
#define HEART_VEL_MAX_MPS     0.90f
#define HEART_VEL_KP          2.0f   // 1/s，位置误差 -> 方向修正
#define HEART_VEL_POLL_MS     10U
#define HEART_VEL_ARC_SAMPLES 128U   // 心形采样表（位置+弧长），按当前位置找最近段
#define HEART_VEL_SEARCH_BACK 4U     // 最近点搜索：上一采样点向后 4 点
#define HEART_VEL_SEARCH_AHEAD 32U   // 最近点搜索：向前 32 点（~640mm @800mm 宽）
#define HEART_VEL_DONE_U 0.90f       // 最后一段走到 90% 即停，不在尖点来回追
#define HEART_VEL_DONE_RADIUS_M 0.005f // 已过顶部后回到心尖 5mm 内也停

static Board_ControlTest_Result_t s_result;
static TaskHandle_t s_task;
static volatile uint8_t s_running;
static volatile uint8_t s_stop_request;
static uint16_t s_loops;
static float s_distance_m;
static uint32_t s_leg_timeout_ms;
static uint16_t s_speed_mm_s;
static uint8_t s_legs_total = 4U;
static float s_point_x[BOARD_SHAPE_MAX_POINTS];
static float s_point_y[BOARD_SHAPE_MAX_POINTS];
static float s_heart_arc[HEART_VEL_ARC_SAMPLES + 1U];
static float s_heart_x[HEART_VEL_ARC_SAMPLES + 1U];
static float s_heart_y[HEART_VEL_ARC_SAMPLES + 1U];

static float Test_Wrap(float angle)
{
    while (angle > 3.14159265f)
    {
        angle -= 6.28318531f;
    }
    while (angle < -3.14159265f)
    {
        angle += 6.28318531f;
    }
    return angle;
}

// 轮序与 EKF 一致：FL(1), FR(2), RL(4), RR(3)。每 200ms 查一次母线电压，
// 电流由 EKF 10Hz 查询更新；记录测试期间最低母线电压/最大相电流，用于评估供电板压降。
static uint32_t s_next_voltage_query;

static void Test_SamplePower(uint32_t now, uint8_t force_query)
{
    static const uint8_t ids[4] = {BOARD_MOTOR_FL, BOARD_MOTOR_FR,
                                   BOARD_MOTOR_RL, BOARD_MOTOR_RR};
    uint8_t query = force_query;
    uint8_t i;

    if ((int32_t)(now - s_next_voltage_query) >= 0)
    {
        query = 1U;
        s_next_voltage_query = now + 200U;
    }
    for (i = 0U; i < 4U; i++)
    {
        emm42_motor_t *motor = Board_Motor_GetPosition(ids[i]);
        emm42_motor_snapshot_t snap;

        if (motor == NULL)
        {
            continue;
        }
        if ((query != 0U) && (BOARD_CONTROL_TEST_VBUS_QUERY != 0))
        {
            (void)emm42_motor_query_voltage(motor);
        }
        emm42_motor_get_snapshot(motor, &snap);
        if (snap.bus_voltage_mv > 0U)
        {
            if ((s_result.vbus_min_mv[i] == 0U) ||
                (snap.bus_voltage_mv < s_result.vbus_min_mv[i]))
            {
                s_result.vbus_min_mv[i] = snap.bus_voltage_mv;
            }
        }
        if (snap.phase_current_ma > s_result.curr_max_ma[i])
        {
            s_result.curr_max_ma[i] = snap.phase_current_ma;
        }
    }
}

static uint8_t Test_GetPose(float *x, float *y, float *yaw)
{
    Board_Localization_Snapshot_t snap;

    if ((Board_Localization_GetSnapshot(&snap) == 0U) || (snap.valid == 0U))
    {
        return 0U;
    }
    *x = snap.x;
    *y = snap.y;
    *yaw = snap.yaw;
    return 1U;
}

// 局部点 (forward,left) 按每圈起点 yaw 转到世界系，再由当前 yaw 转成 StartMove 需要的
// 车体系增量。这样每段都以“世界目标点”为准，段间 yaw 小漂移不会把剩余图形转歪。
static void Test_LoopTargetWorld(float loop_x, float loop_y, float loop_yaw,
                                 float px, float py, float *wx, float *wy)
{
    const float c = cosf(loop_yaw);
    const float s = sinf(loop_yaw);

    *wx = loop_x + c * px - s * py;
    *wy = loop_y + s * px + c * py;
}

static void Test_WorldDeltaToBody(float cur_x, float cur_y, float cur_yaw,
                                  float wx, float wy, float *dx, float *dy)
{
    const float dxw = wx - cur_x;
    const float dyw = wy - cur_y;
    const float c = cosf(cur_yaw);
    const float s = sinf(cur_yaw);

    *dx = c * dxw + s * dyw;
    *dy = -s * dxw + c * dyw;
}

static void Test_Fail(uint8_t loop, uint8_t leg, int8_t reason)
{
    s_result.failed = 1U;
    s_result.fail_loop = loop;
    s_result.fail_leg = leg;
    s_result.fail_reason = reason;
    if (reason < 0)
    {
        Board_Control_Stop();
    }
    else
    {
        Board_Control_StopWithReason((Board_Control_Reason_t)reason);
    }
}

static int8_t Test_MapMoveError(int rc)
{
    if (rc == BOARD_CONTROL_ERR_EKF)
    {
        return (int8_t)BOARD_CONTROL_REASON_EKF;
    }
    if (rc == BOARD_CONTROL_ERR_BUS)
    {
        return (int8_t)BOARD_CONTROL_REASON_BUS;
    }
    return (int8_t)rc;
}

// 形状连续执行：第一段用 StartMove（唯一一次预检），之后每到一个点前 20mm 就用
// UpdateTarget 切下一段，保持控制器 active、不 Stop/不重新预检/不等 300ms settle。
// 只有最后一段让控制器正常 TARGET 停车。极少数没赶上切换就 TARGET 的点退回 StartMove。
static void Test_RunShapeContinuous(uint32_t start_ms, float origin_x,
                                    float origin_y, float origin_yaw)
{
    uint8_t leg = 0U;
    uint32_t leg_deadline;
    float min_dist;
    float cur_x;
    float cur_y;
    float cur_yaw;
    float target_x = 0.0f;
    float target_y = 0.0f;

    s_result.phase = BOARD_TEST_START;
    s_result.leg = 0U;
    s_result.start_rc = 0;
    s_result.elapsed_ms = HAL_GetTick() - start_ms;
    if ((s_legs_total == 0U) || (Test_GetPose(&cur_x, &cur_y, &cur_yaw) == 0U))
    {
        Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_EKF);
        return;
    }
    Test_LoopTargetWorld(origin_x, origin_y, origin_yaw,
                         s_point_x[1], s_point_y[1], &target_x, &target_y);
    {
        float dx;
        float dy;
        int rc;

        Test_WorldDeltaToBody(cur_x, cur_y, cur_yaw, target_x, target_y, &dx, &dy);
        rc = Board_Control_StartMove(dx, dy, s_leg_timeout_ms);
        s_result.start_rc = (int8_t)rc;
        if (rc != BOARD_CONTROL_OK)
        {
            Test_Fail(0U, 0U, Test_MapMoveError(rc));
            return;
        }
    }
    s_result.phase = BOARD_TEST_RUN;
    leg_deadline = HAL_GetTick() + s_leg_timeout_ms + 3000U;
    min_dist = 1e9f;

    for (;;)
    {
        Board_Control_Status_t st;
        float dist;
        uint32_t now;

        if ((s_stop_request != 0U) || (Board_Localization_IsEnabled() == 0U))
        {
            Test_Fail(0U, leg, (int8_t)BOARD_CONTROL_REASON_USER);
            return;
        }
        now = HAL_GetTick();
        if ((int32_t)(now - leg_deadline) >= 0)
        {
            Test_Fail(0U, leg, (int8_t)BOARD_CONTROL_REASON_USER);
            return;
        }
        Test_SamplePower(now, 0U);
        s_result.elapsed_ms = now - start_ms;
        if (Test_GetPose(&cur_x, &cur_y, &cur_yaw) == 0U)
        {
            Test_Fail(0U, leg, (int8_t)BOARD_CONTROL_REASON_EKF);
            return;
        }
        dist = hypotf(target_x - cur_x, target_y - cur_y);
        if (dist < min_dist)
        {
            min_dist = dist;
        }

        if (Board_Control_IsActive() == 0U)
        {
            if (Board_Control_GetStatus(&st) == 0U)
            {
                Test_Fail(0U, leg, (int8_t)BOARD_CONTROL_REASON_EKF);
                return;
            }
            if ((leg == (uint8_t)(s_legs_total - 1U)) &&
                (st.reason == (uint8_t)BOARD_CONTROL_REASON_TARGET))
            {
                if (st.max_yaw_err > s_result.max_leg_yaw_rad)
                {
                    s_result.max_leg_yaw_rad = st.max_yaw_err;
                }
                if (min_dist > s_result.max_leg_err_m)
                {
                    s_result.max_leg_err_m = min_dist;
                }
                s_result.legs_done++;
                s_result.loops_done = 1U;
                s_result.phase = BOARD_TEST_CLOSURE;
                return;
            }
            if ((leg < (uint8_t)(s_legs_total - 1U)) &&
                (st.reason == (uint8_t)BOARD_CONTROL_REASON_TARGET))
            {
                float dx;
                float dy;
                int rc;

                if (min_dist > s_result.max_leg_err_m)
                {
                    s_result.max_leg_err_m = min_dist;
                }
                s_result.legs_done++;
                leg++;
                s_result.leg = leg;
                Test_LoopTargetWorld(origin_x, origin_y, origin_yaw,
                                     s_point_x[leg + 1U], s_point_y[leg + 1U],
                                     &target_x, &target_y);
                Test_WorldDeltaToBody(cur_x, cur_y, cur_yaw, target_x, target_y,
                                      &dx, &dy);
                rc = Board_Control_StartMove(dx, dy, s_leg_timeout_ms);
                s_result.start_rc = (int8_t)rc;
                if (rc != BOARD_CONTROL_OK)
                {
                    Test_Fail(0U, leg, Test_MapMoveError(rc));
                    return;
                }
                leg_deadline = HAL_GetTick() + s_leg_timeout_ms + 3000U;
                min_dist = 1e9f;
                vTaskDelay(pdMS_TO_TICKS(TEST_SHAPE_POLL_MS));
                continue;
            }
            Test_Fail(0U, leg, (int8_t)st.reason);
            return;
        }

        if ((leg < (uint8_t)(s_legs_total - 1U)) &&
            (dist <= TEST_SHAPE_SWITCH_M))
        {
            int rc;

            if (min_dist > s_result.max_leg_err_m)
            {
                s_result.max_leg_err_m = min_dist;
            }
            s_result.legs_done++;
            leg++;
            s_result.leg = leg;
            Test_LoopTargetWorld(origin_x, origin_y, origin_yaw,
                                 s_point_x[leg + 1U], s_point_y[leg + 1U],
                                 &target_x, &target_y);
            rc = Board_Control_UpdateTarget(target_x, target_y, s_leg_timeout_ms);
            if (rc != BOARD_CONTROL_OK)
            {
                float dx;
                float dy;

                // UpdateTarget 失败通常是控制器刚好在本拍停了；退回 StartMove 重建。
                Test_WorldDeltaToBody(cur_x, cur_y, cur_yaw, target_x, target_y,
                                      &dx, &dy);
                rc = Board_Control_StartMove(dx, dy, s_leg_timeout_ms);
                if (rc != BOARD_CONTROL_OK)
                {
                    Test_Fail(0U, leg, Test_MapMoveError(rc));
                    return;
                }
            }
            s_result.start_rc = (int8_t)rc;
            if ((Board_Control_GetStatus(&st) != 0U) &&
                (st.max_yaw_err > s_result.max_leg_yaw_rad))
            {
                s_result.max_leg_yaw_rad = st.max_yaw_err;
            }
            leg_deadline = HAL_GetTick() + s_leg_timeout_ms + 3000U;
            min_dist = 1e9f;
            vTaskDelay(pdMS_TO_TICKS(TEST_SHAPE_POLL_MS));
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(TEST_SHAPE_POLL_MS));
    }
}

// 心形速度曲线：按弧长表以设定速度推进参考点，心形方程给出斜率/切线方向，
// 当前实际位置误差只修正方向（速度幅值固定）；速度模式连续运行，最后 500ms 回心尖保持。
static float Test_BuildHeartArc(float width_m)
{
    uint8_t i;
    float prev_x;
    float prev_y;

    s_heart_arc[0] = 0.0f;
    (void)Board_Shape_HeartAt(width_m, 3.14159265f,
                              &s_heart_x[0], &s_heart_y[0], NULL, NULL);
    prev_x = s_heart_x[0];
    prev_y = s_heart_y[0];
    for (i = 1U; i <= HEART_VEL_ARC_SAMPLES; i++)
    {
        float t = 3.14159265f + (6.28318531f * (float)i) /
                                     (float)HEART_VEL_ARC_SAMPLES;

        (void)Board_Shape_HeartAt(width_m, t,
                                  &s_heart_x[i], &s_heart_y[i], NULL, NULL);
        s_heart_arc[i] = s_heart_arc[i - 1U] +
                         hypotf(s_heart_x[i] - prev_x, s_heart_y[i] - prev_y);
        prev_x = s_heart_x[i];
        prev_y = s_heart_y[i];
    }
    return s_heart_arc[HEART_VEL_ARC_SAMPLES];
}

typedef struct
{
    uint8_t seg;
    uint8_t next_i;
    float u;
    float ref_x;
    float ref_y;
    float tan_x;
    float tan_y;
    float dist;
} Test_HeartNearest_t;

// 用当前实际位置在心形采样表里找最近采样点/相邻线段，再用方程精确算参考点和切线斜率。
static void Test_HeartNearest(float width_m, float px, float py, uint8_t prev_i,
                              Test_HeartNearest_t *out)
{
    uint8_t start_i;
    uint8_t end_i;
    uint8_t best_i;
    float best_d2 = 1.0e30f;
    uint8_t i;
    uint8_t segs[2];
    uint8_t seg_count = 0U;
    uint8_t best_seg = 0U;
    float best_u = 0.0f;
    float best_seg_d2 = 1.0e30f;
    float ref_x;
    float ref_y;
    float dx;
    float dy;
    float len;

    start_i = (prev_i > HEART_VEL_SEARCH_BACK)
                  ? (uint8_t)(prev_i - HEART_VEL_SEARCH_BACK)
                  : 0U;
    end_i = (prev_i > (uint8_t)(HEART_VEL_ARC_SAMPLES - HEART_VEL_SEARCH_AHEAD))
                ? (uint8_t)HEART_VEL_ARC_SAMPLES
                : (uint8_t)(prev_i + HEART_VEL_SEARCH_AHEAD);
    best_i = start_i;
    for (i = start_i; i <= end_i; i++)
    {
        float ddx = s_heart_x[i] - px;
        float ddy = s_heart_y[i] - py;
        float d2 = ddx * ddx + ddy * ddy;

        if (d2 < best_d2)
        {
            best_d2 = d2;
            best_i = i;
        }
    }
    if (best_i > 0U)
    {
        segs[seg_count++] = (uint8_t)(best_i - 1U);
    }
    if (best_i < HEART_VEL_ARC_SAMPLES)
    {
        segs[seg_count++] = best_i;
    }
    for (i = 0U; i < seg_count; i++)
    {
        uint8_t seg = segs[i];
        float ax = s_heart_x[seg];
        float ay = s_heart_y[seg];
        float bx = s_heart_x[seg + 1U];
        float by = s_heart_y[seg + 1U];
        float vx = bx - ax;
        float vy = by - ay;
        float vv = vx * vx + vy * vy;
        float u = 0.0f;
        float qx;
        float qy;
        float ddx;
        float ddy;
        float d2;

        if (vv > 1.0e-12f)
        {
            u = ((px - ax) * vx + (py - ay) * vy) / vv;
            if (u < 0.0f)
            {
                u = 0.0f;
            }
            if (u > 1.0f)
            {
                u = 1.0f;
            }
        }
        qx = ax + u * vx;
        qy = ay + u * vy;
        ddx = px - qx;
        ddy = py - qy;
        d2 = ddx * ddx + ddy * ddy;
        if (d2 < best_seg_d2)
        {
            best_seg_d2 = d2;
            best_seg = seg;
            best_u = u;
        }
    }

    {
        float t = 3.14159265f +
                  (6.28318531f * ((float)best_seg + best_u)) /
                      (float)HEART_VEL_ARC_SAMPLES;

        (void)Board_Shape_HeartAt(width_m, t, &ref_x, &ref_y, &dx, &dy);
    }
    len = hypotf(dx, dy);
    if (len < 1.0e-4f)
    {
        // 心形尖点处导数趋 0，用当前段的弦方向给一个确定的前进方向。
        dx = s_heart_x[best_seg + 1U] - s_heart_x[best_seg];
        dy = s_heart_y[best_seg + 1U] - s_heart_y[best_seg];
        len = hypotf(dx, dy);
    }
    if (len > 1.0e-6f)
    {
        dx /= len;
        dy /= len;
    }
    out->seg = best_seg;
    out->u = best_u;
    out->next_i = (best_u > 0.5f) ? (uint8_t)(best_seg + 1U) : best_seg;
    out->ref_x = ref_x;
    out->ref_y = ref_y;
    out->tan_x = dx;
    out->tan_y = dy;
    out->dist = hypotf(px - ref_x, py - ref_y);
}

// 心形速度曲线：每拍用**当前实际位置**找心形上最近线段/参数，按方程切线给方向；
// 速度幅值固定为设定值，位置误差只修正方向；走到心形末端（回到心尖）即完成。
static void Test_RunHeartVelocity(uint32_t start_ms, float origin_x,
                                  float origin_y, float origin_yaw)
{
    uint32_t run_start;
    uint32_t deadline_ms;
    float speed = (float)s_result.speed_mm_s / 1000.0f;
    float total_len;
    float max_err = 0.0f;
    uint8_t prev_i = 0U;
    float cur_x;
    float cur_y;
    float cur_yaw;
    Board_Control_Status_t st;

    s_result.phase = BOARD_TEST_START;
    s_result.leg = 0U;
    s_result.start_rc = 0;
    s_result.elapsed_ms = HAL_GetTick() - start_ms;
    if (Test_GetPose(&cur_x, &cur_y, &cur_yaw) == 0U)
    {
        Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_EKF);
        return;
    }
    {
        int rc = Board_Control_StartVelocity(0.0f, 0.0f, s_leg_timeout_ms);

        s_result.start_rc = (int8_t)rc;
        if (rc != BOARD_CONTROL_OK)
        {
            Test_Fail(0U, 0U, Test_MapMoveError(rc));
            return;
        }
    }
    total_len = Test_BuildHeartArc(s_result.size_a_m);
    if (total_len <= 0.001f)
    {
        Board_Control_Stop();
        Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_USER);
        return;
    }
    deadline_ms = (uint32_t)((total_len / speed) * 2000.0f) + 10000U;
    if (deadline_ms > 120000U)
    {
        deadline_ms = 120000U;
    }
    run_start = HAL_GetTick();
    s_result.phase = BOARD_TEST_RUN;

    for (;;)
    {
        uint32_t now = HAL_GetTick();
        uint32_t elapsed_ms = now - run_start;
        Test_HeartNearest_t near;
        float c0;
        float s0;
        float lx;
        float ly;
        float ex;
        float ey;
        float dir_x;
        float dir_y;
        float dir_norm;
        float delta;
        float c;
        float s;
        float vx_body;
        float vy_body;

        if ((s_stop_request != 0U) || (Board_Localization_IsEnabled() == 0U))
        {
            Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_USER);
            return;
        }
        if (elapsed_ms > deadline_ms)
        {
            Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_TIMEOUT);
            return;
        }
        Test_SamplePower(now, 0U);
        s_result.elapsed_ms = now - start_ms;
        if (Test_GetPose(&cur_x, &cur_y, &cur_yaw) == 0U)
        {
            Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_EKF);
            return;
        }
        if (Board_Control_IsActive() == 0U)
        {
            if (Board_Control_GetStatus(&st) == 0U)
            {
                Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_EKF);
            }
            else
            {
                Test_Fail(0U, 0U, (int8_t)st.reason);
            }
            return;
        }

        c0 = cosf(origin_yaw);
        s0 = sinf(origin_yaw);
        lx = c0 * (cur_x - origin_x) + s0 * (cur_y - origin_y);
        ly = -s0 * (cur_x - origin_x) + c0 * (cur_y - origin_y);
        Test_HeartNearest(s_result.size_a_m, lx, ly, prev_i, &near);
        prev_i = near.next_i;

        // 心尖是闭合点，尖点处切线会反向；这里用进度/距离提前收尾，绝不继续追到尖点外，
        // 否则会在心尖出现前进-后退来回修正。
        if (((near.seg >= (uint8_t)(HEART_VEL_ARC_SAMPLES - 1U)) &&
             (near.u >= HEART_VEL_DONE_U)) ||
            ((prev_i > (uint8_t)(HEART_VEL_ARC_SAMPLES / 2U)) &&
             (hypotf(lx, ly) < HEART_VEL_DONE_RADIUS_M)))
        {
            if (Board_Control_GetStatus(&st) != 0U)
            {
                s_result.max_leg_yaw_rad = st.max_yaw_err;
            }
            s_result.max_leg_err_m = max_err;
            s_result.legs_done = 1U;
            s_result.loops_done = 1U;
            s_result.phase = BOARD_TEST_CLOSURE;
            Board_Control_StopWithReason(BOARD_CONTROL_REASON_TARGET);
            return;
        }

        ex = near.ref_x - lx;
        ey = near.ref_y - ly;
        if ((near.seg == 0U) && (near.u < 0.5f))
        {
            // 从下尖出发的最初半个采样段只用外向切线，避免尖点处位置误差把车拉回去。
            dir_x = near.tan_x;
            dir_y = near.tan_y;
        }
        else
        {
            dir_x = near.tan_x + HEART_VEL_KP * ex;
            dir_y = near.tan_y + HEART_VEL_KP * ey;
        }
        dir_norm = hypotf(dir_x, dir_y);
        if (dir_norm > 1.0e-6f)
        {
            dir_x /= dir_norm;
            dir_y /= dir_norm;
        }
        else
        {
            dir_x = near.tan_x;
            dir_y = near.tan_y;
        }

        delta = cur_yaw - origin_yaw;
        c = cosf(delta);
        s = sinf(delta);
        vx_body = (c * dir_x + s * dir_y) * speed;
        vy_body = (-s * dir_x + c * dir_y) * speed;

        {
            float err = hypotf(ex, ey);

            if (err > max_err)
            {
                max_err = err;
            }
        }
        if (Board_Control_UpdateVelocity(vx_body, vy_body) != BOARD_CONTROL_OK)
        {
            if (Board_Control_GetStatus(&st) == 0U)
            {
                Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_EKF);
            }
            else
            {
                Test_Fail(0U, 0U, (int8_t)st.reason);
            }
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(HEART_VEL_POLL_MS));
    }
}

static void Test_Task(void *arg)
{
    uint32_t start_ms = HAL_GetTick();
    uint16_t loop;
    uint8_t leg;
    float start_x = 0.0f;
    float start_y = 0.0f;
    float start_yaw = 0.0f;

    (void)arg;

    if (Test_GetPose(&start_x, &start_y, &start_yaw) == 0U)
    {
        Test_Fail(0U, 0U, (int8_t)BOARD_CONTROL_REASON_EKF);
        goto done;
    }
    s_result.start_x = start_x;
    s_result.start_y = start_y;
    s_result.start_yaw = start_yaw;

    // 静止/零速基线：先查一轮电压，250ms 后再采，作为供电板空载电压参考。
    Test_SamplePower(HAL_GetTick(), 1U);
    vTaskDelay(pdMS_TO_TICKS(250U));
    Test_SamplePower(HAL_GetTick(), 1U);
    {
        uint8_t pi;
        for (pi = 0U; pi < 4U; pi++)
        {
            s_result.vbus_rest_mv[pi] = s_result.vbus_min_mv[pi];
        }
    }

    if (s_result.shape == (uint8_t)BOARD_SHAPE_HEART_VEL)
    {
        Test_RunHeartVelocity(start_ms, start_x, start_y, start_yaw);
        goto done;
    }

    if (s_result.shape != (uint8_t)BOARD_SHAPE_SQUARE)
    {
        Test_RunShapeContinuous(start_ms, start_x, start_y, start_yaw);
        goto done;
    }

    for (loop = 0U; loop < s_loops; loop++)
    {
        float loop_x = 0.0f;
        float loop_y = 0.0f;
        float loop_yaw = 0.0f;

        s_result.loops_done = loop;
        s_result.phase = BOARD_TEST_POSE;
        if (Test_GetPose(&loop_x, &loop_y, &loop_yaw) == 0U)
        {
            Test_Fail(loop, 0U, (int8_t)BOARD_CONTROL_REASON_EKF);
            break;
        }

        for (leg = 0U; leg < s_legs_total; leg++)
        {
            float dx = 0.0f;
            float dy = 0.0f;
            Board_Control_Status_t st;
            uint32_t leg_start = HAL_GetTick();
            uint32_t deadline = leg_start + s_leg_timeout_ms + 3000U;
            int rc;

            if (s_result.shape == (uint8_t)BOARD_SHAPE_SQUARE)
            {
                // 方波保持原来的逐段车体系增量，不改变既有 control test 行为。
                dx = (leg == 0U) ? s_distance_m : ((leg == 2U) ? -s_distance_m : 0.0f);
                dy = (leg == 1U) ? s_distance_m : ((leg == 3U) ? -s_distance_m : 0.0f);
            }
            else
            {
                float cur_x;
                float cur_y;
                float cur_yaw;
                float wx;
                float wy;

                if (Test_GetPose(&cur_x, &cur_y, &cur_yaw) == 0U)
                {
                    Test_Fail(loop, leg, (int8_t)BOARD_CONTROL_REASON_EKF);
                    break;
                }
                Test_LoopTargetWorld(loop_x, loop_y, loop_yaw,
                                     s_point_x[leg + 1U], s_point_y[leg + 1U],
                                     &wx, &wy);
                Test_WorldDeltaToBody(cur_x, cur_y, cur_yaw, wx, wy, &dx, &dy);
            }

            s_result.leg = leg;
            s_result.start_rc = 0;
            s_result.phase = BOARD_TEST_START;
            s_result.elapsed_ms = HAL_GetTick() - start_ms;
            if ((s_stop_request != 0U) || (Board_Localization_IsEnabled() == 0U))
            {
                Test_Fail(loop, leg, (int8_t)BOARD_CONTROL_REASON_USER);
                break;
            }
            rc = Board_Control_StartMove(dx, dy, s_leg_timeout_ms);
            s_result.start_rc = (int8_t)rc;
            if (rc != BOARD_CONTROL_OK)
            {
                int8_t reason = (int8_t)rc;
                if (rc == BOARD_CONTROL_ERR_EKF)
                {
                    reason = (int8_t)BOARD_CONTROL_REASON_EKF;
                }
                else if (rc == BOARD_CONTROL_ERR_BUS)
                {
                    reason = (int8_t)BOARD_CONTROL_REASON_BUS;
                }
                Test_Fail(loop, leg, reason);
                break;
            }
            s_result.phase = BOARD_TEST_RUN;
            while (Board_Control_IsActive() != 0U)
            {
                Test_SamplePower(HAL_GetTick(), 0U);
                if ((s_stop_request != 0U) ||
                    ((int32_t)(HAL_GetTick() - deadline) >= 0))
                {
                    Test_Fail(loop, leg, (int8_t)BOARD_CONTROL_REASON_USER);
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(20U));
            }
            if (s_result.failed != 0U)
            {
                break;
            }
            if (Board_Control_GetStatus(&st) == 0U)
            {
                Test_Fail(loop, leg, (int8_t)BOARD_CONTROL_REASON_EKF);
                break;
            }
            if (st.reason != (uint8_t)BOARD_CONTROL_REASON_TARGET)
            {
                Test_Fail(loop, leg, (int8_t)st.reason);
                break;
            }

            {
                float err = hypotf(st.ex, st.ey);
                float yaw_err = fabsf(st.eyaw);
                if (err > s_result.max_leg_err_m)
                {
                    s_result.max_leg_err_m = err;
                }
                if (yaw_err > s_result.max_leg_yaw_rad)
                {
                    s_result.max_leg_yaw_rad = yaw_err;
                }
            }
            s_result.legs_done++;
            vTaskDelay(pdMS_TO_TICKS(120U));
        }

        if (s_result.failed != 0U)
        {
            break;
        }

        s_result.phase = BOARD_TEST_CLOSURE;
        vTaskDelay(pdMS_TO_TICKS(120U));
        {
            float end_loop_x = 0.0f;
            float end_loop_y = 0.0f;
            float end_loop_yaw = 0.0f;
            if (Test_GetPose(&end_loop_x, &end_loop_y, &end_loop_yaw) == 0U)
            {
                Test_Fail(loop, 4U, (int8_t)BOARD_CONTROL_REASON_EKF);
                break;
            }
            s_result.loop_closure_m[loop] = hypotf(end_loop_x - loop_x, end_loop_y - loop_y);
            s_result.loop_yaw_rad[loop] = Test_Wrap(end_loop_yaw - loop_yaw);
        }
        s_result.loops_done = (uint8_t)(loop + 1U);
        s_result.elapsed_ms = HAL_GetTick() - start_ms;
    }

done:
    {
        float end_x = 0.0f;
        float end_y = 0.0f;
        float end_yaw = 0.0f;
        if (Test_GetPose(&end_x, &end_y, &end_yaw) != 0U)
        {
            s_result.end_x = end_x;
            s_result.end_y = end_y;
            s_result.end_yaw = end_yaw;
            s_result.closure_m = hypotf(end_x - s_result.start_x, end_y - s_result.start_y);
            s_result.yaw_drift_rad = Test_Wrap(end_yaw - s_result.start_yaw);
        }
    }
    if ((s_result.shape != (uint8_t)BOARD_SHAPE_SQUARE) &&
        (s_result.loops_done > 0U))
    {
        s_result.loop_closure_m[0] = s_result.closure_m;
        s_result.loop_yaw_rad[0] = s_result.yaw_drift_rad;
    }
    s_result.elapsed_ms = HAL_GetTick() - start_ms;
    s_result.done = 1U;
    s_result.active = 0U;
    s_running = 0U;
    s_task = NULL;
    vTaskDelete(NULL);
}

static int Test_Start(uint8_t shape, uint16_t loops, float distance_m,
                      float size_a_m, float size_b_m, uint32_t leg_timeout_ms)
{
    BaseType_t created;

    if ((loops == 0U) || (loops > BOARD_CONTROL_TEST_MAX_LOOPS) ||
        (distance_m <= 0.0f) || (leg_timeout_ms < 2000U) || (leg_timeout_ms > 120000U))
    {
        return -4;
    }
    if ((s_running != 0U) || (Board_Control_IsActive() != 0U))
    {
        return -1;
    }
    if (Board_Localization_IsEnabled() == 0U)
    {
        return -2;
    }

    s_stop_request = 0U;
    s_next_voltage_query = 0U;
    s_loops = loops;
    s_distance_m = distance_m;
    s_leg_timeout_ms = leg_timeout_ms;
    memset(&s_result, 0, sizeof(s_result));
    s_result.shape = shape;
    s_result.loops_total = (uint8_t)loops;
    s_result.legs_total = s_legs_total;
    s_result.distance_m = distance_m;
    s_result.size_a_m = size_a_m;
    s_result.size_b_m = size_b_m;
    s_result.leg_timeout_ms = leg_timeout_ms;
    s_result.speed_mm_s = s_speed_mm_s;
    s_result.active = 1U;
    s_running = 1U;

    created = xTaskCreate(Test_Task, "ctest", TEST_TASK_STACK_WORDS, NULL,
                          TEST_TASK_PRIO, &s_task);
    if (created != pdPASS)
    {
        s_running = 0U;
        s_result.active = 0U;
        s_task = NULL;
        return -3;
    }
    return 0;
}

int Board_ControlTest_Start(uint16_t loops, float distance_m, uint32_t leg_timeout_ms)
{
    s_legs_total = 4U;
    s_speed_mm_s = 0U;
    return Test_Start((uint8_t)BOARD_SHAPE_SQUARE, loops, distance_m,
                      distance_m, 0.0f, leg_timeout_ms);
}

int Board_ControlTest_StartShape(Board_Shape_t shape, float size_a_m, float size_b_m,
                                 uint32_t leg_timeout_ms)
{
    uint8_t points;
    float width_m;
    float height_m;

    if ((s_running != 0U) || (Board_Control_IsActive() != 0U))
    {
        return -1;
    }
    if (Board_Localization_IsEnabled() == 0U)
    {
        return -2;
    }
    if ((leg_timeout_ms < 2000U) || (leg_timeout_ms > 120000U))
    {
        return -4;
    }

    switch (shape)
    {
        case BOARD_SHAPE_RECT:
            width_m = size_a_m;
            height_m = size_b_m;
            if ((width_m < 0.2f) || (width_m > 2.0f) ||
                (height_m < 0.2f) || (height_m > 2.0f))
            {
                return -4;
            }
            break;
        case BOARD_SHAPE_STAR:
        case BOARD_SHAPE_HEART:
            if ((size_a_m < 0.3f) || (size_a_m > 1.6f))
            {
                return -4;
            }
            width_m = size_a_m;
            height_m = 0.0f;
            break;
        default:
            return -4;
    }

    points = Board_Shape_Build(shape, width_m, height_m, s_point_x, s_point_y,
                               (uint8_t)BOARD_SHAPE_MAX_POINTS);
    if ((points < 2U) || (points > (uint8_t)BOARD_SHAPE_MAX_POINTS))
    {
        return -4;
    }
    s_legs_total = (uint8_t)(points - 1U);
    s_speed_mm_s = 0U;
    return Test_Start((uint8_t)shape, 1U, width_m, width_m, height_m, leg_timeout_ms);
}

int Board_ControlTest_StartHeartVelocity(float width_m, float speed_mps)
{
    if ((width_m < 0.3f) || (width_m > 1.6f) ||
        !isfinite(speed_mps) || (speed_mps < 0.05f) ||
        (speed_mps > HEART_VEL_MAX_MPS))
    {
        return -4;
    }
    if ((s_running != 0U) || (Board_Control_IsActive() != 0U))
    {
        return -1;
    }
    if (Board_Localization_IsEnabled() == 0U)
    {
        return -2;
    }
    s_legs_total = 1U;
    s_speed_mm_s = (uint16_t)(speed_mps * 1000.0f + 0.5f);
    return Test_Start((uint8_t)BOARD_SHAPE_HEART_VEL, 1U, width_m,
                      width_m, 0.0f, 120000U);
}

void Board_ControlTest_Stop(void)
{
    s_stop_request = 1U;
    Board_Control_Stop();
}

uint8_t Board_ControlTest_IsActive(void)
{
    return s_running;
}

uint8_t Board_ControlTest_GetResult(Board_ControlTest_Result_t *out)
{
    if (out == NULL)
    {
        return 0U;
    }
    taskENTER_CRITICAL();
    *out = s_result;
    taskEXIT_CRITICAL();
    return 1U;
}
