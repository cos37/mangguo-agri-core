/**
 * @file    mecanum_ekf.c
 * @brief   X 型麦轮里程计 + 陀螺仪 6 状态 EKF 实现。
 */
#include "mecanum_ekf.h"
#include <math.h>
#include <string.h>

#define MECANUM_PI 3.14159265358979323846f

static float mecanum_clamp_diag(float value)
{
    return (value > 1e-9f) ? value : 1e-9f;
}

float mecanum_wrap_pi(float angle)
{
    if (!isfinite(angle))
    {
        return 0.0f;
    }
    return atan2f(sinf(angle), cosf(angle));
}

float mecanum_counts_to_m(const mecanum_params_t *p, float motor_counts)
{
    float denom;

    if (p == NULL)
    {
        return 0.0f;
    }
    denom = p->counts_per_motor_rev * p->gear_ratio;
    if (denom <= 0.0f)
    {
        return 0.0f;
    }
    return (motor_counts / denom) * (2.0f * MECANUM_PI * p->wheel_radius_m);
}

float mecanum_motor_rpm_to_wheel_mps(const mecanum_params_t *p, float motor_rpm)
{
    if ((p == NULL) || (p->gear_ratio <= 0.0f))
    {
        return 0.0f;
    }
    return ((motor_rpm / p->gear_ratio) * (2.0f * MECANUM_PI * p->wheel_radius_m)) /
           60.0f;
}

float mecanum_wheel_mps_to_motor_rpm(const mecanum_params_t *p, float wheel_mps)
{
    float circumference;

    if (p == NULL)
    {
        return 0.0f;
    }
    circumference = 2.0f * MECANUM_PI * p->wheel_radius_m;
    if (circumference <= 0.0f)
    {
        return 0.0f;
    }
    return (wheel_mps / circumference) * 60.0f * p->gear_ratio;
}

void mecanum_forward(const mecanum_params_t *p,
                     const float wheel[4], float *vx, float *vy, float *omega)
{
    float k;

    if ((p == NULL) || (wheel == NULL))
    {
        return;
    }
    k = 0.5f * (p->track_m + p->wheelbase_m);
    if (vx != NULL)
    {
        *vx = 0.25f * (wheel[MECANUM_WHEEL_FL] + wheel[MECANUM_WHEEL_FR] +
                       wheel[MECANUM_WHEEL_RL] + wheel[MECANUM_WHEEL_RR]);
    }
    if (vy != NULL)
    {
        *vy = 0.25f * (-wheel[MECANUM_WHEEL_FL] + wheel[MECANUM_WHEEL_FR] +
                       wheel[MECANUM_WHEEL_RL] - wheel[MECANUM_WHEEL_RR]);
    }
    if (omega != NULL)
    {
        *omega = (-wheel[MECANUM_WHEEL_FL] + wheel[MECANUM_WHEEL_FR] -
                  wheel[MECANUM_WHEEL_RL] + wheel[MECANUM_WHEEL_RR]) /
                 (4.0f * k);
    }
}

void mecanum_inverse(const mecanum_params_t *p, float vx, float vy, float omega,
                     float wheel[4])
{
    float k;

    if ((p == NULL) || (wheel == NULL))
    {
        return;
    }
    k = 0.5f * (p->track_m + p->wheelbase_m);
    wheel[MECANUM_WHEEL_FL] = vx - vy - k * omega;
    wheel[MECANUM_WHEEL_FR] = vx + vy + k * omega;
    wheel[MECANUM_WHEEL_RL] = vx + vy - k * omega;
    wheel[MECANUM_WHEEL_RR] = vx - vy + k * omega;
}

