/**
 * @file    mecanum_lqr.c
 * @brief   X 型麦克纳姆轮 LQR 速度/位置控制器实现（内环 LQR + 外环位置 P）。
 *
 * 默认增益由 Q = diag(25, 25, 200, 10)、R = diag(1, 1, 1)、
 * dt = 0.01 s、tau_v = tau_w = 0.10 s 的 ZOH 离散模型求解离散 DARE 得到；
 * mecanum_lqr_compute_gain() 可用当前字段复现同一组 K。
 *
 * 本文件只依赖 C99 标准库与 mecanum_ekf.h 中的 mecanum_pose_t，不依赖 HAL/RTOS。
 */
#include "mecanum_lqr.h"
#include <math.h>
#include <string.h>

#define MECANUM_LQR_DARE_MAX_ITER 20000U
#define MECANUM_LQR_DARE_TOL 1.0e-11

/* Q = diag(25,25,200,10)、R = diag(1,1,1) 的离线 DARE 解（float 舍入）。 */
static const float s_default_k[3][4] =
{
    {3.1648428f, 0.0f, 0.0f, 0.0f},
    {0.0f, 3.1648428f, 0.0f, 0.0f},
    {0.0f, 0.0f, 12.353309f, 2.3140104f}
};

static int lqr_is_finite(float value)
{
    return isfinite(value) != 0;
}

static float lqr_clamp(float value, float limit)
{
    if (value > limit)
    {
        return limit;
    }
    if (value < -limit)
    {
        return -limit;
    }
    return value;
}

/* 与 EKF 一致的 ±π 包裹；对任意有限角度都稳定。 */
static float lqr_wrap_pi(float angle)
{
    if (!lqr_is_finite(angle))
    {
        return 0.0f;
    }
    return atan2f(sinf(angle), cosf(angle));
}

/*
 * 3x3 矩阵求逆（闭式；S = R + B^T P B 对称正定）。
 * 返回 0 成功，-1 奇异或非有限。
 */
static int lqr_invert3(double m[3][3], double inv[3][3])
{
    double a = m[0][0];
    double b = m[0][1];
    double c = m[0][2];
    double d = m[1][0];
    double e = m[1][1];
    double f = m[1][2];
    double g = m[2][0];
    double h = m[2][1];
    double i = m[2][2];
    double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);

    if (!isfinite(det) || (fabs(det) < 1.0e-15))
    {
        return -1;
    }

    inv[0][0] = (e * i - f * h) / det;
    inv[0][1] = (c * h - b * i) / det;
    inv[0][2] = (b * f - c * e) / det;
    inv[1][0] = (f * g - d * i) / det;
    inv[1][1] = (a * i - c * g) / det;
    inv[1][2] = (c * d - a * f) / det;
    inv[2][0] = (d * h - e * g) / det;
    inv[2][1] = (b * g - a * h) / det;
    inv[2][2] = (a * e - b * d) / det;

    return 0;
}

/*
 * 由当前 P 计算 K = (R + B^T P B)^-1 B^T P A，并输出 B^T P A（供 DARE 更新 P）。
 * 返回 0 成功，-1 数值失败。
 */
static int lqr_gain_from_p(double A[4][4], double B[4][3],
                           double R[3][3], double P[4][4],
                           double K[3][4], double BtPA_out[3][4])
{
    double BtP[3][4];
    double S[3][3];
    double Sinv[3][3];
    double BtPA[3][4];
    uint32_t i;
    uint32_t j;
    uint32_t k;

    memset(BtP, 0, sizeof(BtP));
    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 4U; j++)
        {
            double sum = 0.0;
            for (k = 0U; k < 4U; k++)
            {
                sum += B[k][i] * P[k][j];
            }
            BtP[i][j] = sum;
        }
    }

    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 3U; j++)
        {
            double sum = R[i][j];
            for (k = 0U; k < 4U; k++)
            {
                sum += BtP[i][k] * B[k][j];
            }
            S[i][j] = sum;
        }
    }
    if (lqr_invert3(S, Sinv) != 0)
    {
        return -1;
    }

    memset(BtPA, 0, sizeof(BtPA));
    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 4U; j++)
        {
            double sum = 0.0;
            for (k = 0U; k < 4U; k++)
            {
                sum += BtP[i][k] * A[k][j];
            }
            BtPA[i][j] = sum;
        }
    }

    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 4U; j++)
        {
            double sum = 0.0;
            for (k = 0U; k < 3U; k++)
            {
                sum += Sinv[i][k] * BtPA[k][j];
            }
            K[i][j] = sum;
            if (!isfinite(K[i][j]))
            {
                return -1;
            }
        }
    }

    if (BtPA_out != NULL)
    {
        memcpy(BtPA_out, BtPA, sizeof(BtPA));
    }
    return 0;
}

