/**
 * @file mecanum_pos_ekf.c
 * @brief 3-state position EKF: [x, y, yaw], using odometry increments + optical flow.
 */
#include "mecanum_pos_ekf.h"
#include <math.h>

#define MECANUM_POS_PI 3.14159265358979323846f

static float pos_wrap_pi(float angle)
{
    if (!isfinite(angle))
    {
        return 0.0f;
    }
    return atan2f(sinf(angle), cosf(angle));
}

void mecanum_pos_ekf_init(mecanum_pos_ekf_t *ekf)
{
    if (ekf == NULL)
    {
        return;
    }
    /* 方差单位：pos m^2、yaw rad^2；q_* 为“每秒方差”，预测时乘 dt。 */
    ekf->q_pos = 1.0e-3f;
    ekf->q_yaw = 1.0e-4f;
    ekf->r_flow_pos = 1.0e-4f;   /* 光流位置增量观测 std ~1cm（高度 6.164cm 下） */
    ekf->r_gyro_yaw = 4.0e-4f;   /* HWT101 yaw std ~0.02rad */
    mecanum_pos_ekf_reset(ekf, 0.0f);
}

void mecanum_pos_ekf_reset(mecanum_pos_ekf_t *ekf, float yaw0)
{
    uint32_t i;
    uint32_t j;

    if (ekf == NULL)
    {
        return;
    }
    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        ekf->x[i] = 0.0f;
        for (j = 0U; j < MECANUM_POS_EKF_DIM; j++)
        {
            ekf->P[i][j] = 0.0f;
        }
    }
    ekf->x[MECANUM_POS_EKF_YAW] = pos_wrap_pi(yaw0);
    ekf->P[MECANUM_POS_EKF_X][MECANUM_POS_EKF_X] = 0.01f;
    ekf->P[MECANUM_POS_EKF_Y][MECANUM_POS_EKF_Y] = 0.01f;
    ekf->P[MECANUM_POS_EKF_YAW][MECANUM_POS_EKF_YAW] = 0.01f;
}

void mecanum_pos_ekf_predict(mecanum_pos_ekf_t *ekf, float dx_body,
                             float dy_body, float omega, float dt)
{
    float yaw;
    float yaw_mid;
    float c;
    float s;
    float F[MECANUM_POS_EKF_DIM][MECANUM_POS_EKF_DIM];
    float FP[MECANUM_POS_EKF_DIM][MECANUM_POS_EKF_DIM];
    float FPFt[MECANUM_POS_EKF_DIM][MECANUM_POS_EKF_DIM];
    uint32_t i;
    uint32_t j;
    uint32_t k;

    if ((ekf == NULL) || (dt <= 0.0f) || !isfinite(dt) ||
        !isfinite(dx_body) || !isfinite(dy_body) || !isfinite(omega))
    {
        return;
    }

    /* 车身位移用中点 yaw 旋转到世界系；yaw 用陀螺仪积分。
       若本轮没有有效里程计，dx_body=dy_body=0，位置保持不动（不再用旧速度积分）。 */
    yaw = ekf->x[MECANUM_POS_EKF_YAW];
    yaw_mid = pos_wrap_pi(yaw + 0.5f * omega * dt);
    c = cosf(yaw_mid);
    s = sinf(yaw_mid);

    ekf->x[MECANUM_POS_EKF_X] += c * dx_body - s * dy_body;
    ekf->x[MECANUM_POS_EKF_Y] += s * dx_body + c * dy_body;
    ekf->x[MECANUM_POS_EKF_YAW] = pos_wrap_pi(yaw + omega * dt);

    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        for (j = 0U; j < MECANUM_POS_EKF_DIM; j++)
        {
            F[i][j] = (i == j) ? 1.0f : 0.0f;
        }
    }
    F[MECANUM_POS_EKF_X][MECANUM_POS_EKF_YAW] = -s * dx_body - c * dy_body;
    F[MECANUM_POS_EKF_Y][MECANUM_POS_EKF_YAW] = c * dx_body - s * dy_body;

    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        for (j = 0U; j < MECANUM_POS_EKF_DIM; j++)
        {
            float sum = 0.0f;
            for (k = 0U; k < MECANUM_POS_EKF_DIM; k++)
            {
                sum += F[i][k] * ekf->P[k][j];
            }
            FP[i][j] = sum;
        }
    }
    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        for (j = 0U; j < MECANUM_POS_EKF_DIM; j++)
        {
            float sum = 0.0f;
            for (k = 0U; k < MECANUM_POS_EKF_DIM; k++)
            {
                sum += FP[i][k] * F[j][k];
            }
            FPFt[i][j] = sum;
        }
    }
    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        for (j = 0U; j < MECANUM_POS_EKF_DIM; j++)
        {
            ekf->P[i][j] = FPFt[i][j];
        }
    }
    ekf->P[MECANUM_POS_EKF_X][MECANUM_POS_EKF_X] += ekf->q_pos * dt;
    ekf->P[MECANUM_POS_EKF_Y][MECANUM_POS_EKF_Y] += ekf->q_pos * dt;
    ekf->P[MECANUM_POS_EKF_YAW][MECANUM_POS_EKF_YAW] += ekf->q_yaw * dt;
}

/* 标量观测更新：H 是单位阵的第 index 行，即 z 观测 x[index]。 */
static void pos_scalar_update(mecanum_pos_ekf_t *ekf, uint32_t index,
                              float z, float r)
{
    float innovation;
    float s;
    float gain[MECANUM_POS_EKF_DIM];
    float row[MECANUM_POS_EKF_DIM];
    uint32_t i;
    uint32_t j;

    if ((index >= MECANUM_POS_EKF_DIM) || (r <= 0.0f) || !isfinite(z))
    {
        return;
    }
    innovation = z - ekf->x[index];
    if (index == MECANUM_POS_EKF_YAW)
    {
        innovation = pos_wrap_pi(innovation);
    }
    s = ekf->P[index][index] + r;
    if (s <= 1.0e-12f)
    {
        return;
    }
    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        gain[i] = ekf->P[i][index] / s;
        row[i] = ekf->P[index][i];
    }
    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        ekf->x[i] += gain[i] * innovation;
    }
    ekf->x[MECANUM_POS_EKF_YAW] = pos_wrap_pi(ekf->x[MECANUM_POS_EKF_YAW]);

    for (i = 0U; i < MECANUM_POS_EKF_DIM; i++)
    {
        for (j = 0U; j < MECANUM_POS_EKF_DIM; j++)
        {
            ekf->P[i][j] -= gain[i] * row[j];
        }
    }
}

void mecanum_pos_ekf_update_flow(mecanum_pos_ekf_t *ekf, float x_meas,
                                 float y_meas)
{
    if (ekf == NULL)
    {
        return;
    }
    pos_scalar_update(ekf, MECANUM_POS_EKF_X, x_meas, ekf->r_flow_pos);
    pos_scalar_update(ekf, MECANUM_POS_EKF_Y, y_meas, ekf->r_flow_pos);
}

void mecanum_pos_ekf_update_yaw(mecanum_pos_ekf_t *ekf, float yaw_meas)
{
    if (ekf == NULL)
    {
        return;
    }
    pos_scalar_update(ekf, MECANUM_POS_EKF_YAW, yaw_meas, ekf->r_gyro_yaw);
}