void mecanum_delta_to_body(const mecanum_params_t *p,
                           const float wheel_delta_m[4],
                           float *dx_body, float *dy_body, float *dyaw)
{
    float k;

    if ((p == NULL) || (wheel_delta_m == NULL))
    {
        return;
    }
    k = 0.5f * (p->track_m + p->wheelbase_m);
    if (dx_body != NULL)
    {
        *dx_body = 0.25f * (wheel_delta_m[MECANUM_WHEEL_FL] +
                            wheel_delta_m[MECANUM_WHEEL_FR] +
                            wheel_delta_m[MECANUM_WHEEL_RL] +
                            wheel_delta_m[MECANUM_WHEEL_RR]);
    }
    if (dy_body != NULL)
    {
        *dy_body = 0.25f * (-wheel_delta_m[MECANUM_WHEEL_FL] +
                            wheel_delta_m[MECANUM_WHEEL_FR] +
                            wheel_delta_m[MECANUM_WHEEL_RL] -
                            wheel_delta_m[MECANUM_WHEEL_RR]);
    }
    if (dyaw != NULL)
    {
        *dyaw = (-wheel_delta_m[MECANUM_WHEEL_FL] +
                 wheel_delta_m[MECANUM_WHEEL_FR] -
                 wheel_delta_m[MECANUM_WHEEL_RL] +
                 wheel_delta_m[MECANUM_WHEEL_RR]) / (4.0f * k);
    }
}

void mecanum_odom_step(const mecanum_params_t *p, mecanum_pose_t *pose,
                       const float wheel_delta_m[4])
{
    float dx_body;
    float dy_body;
    float dyaw;
    float yaw_mid;
    float c;
    float s;

    if ((p == NULL) || (pose == NULL) || (wheel_delta_m == NULL))
    {
        return;
    }
    mecanum_delta_to_body(p, wheel_delta_m, &dx_body, &dy_body, &dyaw);
    yaw_mid = pose->yaw + 0.5f * dyaw;
    c = cosf(yaw_mid);
    s = sinf(yaw_mid);
    pose->x += dx_body * c - dy_body * s;
    pose->y += dx_body * s + dy_body * c;
    pose->yaw = mecanum_wrap_pi(pose->yaw + dyaw);
}

void mecanum_ekf_init(mecanum_ekf_t *ekf)
{
    if (ekf == NULL)
    {
        return;
    }
    memset(ekf, 0, sizeof(*ekf));
    ekf->q_pos = 1.0e-4f;
    ekf->q_yaw = 1.0e-4f;
    ekf->q_v = 0.5f;
    ekf->q_omega = 0.2f;
    ekf->r_wheel_v = 0.05f * 0.05f;
    ekf->r_wheel_omega = 0.10f * 0.10f;
    ekf->r_flow_v = 0.10f * 0.10f;
    ekf->r_gyro_omega = 0.02f * 0.02f;
    ekf->r_gyro_yaw = 0.02f * 0.02f;
    ekf->flow_gate = 3.0f;
    ekf->flow_rejects = 0U;
    mecanum_ekf_reset(ekf, 0.0f);
}

void mecanum_ekf_reset(mecanum_ekf_t *ekf, float yaw0)
{
    uint32_t i;
    uint32_t j;

    if (ekf == NULL)
    {
        return;
    }
    memset(ekf->x, 0, sizeof(ekf->x));
    memset(ekf->P, 0, sizeof(ekf->P));
    ekf->x[MECANUM_EKF_YAW] = mecanum_wrap_pi(yaw0);
    ekf->P[0][0] = 0.05f * 0.05f;
    ekf->P[1][1] = 0.05f * 0.05f;
    ekf->P[2][2] = 0.02f * 0.02f;
    ekf->P[3][3] = 0.30f * 0.30f;
    ekf->P[4][4] = 0.30f * 0.30f;
    ekf->P[5][5] = 0.20f * 0.20f;
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        for (j = 0U; j < MECANUM_EKF_STATE_DIM; j++)
        {
            if (i != j)
            {
                ekf->P[i][j] = 0.0f;
            }
        }
    }
}