/*
 * 求解离散代数 Riccati 方程：
 *   P = A^T P A - A^T P B (R + B^T P B)^-1 B^T P A + Q
 * 使用定点迭代；返回 0 成功并给出 K，-1 未收敛/数值失败。
 */
static int lqr_solve_dare(double A[4][4], double B[4][3],
                          double Q[4][4], double R[3][3],
                          double K[3][4])
{
    double P[4][4];
    double Pn[4][4];
    double BtPA[3][4];
    double Kiter[3][4];
    double PA[4][4];
    double AtPA[4][4];
    uint32_t iter;
    uint32_t i;
    uint32_t j;
    uint32_t k;
    int converged = 0;

    memset(P, 0, sizeof(P));
    for (i = 0U; i < 4U; i++)
    {
        for (j = 0U; j < 4U; j++)
        {
            P[i][j] = Q[i][j];
        }
    }

    for (iter = 0U; iter < MECANUM_LQR_DARE_MAX_ITER; iter++)
    {
        double diff = 0.0;

        if (lqr_gain_from_p(A, B, R, P, Kiter, BtPA) != 0)
        {
            return -1;
        }

        /* PA = P * A */
        for (i = 0U; i < 4U; i++)
        {
            for (j = 0U; j < 4U; j++)
            {
                double sum = 0.0;
                for (k = 0U; k < 4U; k++)
                {
                    sum += P[i][k] * A[k][j];
                }
                PA[i][j] = sum;
            }
        }
        /* AtPA = A^T * PA = A^T * P * A */
        for (i = 0U; i < 4U; i++)
        {
            for (j = 0U; j < 4U; j++)
            {
                double sum = 0.0;
                for (k = 0U; k < 4U; k++)
                {
                    sum += A[k][i] * PA[k][j];
                }
                AtPA[i][j] = sum;
            }
        }
        /* Pn = A^T P A - (B^T P A)^T K + Q = A^T P A - A^T P B K + Q */
        for (i = 0U; i < 4U; i++)
        {
            for (j = 0U; j < 4U; j++)
            {
                double sum = AtPA[i][j] + Q[i][j];
                for (k = 0U; k < 3U; k++)
                {
                    sum -= BtPA[k][i] * Kiter[k][j];
                }
                Pn[i][j] = sum;
                if (!isfinite(Pn[i][j]))
                {
                    return -1;
                }
            }
        }

        /* 数值对称化，抑制迭代漂移。 */
        for (i = 0U; i < 4U; i++)
        {
            for (j = i + 1U; j < 4U; j++)
            {
                double avg = 0.5 * (Pn[i][j] + Pn[j][i]);
                Pn[i][j] = avg;
                Pn[j][i] = avg;
            }
        }

        for (i = 0U; i < 4U; i++)
        {
            for (j = 0U; j < 4U; j++)
            {
                double d = fabs(Pn[i][j] - P[i][j]);
                if (d > diff)
                {
                    diff = d;
                }
            }
        }
        memcpy(P, Pn, sizeof(P));

        if (diff < MECANUM_LQR_DARE_TOL)
        {
            converged = 1;
            break;
        }
    }

    if (!converged)
    {
        return -1;
    }

    /* 用最终 P 再算一次 K，避免使用更新前的 P。 */
    if (lqr_gain_from_p(A, B, R, P, K, NULL) != 0)
    {
        return -1;
    }
    return 0;
}

