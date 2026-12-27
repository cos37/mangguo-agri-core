/*
 * Host-side simulation test for mecanum odometry + gyro EKF.
 * Build: gcc -I../inc test_mecanum_ekf.c ../src/mecanum_ekf.c -lm -o test_ekf
 */
#include "mecanum_ekf.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846f
#define DT 0.01f
#define STEPS 3500

static uint32_t s_rng = 0x12345678U;

static float rand_uniform(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return (float)(s_rng & 0xFFFFFFU) / 16777216.0f;
}

static float rand_gauss(void)
{
    float u1 = rand_uniform();
    float u2 = rand_uniform();
    if (u1 < 1e-6f)
    {
        u1 = 1e-6f;
    }
    return sqrtf(-2.0f * logf(u1)) * cosf(2.0f * PI * u2);
}

static void true_velocity(float t, float *vx, float *vy, float *w)
{
    if (t < 4.0f)
    {
        *vx = 0.60f; *vy = 0.00f; *w = 0.00f;
    }
    else if (t < 8.0f)
    {
        *vx = 0.00f; *vy = 0.40f; *w = 0.00f;
    }
    else if (t < 12.0f)
    {
        *vx = 0.00f; *vy = 0.00f; *w = 1.20f;
    }
    else if (t < 20.0f)
    {
        *vx = 0.75f; *vy = 0.20f; *w = 0.55f;
    }
    else if (t < 28.0f)
    {
        *vx = 0.50f; *vy = -0.30f; *w = -0.80f;
    }
    else
    {
        *vx = -0.55f; *vy = 0.20f; *w = 0.35f;
    }
}

static void true_step(mecanum_pose_t *pose, float vx, float vy, float w, float dt)
{
    float c = cosf(pose->yaw + 0.5f * w * dt);
    float s = sinf(pose->yaw + 0.5f * w * dt);
    pose->x += (vx * c - vy * s) * dt;
    pose->y += (vx * s + vy * c) * dt;
    pose->yaw = mecanum_wrap_pi(pose->yaw + w * dt);
}

static float yaw_err(float a, float b)
{
    return mecanum_wrap_pi(a - b);
}

