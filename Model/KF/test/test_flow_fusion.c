/* Host simulation: 6-state velocity EKF with wheel + optical-flow velocity updates.
 * Compares odom-only / flow-only / fused under different bias scenarios.
 */
#include "mecanum_ekf.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define DT 0.02f
#define STEPS 500
#define TRIALS 40
#define V_TRUE 0.30f
#define YAW0 0.0f

static float gauss(void)
{
    float sum = 0.0f;
    int i;
    for (i = 0; i < 12; i++)
    {
        sum += (float)rand() / (float)RAND_MAX;
    }
    return sum - 6.0f;
}

static float run_mode(int mode, float odom_bias, float flow_bias, int seed,
                      uint32_t *rejects)
{
    mecanum_ekf_t ekf;
    float x_true = 0.0f;
    float omega_true = 0.0f;
    int i;

    srand((unsigned)seed);
    mecanum_ekf_init(&ekf);
    mecanum_ekf_reset(&ekf, YAW0);
    for (i = 0; i < STEPS; i++)
    {
        float odom_vx = V_TRUE * (1.0f + odom_bias) + 0.03f * gauss();
        float odom_vy = 0.0f + 0.03f * gauss();
        float odom_w = omega_true + 0.005f * gauss();
        float flow_vx = V_TRUE * (1.0f + flow_bias) + 0.04f * gauss();
        float flow_vy = 0.0f + 0.04f * gauss();
        float gyro_w = omega_true + 0.002f * gauss();
        float gyro_yaw = YAW0 + 0.002f * gauss();

        x_true += V_TRUE * DT;

        mecanum_ekf_predict(&ekf, DT);
        if ((mode == 0) || (mode == 2))
        {
            mecanum_ekf_update_wheel(&ekf, odom_vx, odom_vy, odom_w);
        }
        if ((mode == 1) || (mode == 2))
        {
            mecanum_ekf_update_flow(&ekf, flow_vx, flow_vy);
        }
        mecanum_ekf_update_gyro(&ekf, gyro_w, gyro_yaw);
    }
    if (rejects != NULL)
    {
        *rejects = ekf.flow_rejects;
    }
    return ekf.x[MECANUM_EKF_X] - x_true;
}

int main(void)
{
    struct
    {
        const char *name;
        float odom_bias;
        float flow_bias;
    } scenarios[] = {
        {"both good", 0.00f, 0.00f},
        {"flow -20%", 0.00f, -0.20f},
        {"odom -20% (slip)", -0.20f, 0.00f},
        {"flow -50%", 0.00f, -0.50f},
    };
    size_t s;
    int mode;

    printf("6-state EKF velocity fusion sim: true x=%.2fm (v=%.2fm/s, %d steps, %d trials)\n",
           V_TRUE * DT * STEPS, V_TRUE, STEPS, TRIALS);
    printf("mean final x error (mm), negative = underestimate\n");
    printf("%-18s %12s %12s %12s  flow_rejects\n", "scenario", "odom-only", "flow-only", "fused");
    for (s = 0; s < sizeof(scenarios) / sizeof(scenarios[0]); s++)
    {
        double sum[3] = {0.0, 0.0, 0.0};
        uint32_t rejects = 0U;
        for (mode = 0; mode < 3; mode++)
        {
            int t;
            for (t = 0; t < TRIALS; t++)
            {
                uint32_t r = 0U;
                sum[mode] += run_mode(mode, scenarios[s].odom_bias,
                                      scenarios[s].flow_bias, 1000 + t, &r) * 1000.0;
                if (mode == 2)
                {
                    rejects += r;
                }
            }
            sum[mode] /= (double)TRIALS;
        }
        printf("%-18s %12.1f %12.1f %12.1f  %u\n",
               scenarios[s].name, sum[0], sum[1], sum[2],
               (unsigned)(rejects / (uint32_t)TRIALS));
    }
    return 0;
}