static int lqr_ctrl_valid(const mecanum_lqr_t *ctrl)
{
    uint32_t i;
    uint32_t j;

    if (ctrl == NULL)
    {
        return 0;
    }
    if (!lqr_is_finite(ctrl->dt) || (ctrl->dt <= 0.0f))
    {
        return 0;
    }
    if (!lqr_is_finite(ctrl->tau_v) || (ctrl->tau_v <= 0.0f) ||
        !lqr_is_finite(ctrl->tau_w) || (ctrl->tau_w <= 0.0f))
    {
        return 0;
    }
    if (!lqr_is_finite(ctrl->kp_x) || (ctrl->kp_x < 0.0f) ||
        !lqr_is_finite(ctrl->kp_y) || (ctrl->kp_y < 0.0f))
    {
        return 0;
    }
    if (!lqr_is_finite(ctrl->max_vx) || (ctrl->max_vx <= 0.0f) ||
        !lqr_is_finite(ctrl->max_vy) || (ctrl->max_vy <= 0.0f) ||
        !lqr_is_finite(ctrl->max_omega) || (ctrl->max_omega <= 0.0f))
    {
        return 0;
    }
    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 4U; j++)
        {
            if (!lqr_is_finite(ctrl->k[i][j]))
            {
                return 0;
            }
        }
    }
    return 1;
}

static int lqr_fail(mecanum_lqr_t *ctrl, float *vx_cmd, float *vy_cmd,
                    float *omega_cmd)
{
    if (ctrl != NULL)
    {
        ctrl->last_raw[0] = 0.0f;
        ctrl->last_raw[1] = 0.0f;
        ctrl->last_raw[2] = 0.0f;
        ctrl->last_sat_mask = 0U;
    }
    if (vx_cmd != NULL)
    {
        *vx_cmd = 0.0f;
    }
    if (vy_cmd != NULL)
    {
        *vy_cmd = 0.0f;
    }
    if (omega_cmd != NULL)
    {
        *omega_cmd = 0.0f;
    }
    return -1;
}

void mecanum_lqr_init(mecanum_lqr_t *ctrl)
{
    if (ctrl == NULL)
    {
        return;
    }

    memset(ctrl, 0, sizeof(*ctrl));

    ctrl->dt = 0.01f;
    ctrl->tau_v = 0.10f;
    ctrl->tau_w = 0.10f;
    ctrl->kp_x = 2.5f;
    ctrl->kp_y = 2.5f;
    ctrl->max_vx = 0.4f;
    ctrl->max_vy = 0.4f;
    ctrl->max_omega = 1.5f;

    ctrl->q_vx = 25.0f;
    ctrl->q_vy = 25.0f;
    ctrl->q_yaw = 200.0f;
    ctrl->q_omega = 10.0f;
    ctrl->r_vx = 1.0f;
    ctrl->r_vy = 1.0f;
    ctrl->r_omega = 1.0f;

    memcpy(ctrl->k, s_default_k, sizeof(ctrl->k));
    ctrl->last_sat_mask = 0U;
}