int main(void)
{
    mecanum_params_t p;
    mecanum_ekf_t ekf;
    mecanum_pose_t truth;
    mecanum_pose_t odom;
    float wheel_pos_m[4] = {0};
    int32_t prev_counts[4] = {0};
    float gyro_bias_w = 0.008f;
    float wheel_yaw_bias = 0.01f; /* simulated 2% left/right mismatch */
    float sum_odom_pos2 = 0.0f, sum_odom_yaw2 = 0.0f;
    float sum_gyro_yaw2 = 0.0f;
    float sum_ekf_pos2 = 0.0f, sum_ekf_yaw2 = 0.0f;
    float sum_ekf_vel2 = 0.0f;
    uint32_t n = 0;
    float t = 0.0f;
    uint32_t i;

    p.track_m = 0.20912f;
    p.wheelbase_m = 0.1214f;
    p.wheel_radius_m = 0.0385f;
    p.gear_ratio = 5.18f;
    p.counts_per_motor_rev = 65536.0f;

    memset(&truth, 0, sizeof(truth));
    memset(&odom, 0, sizeof(odom));
    mecanum_ekf_init(&ekf);
    mecanum_ekf_reset(&ekf, 0.0f);
    odom.yaw = 0.0f;

    for (i = 0U; i < STEPS; i++)
    {
        float vx, vy, w;
        float wheel_true[4];
        float wheel_meas[4];
        float wheel_delta[4];
        float vx_w, vy_w, w_w;
        float gyro_w;
        float gyro_yaw;
        float err;
        int32_t counts[4];
        uint32_t wk;

        true_velocity(t, &vx, &vy, &w);
        mecanum_inverse(&p, vx, vy, w, wheel_true);

        for (wk = 0U; wk < 4U; wk++)
        {
            float n = rand_gauss() * 0.025f;
            float slip = (wk == MECANUM_WHEEL_FL || wk == MECANUM_WHEEL_RL) ?
                (1.0f - wheel_yaw_bias) : 1.0f;
            wheel_pos_m[wk] += wheel_true[wk] * slip * DT;
            counts[wk] = (int32_t)lroundf(wheel_pos_m[wk] * p.counts_per_motor_rev *
                                          p.gear_ratio /
                                          (2.0f * PI * p.wheel_radius_m));
            wheel_delta[wk] = mecanum_counts_to_m(&p,
                (float)(counts[wk] - prev_counts[wk]));
            prev_counts[wk] = counts[wk];
            /* 打滑同时影响位置计数和轮速回传；陀螺仪用来纠正轮速 yaw 偏差。 */
            wheel_meas[wk] = wheel_true[wk] * slip + n;
        }
        mecanum_forward(&p, wheel_meas, &vx_w, &vy_w, &w_w);

        true_step(&truth, vx, vy, w, DT);

        /* Gyro: angular-rate bias + noise; yaw absolute with noise and wrap. */
        gyro_w = w + gyro_bias_w + rand_gauss() * 0.015f;
        gyro_yaw = mecanum_wrap_pi(truth.yaw + rand_gauss() * 0.010f);

        mecanum_ekf_predict(&ekf, DT);
        mecanum_ekf_update_wheel(&ekf, vx_w, vy_w, w_w);
        mecanum_ekf_update_gyro(&ekf, gyro_w, gyro_yaw);

        mecanum_odom_step(&p, &odom, wheel_delta);

        err = odom.x - truth.x;
        sum_odom_pos2 += err * err;
        err = odom.y - truth.y;
        sum_odom_pos2 += err * err;
        err = yaw_err(odom.yaw, truth.yaw);
        sum_odom_yaw2 += err * err;
        err = yaw_err(gyro_yaw, truth.yaw);
        sum_gyro_yaw2 += err * err;
        err = ekf.x[MECANUM_EKF_X] - truth.x;
        sum_ekf_pos2 += err * err;
        err = ekf.x[MECANUM_EKF_Y] - truth.y;
        sum_ekf_pos2 += err * err;
        err = yaw_err(ekf.x[MECANUM_EKF_YAW], truth.yaw);
        sum_ekf_yaw2 += err * err;
        err = ekf.x[MECANUM_EKF_VX] - vx;
        sum_ekf_vel2 += err * err;
        err = ekf.x[MECANUM_EKF_VY] - vy;
        sum_ekf_vel2 += err * err;
        n++;
        t += DT;

        if ((i % 500U) == 0U)
        {
            printf("t=%4.1fs true=(%6.3f,%6.3f,%6.1fdeg) odom=(%6.3f,%6.3f,%6.1fdeg) "
                   "ekf=(%6.3f,%6.3f,%6.1fdeg) v=(%.2f,%.2f) w=%.2f\n",
                   t, truth.x, truth.y, truth.yaw * 180.0f / PI,
                   odom.x, odom.y, odom.yaw * 180.0f / PI,
                   ekf.x[MECANUM_EKF_X], ekf.x[MECANUM_EKF_Y],
                   ekf.x[MECANUM_EKF_YAW] * 180.0f / PI,
                   ekf.x[MECANUM_EKF_VX], ekf.x[MECANUM_EKF_VY],
                   ekf.x[MECANUM_EKF_OMEGA]);
        }
    }

    {
        float odom_pos_rmse = sqrtf(sum_odom_pos2 / (2.0f * (float)n));
        float odom_yaw_rmse = sqrtf(sum_odom_yaw2 / (float)n);
        float gyro_yaw_rmse = sqrtf(sum_gyro_yaw2 / (float)n);
        float ekf_pos_rmse = sqrtf(sum_ekf_pos2 / (2.0f * (float)n));
        float ekf_yaw_rmse = sqrtf(sum_ekf_yaw2 / (float)n);
        float ekf_vel_rmse = sqrtf(sum_ekf_vel2 / (2.0f * (float)n));

        printf("\nRMS over %u steps (%.1f s):\n", (unsigned)n, t);
        printf("  odom   pos=%.4f m  yaw=%.4f rad (%.2f deg)\n",
               odom_pos_rmse, odom_yaw_rmse, odom_yaw_rmse * 180.0f / PI);
        printf("  gyro   yaw=%.4f rad (%.2f deg)\n",
               gyro_yaw_rmse, gyro_yaw_rmse * 180.0f / PI);
        printf("  ekf    pos=%.4f m  yaw=%.4f rad (%.2f deg)  v=%.3f m/s\n",
               ekf_pos_rmse, ekf_yaw_rmse, ekf_yaw_rmse * 180.0f / PI,
               ekf_vel_rmse);
        printf("  final  true=(%.3f,%.3f,%.1fdeg) odom=(%.3f,%.3f,%.1fdeg) "
               "ekf=(%.3f,%.3f,%.1fdeg)\n",
               truth.x, truth.y, truth.yaw * 180.0f / PI,
               odom.x, odom.y, odom.yaw * 180.0f / PI,
               ekf.x[MECANUM_EKF_X], ekf.x[MECANUM_EKF_Y],
               ekf.x[MECANUM_EKF_YAW] * 180.0f / PI);

        if ((ekf_pos_rmse > 0.15f) || (ekf_yaw_rmse > 0.08f) ||
            (ekf_yaw_rmse >= odom_yaw_rmse))
        {
            printf("TEST FAIL\n");
            return 1;
        }
        printf("TEST PASS\n");
    }
    return 0;
}