void mecanum_ekf_predict(mecanum_ekf_t *ekf, float dt)
{
    float F[MECANUM_EKF_STATE_DIM][MECANUM_EKF_STATE_DIM];
    float FP[MECANUM_EKF_STATE_DIM][MECANUM_EKF_STATE_DIM];
    float FPFt[MECANUM_EKF_STATE_DIM][MECANUM_EKF_STATE_DIM];
    float x_new[MECANUM_EKF_STATE_DIM];
    float yaw;
    float vx;
    float vy;
    float c;
    float s;
    uint32_t i;
    uint32_t j;
    uint32_t k;

    if ((ekf == NULL) || (dt <= 0.0f) || !isfinite(dt))
    {
        return;
    }
    yaw = ekf->x[MECANUM_EKF_YAW];
    vx = ekf->x[MECANUM_EKF_VX];
    vy = ekf->x[MECANUM_EKF_VY];
    c = cosf(yaw);
    s = sinf(yaw);

    x_new[MECANUM_EKF_X] = ekf->x[MECANUM_EKF_X] + (vx * c - vy * s) * dt;
    x_new[MECANUM_EKF_Y] = ekf->x[MECANUM_EKF_Y] + (vx * s + vy * c) * dt;
    x_new[MECANUM_EKF_YAW] = mecanum_wrap_pi(yaw + ekf->x[MECANUM_EKF_OMEGA] * dt);
    x_new[MECANUM_EKF_VX] = vx;
    x_new[MECANUM_EKF_VY] = vy;
    x_new[MECANUM_EKF_OMEGA] = ekf->x[MECANUM_EKF_OMEGA];

    memset(F, 0, sizeof(F));
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        F[i][i] = 1.0f;
    }
    F[MECANUM_EKF_X][MECANUM_EKF_YAW] = (-vx * s - vy * c) * dt;
    F[MECANUM_EKF_Y][MECANUM_EKF_YAW] = (vx * c - vy * s) * dt;
    F[MECANUM_EKF_X][MECANUM_EKF_VX] = c * dt;
    F[MECANUM_EKF_X][MECANUM_EKF_VY] = -s * dt;
    F[MECANUM_EKF_Y][MECANUM_EKF_VX] = s * dt;
    F[MECANUM_EKF_Y][MECANUM_EKF_VY] = c * dt;
    F[MECANUM_EKF_YAW][MECANUM_EKF_OMEGA] = dt;

    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        for (j = 0U; j < MECANUM_EKF_STATE_DIM; j++)
        {
            float sum = 0.0f;
            for (k = 0U; k < MECANUM_EKF_STATE_DIM; k++)
            {
                sum += F[i][k] * ekf->P[k][j];
            }
            FP[i][j] = sum;
        }
    }
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        for (j = 0U; j < MECANUM_EKF_STATE_DIM; j++)
        {
            float sum = 0.0f;
            for (k = 0U; k < MECANUM_EKF_STATE_DIM; k++)
            {
                sum += FP[i][k] * F[j][k];
            }
            FPFt[i][j] = sum;
        }
    }
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        for (j = 0U; j < MECANUM_EKF_STATE_DIM; j++)
        {
            ekf->P[i][j] = FPFt[i][j];
        }
    }
    ekf->P[MECANUM_EKF_X][MECANUM_EKF_X] += ekf->q_pos * dt;
    ekf->P[MECANUM_EKF_Y][MECANUM_EKF_Y] += ekf->q_pos * dt;
    ekf->P[MECANUM_EKF_YAW][MECANUM_EKF_YAW] += ekf->q_yaw * dt;
    ekf->P[MECANUM_EKF_VX][MECANUM_EKF_VX] += ekf->q_v * dt;
    ekf->P[MECANUM_EKF_VY][MECANUM_EKF_VY] += ekf->q_v * dt;
    ekf->P[MECANUM_EKF_OMEGA][MECANUM_EKF_OMEGA] += ekf->q_omega * dt;
    memcpy(ekf->x, x_new, sizeof(x_new));
}