int mecanum_lqr_compute_gain(mecanum_lqr_t *ctrl)
{
    double A[4][4];
    double B[4][3];
    double Q[4][4];
    double R[3][3];
    double Kd[3][4];
    double dt;
    double tw;
    double av;
    double aw;
    double yaw_c;
    uint32_t i;
    uint32_t j;

    if (ctrl == NULL)
    {
        return -1;
    }
    if (!lqr_is_finite(ctrl->dt) || (ctrl->dt <= 0.0f) ||
        !lqr_is_finite(ctrl->tau_v) || (ctrl->tau_v <= 0.0f) ||
        !lqr_is_finite(ctrl->tau_w) || (ctrl->tau_w <= 0.0f))
    {
        return -1;
    }
    if (!lqr_is_finite(ctrl->q_vx) || (ctrl->q_vx <= 0.0f) ||
        !lqr_is_finite(ctrl->q_vy) || (ctrl->q_vy <= 0.0f) ||
        !lqr_is_finite(ctrl->q_yaw) || (ctrl->q_yaw <= 0.0f) ||
        !lqr_is_finite(ctrl->q_omega) || (ctrl->q_omega <= 0.0f) ||
        !lqr_is_finite(ctrl->r_vx) || (ctrl->r_vx <= 0.0f) ||
        !lqr_is_finite(ctrl->r_vy) || (ctrl->r_vy <= 0.0f) ||
        !lqr_is_finite(ctrl->r_omega) || (ctrl->r_omega <= 0.0f))
    {
        return -1;
    }

    /*
     * ZOH 离散化（执行器一阶保持）：
     *   av = exp(-dt/tau_v), bv = 1-av
     *   aw = exp(-dt/tau_w), bw = 1-aw
     *   yaw[k+1] = yaw[k] + tau_w*(1-aw)*omega[k] + (dt - tau_w*(1-aw))*omega_cmd[k]
     * 使用 expf 与固件单精度环境一致；DARE 迭代本身用 double 提高收敛可靠性。
     */
    dt = (double)ctrl->dt;
    tw = (double)ctrl->tau_w;
    av = (double)expf(-ctrl->dt / ctrl->tau_v);
    aw = (double)expf(-ctrl->dt / ctrl->tau_w);
    yaw_c = tw * (1.0 - aw);

    memset(A, 0, sizeof(A));
    memset(B, 0, sizeof(B));
    memset(Q, 0, sizeof(Q));
    memset(R, 0, sizeof(R));

    A[0][0] = av;
    A[1][1] = av;
    A[2][2] = 1.0;
    A[2][3] = yaw_c;
    A[3][3] = aw;

    B[0][0] = 1.0 - av;
    B[1][1] = 1.0 - av;
    B[2][2] = dt - yaw_c;
    B[3][2] = 1.0 - aw;

    Q[0][0] = (double)ctrl->q_vx;
    Q[1][1] = (double)ctrl->q_vy;
    Q[2][2] = (double)ctrl->q_yaw;
    Q[3][3] = (double)ctrl->q_omega;
    R[0][0] = (double)ctrl->r_vx;
    R[1][1] = (double)ctrl->r_vy;
    R[2][2] = (double)ctrl->r_omega;

    if (lqr_solve_dare(A, B, Q, R, Kd) != 0)
    {
        return -1;
    }

    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 4U; j++)
        {
            float value = (float)Kd[i][j];
            if (!lqr_is_finite(value))
            {
                return -1;
            }
            ctrl->k[i][j] = value;
        }
    }
    return 0;
}

int mecanum_lqr_set_weights(mecanum_lqr_t *ctrl,
                            float q_vx, float q_vy, float q_yaw, float q_omega,
                            float r_vx, float r_vy, float r_omega)
{
    float old_q[4];
    float old_r[3];

    if (ctrl == NULL)
    {
        return -1;
    }
    if (!lqr_is_finite(q_vx) || (q_vx <= 0.0f) ||
        !lqr_is_finite(q_vy) || (q_vy <= 0.0f) ||
        !lqr_is_finite(q_yaw) || (q_yaw <= 0.0f) ||
        !lqr_is_finite(q_omega) || (q_omega <= 0.0f) ||
        !lqr_is_finite(r_vx) || (r_vx <= 0.0f) ||
        !lqr_is_finite(r_vy) || (r_vy <= 0.0f) ||
        !lqr_is_finite(r_omega) || (r_omega <= 0.0f))
    {
        return -1;
    }

    old_q[0] = ctrl->q_vx;
    old_q[1] = ctrl->q_vy;
    old_q[2] = ctrl->q_yaw;
    old_q[3] = ctrl->q_omega;
    old_r[0] = ctrl->r_vx;
    old_r[1] = ctrl->r_vy;
    old_r[2] = ctrl->r_omega;

    ctrl->q_vx = q_vx;
    ctrl->q_vy = q_vy;
    ctrl->q_yaw = q_yaw;
    ctrl->q_omega = q_omega;
    ctrl->r_vx = r_vx;
    ctrl->r_vy = r_vy;
    ctrl->r_omega = r_omega;

    if (mecanum_lqr_compute_gain(ctrl) != 0)
    {
        ctrl->q_vx = old_q[0];
        ctrl->q_vy = old_q[1];
        ctrl->q_yaw = old_q[2];
        ctrl->q_omega = old_q[3];
        ctrl->r_vx = old_r[0];
        ctrl->r_vy = old_r[1];
        ctrl->r_omega = old_r[2];
        return -1;
    }
    return 0;
}

