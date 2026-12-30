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

static Board_ControlTest_Result_t s_result;
static TaskHandle_t s_task;
static volatile uint8_t s_running;
static volatile uint8_t s_stop_request;
static uint16_t s_loops;
static float s_distance_m;
static uint32_t s_leg_timeout_ms;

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
        if (query != 0U)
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

        for (leg = 0U; leg < 4U; leg++)
        {
            float dx = (leg == 0U) ? s_distance_m : ((leg == 2U) ? -s_distance_m : 0.0f);
            float dy = (leg == 1U) ? s_distance_m : ((leg == 3U) ? -s_distance_m : 0.0f);
            Board_Control_Status_t st;
            uint32_t leg_start = HAL_GetTick();
            uint32_t deadline = leg_start + s_leg_timeout_ms + 3000U;
            int rc;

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
    s_result.elapsed_ms = HAL_GetTick() - start_ms;
    s_result.done = 1U;
    s_result.active = 0U;
    s_running = 0U;
    s_task = NULL;
    vTaskDelete(NULL);
}

int Board_ControlTest_Start(uint16_t loops, float distance_m, uint32_t leg_timeout_ms)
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
    s_result.loops_total = (uint8_t)loops;
    s_result.distance_m = distance_m;
    s_result.leg_timeout_ms = leg_timeout_ms;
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