static void mecanum_ekf_scalar_update(mecanum_ekf_t *ekf, uint32_t index,
                                      float measurement, float variance,
                                      uint8_t wrap)
{
    float innovation;
    float s;
    float row[MECANUM_EKF_STATE_DIM];
    float col[MECANUM_EKF_STATE_DIM];
    float gain[MECANUM_EKF_STATE_DIM];
    uint32_t i;
    uint32_t j;

    if ((index >= MECANUM_EKF_STATE_DIM) || (variance <= 0.0f))
    {
        return;
    }
    innovation = measurement - ekf->x[index];
    if (wrap)
    {
        innovation = mecanum_wrap_pi(innovation);
    }
    s = ekf->P[index][index] + variance;
    if (s <= 1e-12f)
    {
        return;
    }
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        row[i] = ekf->P[index][i];
        col[i] = ekf->P[i][index];
        gain[i] = col[i] / s;
    }
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        ekf->x[i] += gain[i] * innovation;
    }
    if (wrap)
    {
        ekf->x[MECANUM_EKF_YAW] = mecanum_wrap_pi(ekf->x[MECANUM_EKF_YAW]);
    }
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        for (j = 0U; j < MECANUM_EKF_STATE_DIM; j++)
        {
            ekf->P[i][j] -= gain[i] * row[j];
        }
    }
    for (i = 0U; i < MECANUM_EKF_STATE_DIM; i++)
    {
        ekf->P[i][i] = mecanum_clamp_diag(ekf->P[i][i]);
        for (j = i + 1U; j < MECANUM_EKF_STATE_DIM; j++)
        {
            float sym = 0.5f * (ekf->P[i][j] + ekf->P[j][i]);
            ekf->P[i][j] = sym;
            ekf->P[j][i] = sym;
        }
    }
}

void mecanum_ekf_update_wheel(mecanum_ekf_t *ekf, float vx, float vy,
                              float omega)
{
    if (ekf == NULL)
    {
        return;
    }
    mecanum_ekf_scalar_update(ekf, MECANUM_EKF_VX, vx, ekf->r_wheel_v, 0U);
    mecanum_ekf_scalar_update(ekf, MECANUM_EKF_VY, vy, ekf->r_wheel_v, 0U);
    mecanum_ekf_scalar_update(ekf, MECANUM_EKF_OMEGA, omega,
                              ekf->r_wheel_omega, 0U);
}

static uint8_t mecanum_flow_accept(const mecanum_ekf_t *ekf, uint32_t index,
                                   float meas, float variance)
{
    float innov = meas - ekf->x[index];
    float s = ekf->P[index][index] + variance;

    if (s <= 0.0f)
    {
        return 1U;
    }
    return ((innov * innov) <= (ekf->flow_gate * ekf->flow_gate) * s) ? 1U : 0U;
}

void mecanum_ekf_update_flow(mecanum_ekf_t *ekf, float vx, float vy)
{
    if (mecanum_flow_accept(ekf, MECANUM_EKF_VX, vx, ekf->r_flow_v) != 0U)
    {
        mecanum_ekf_scalar_update(ekf, MECANUM_EKF_VX, vx, ekf->r_flow_v, 0U);
    }
    else
    {
        ekf->flow_rejects++;
    }

    if (mecanum_flow_accept(ekf, MECANUM_EKF_VY, vy, ekf->r_flow_v) != 0U)
    {
        mecanum_ekf_scalar_update(ekf, MECANUM_EKF_VY, vy, ekf->r_flow_v, 0U);
    }
    else
    {
        ekf->flow_rejects++;
    }
}

void mecanum_ekf_update_gyro_omega(mecanum_ekf_t *ekf, float omega)
{
    if (ekf == NULL)
    {
        return;
    }
    mecanum_ekf_scalar_update(ekf, MECANUM_EKF_OMEGA, omega,
                              ekf->r_gyro_omega, 0U);
}

void mecanum_ekf_update_gyro_yaw(mecanum_ekf_t *ekf, float yaw)
{
    if (ekf == NULL)
    {
        return;
    }
    mecanum_ekf_scalar_update(ekf, MECANUM_EKF_YAW, yaw,
                              ekf->r_gyro_yaw, 1U);
}

void mecanum_ekf_update_gyro(mecanum_ekf_t *ekf, float omega, float yaw)
{
    mecanum_ekf_update_gyro_omega(ekf, omega);
    mecanum_ekf_update_gyro_yaw(ekf, yaw);
}