int mecanum_lqr_set_plant(mecanum_lqr_t *ctrl, float dt, float tau_v, float tau_w)
{
    float old_dt;
    float old_tau_v;
    float old_tau_w;

    if (ctrl == NULL)
    {
        return -1;
    }
    if (!lqr_is_finite(dt) || (dt <= 0.0f) ||
        !lqr_is_finite(tau_v) || (tau_v <= 0.0f) ||
        !lqr_is_finite(tau_w) || (tau_w <= 0.0f))
    {
        return -1;
    }

    old_dt = ctrl->dt;
    old_tau_v = ctrl->tau_v;
    old_tau_w = ctrl->tau_w;

    ctrl->dt = dt;
    ctrl->tau_v = tau_v;
    ctrl->tau_w = tau_w;

    if (mecanum_lqr_compute_gain(ctrl) != 0)
    {
        ctrl->dt = old_dt;
        ctrl->tau_v = old_tau_v;
        ctrl->tau_w = old_tau_w;
        return -1;
    }
    return 0;
}

int mecanum_lqr_set_outer_gains(mecanum_lqr_t *ctrl, float kp_x, float kp_y)
{
    if (ctrl == NULL)
    {
        return -1;
    }
    if (!lqr_is_finite(kp_x) || (kp_x < 0.0f) ||
        !lqr_is_finite(kp_y) || (kp_y < 0.0f))
    {
        return -1;
    }
    ctrl->kp_x = kp_x;
    ctrl->kp_y = kp_y;
    return 0;
}

int mecanum_lqr_set_limits(mecanum_lqr_t *ctrl,
                           float max_vx, float max_vy, float max_omega)
{
    if (ctrl == NULL)
    {
        return -1;
    }
    if (!lqr_is_finite(max_vx) || (max_vx <= 0.0f) ||
        !lqr_is_finite(max_vy) || (max_vy <= 0.0f) ||
        !lqr_is_finite(max_omega) || (max_omega <= 0.0f))
    {
        return -1;
    }
    ctrl->max_vx = max_vx;
    ctrl->max_vy = max_vy;
    ctrl->max_omega = max_omega;
    return 0;
}

int mecanum_lqr_step(mecanum_lqr_t *ctrl, mecanum_lqr_mode_t mode,
                     float x_ref, float y_ref, float yaw_ref,
                     float vx_ff, float vy_ff,
                     const mecanum_pose_t *pose,
                     float vx, float vy, float omega,
                     float *vx_cmd, float *vy_cmd, float *omega_cmd)
{
    float vx_ref;
    float vy_ref;
    float yaw_err;
    float e0;
    float e1;
    float e2;
    float e3;
    float raw_vx;
    float raw_vy;
    float raw_omega;
    uint8_t sat_mask = 0U;

    if ((ctrl == NULL) || (pose == NULL) || (vx_cmd == NULL) ||
        (vy_cmd == NULL) || (omega_cmd == NULL))
    {
        return lqr_fail(ctrl, vx_cmd, vy_cmd, omega_cmd);
    }
    if ((mode != MECANUM_LQR_MODE_VELOCITY) &&
        (mode != MECANUM_LQR_MODE_POSITION))
    {
        return lqr_fail(ctrl, vx_cmd, vy_cmd, omega_cmd);
    }
    if (!lqr_ctrl_valid(ctrl))
    {
        return lqr_fail(ctrl, vx_cmd, vy_cmd, omega_cmd);
    }

    /* 两种模式都要用到的输入。 */
    if (!lqr_is_finite(yaw_ref) || !lqr_is_finite(vx_ff) ||
        !lqr_is_finite(vy_ff) || !lqr_is_finite(pose->yaw) ||
        !lqr_is_finite(vx) || !lqr_is_finite(vy) ||
        !lqr_is_finite(omega))
    {
        return lqr_fail(ctrl, vx_cmd, vy_cmd, omega_cmd);
    }

    if (mode == MECANUM_LQR_MODE_POSITION)
    {
        float dx;
        float dy;
        float c;
        float s;
        float ebx;
        float eby;

        if (!lqr_is_finite(x_ref) || !lqr_is_finite(y_ref) ||
            !lqr_is_finite(pose->x) || !lqr_is_finite(pose->y))
        {
            return lqr_fail(ctrl, vx_cmd, vy_cmd, omega_cmd);
        }

        /* 世界系位置误差旋到车体系：e_b = R(-yaw) * (p_ref - p)。 */
        dx = x_ref - pose->x;
        dy = y_ref - pose->y;
        c = cosf(pose->yaw);
        s = sinf(pose->yaw);
        ebx = c * dx + s * dy;
        eby = -s * dx + c * dy;

        vx_ref = lqr_clamp(vx_ff + ctrl->kp_x * ebx, ctrl->max_vx);
        vy_ref = lqr_clamp(vy_ff + ctrl->kp_y * eby, ctrl->max_vy);
    }
    else
    {
        /* 速度模式：忽略 x_ref/y_ref（含任意值/NaN），位置不参与。 */
        vx_ref = lqr_clamp(vx_ff, ctrl->max_vx);
        vy_ref = lqr_clamp(vy_ff, ctrl->max_vy);
    }

    yaw_err = lqr_wrap_pi(pose->yaw - yaw_ref);

    e0 = vx - vx_ref;
    e1 = vy - vy_ref;
    e2 = yaw_err;
    e3 = omega;

    /* u = u_ref - K * (x - x_ref)，u_ref = [vx_ref, vy_ref, 0]^T。 */
    raw_vx = vx_ref - (ctrl->k[0][0] * e0 + ctrl->k[0][1] * e1 +
                       ctrl->k[0][2] * e2 + ctrl->k[0][3] * e3);
    raw_vy = vy_ref - (ctrl->k[1][0] * e0 + ctrl->k[1][1] * e1 +
                       ctrl->k[1][2] * e2 + ctrl->k[1][3] * e3);
    raw_omega = 0.0f - (ctrl->k[2][0] * e0 + ctrl->k[2][1] * e1 +
                        ctrl->k[2][2] * e2 + ctrl->k[2][3] * e3);

    if (!lqr_is_finite(raw_vx) || !lqr_is_finite(raw_vy) ||
        !lqr_is_finite(raw_omega))
    {
        return lqr_fail(ctrl, vx_cmd, vy_cmd, omega_cmd);
    }

    if ((raw_vx > ctrl->max_vx) || (raw_vx < -ctrl->max_vx))
    {
        sat_mask |= 0x01U;
    }
    if ((raw_vy > ctrl->max_vy) || (raw_vy < -ctrl->max_vy))
    {
        sat_mask |= 0x02U;
    }
    if ((raw_omega > ctrl->max_omega) || (raw_omega < -ctrl->max_omega))
    {
        sat_mask |= 0x04U;
    }

    ctrl->last_raw[0] = raw_vx;
    ctrl->last_raw[1] = raw_vy;
    ctrl->last_raw[2] = raw_omega;
    ctrl->last_sat_mask = sat_mask;

    *vx_cmd = lqr_clamp(raw_vx, ctrl->max_vx);
    *vy_cmd = lqr_clamp(raw_vy, ctrl->max_vy);
    *omega_cmd = lqr_clamp(raw_omega, ctrl->max_omega);

    return 0;
}
