/*
 * Host-side simulation & API tests for the Mangguo mecanum LQR controller.
 *
 * Build from the repository root (output stays under Model/Lqr/test/):
 *   gcc -O2 -Wall -Wextra -IModel/KF/inc -IModel/Lqr/inc \
 *       Model/Lqr/src/mecanum_lqr.c Model/Lqr/test/test_mecanum_lqr.c \
 *       -lm -o Model/Lqr/test/test_lqr.exe
 * Or: cd Model/Lqr/test && make run
 *
 * The simulation is intentionally limited to the competition actions:
 * straight forward, left/right strafe, sequential forward + strafe, hold,
 * initial yaw error and a yaw/velocity disturbance. No curved path is simulated.
 * This is a host model, not a real-vehicle accuracy claim.
 */
#include "mecanum_lqr.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define TEST_PI 3.14159265358979323846f
#define TEST_TWO_PI (2.0f * TEST_PI)

#define TEST_DT 0.01f
#define TEST_SEEDS 5U
#define TEST_MAX_STEPS 800U
#define TEST_MAX_WAYPOINTS 4U

#define TEST_TAU_V 0.10f
#define TEST_TAU_W 0.10f
#define TEST_DELAY_STEPS 2U

/* Measurement noise: representative EKF/IMU short-horizon noise, not 35 s drift. */
#define TEST_NOISE_POS_M 0.003f
#define TEST_NOISE_YAW_RAD 0.0015f
#define TEST_NOISE_VEL_MPS 0.01f
#define TEST_NOISE_OMEGA_RPS 0.01f

/* Acceptance thresholds. */
#define TH_POS_FINAL_M 0.010f
#define TH_YAW_FINAL_DEG 2.0f
#define TH_OVERSHOOT_PCT 10.0f
#define TH_XTRACK_PEAK_M 0.010f
#define TH_HOLD_POS_PEAK_M 0.010f
#define TH_HOLD_YAW_PEAK_DEG 2.0f
#define TH_YAW_SETTLE_S 1.5f
#define TH_DIST_POS_PEAK_M 0.050f
#define TH_DIST_YAW_PEAK_DEG 15.0f
#define TH_DIST_RECOVER_S 1.0f

#define TH_VEL_ERR_RMS_MPS 0.020f
#define TH_VEL_ERR_PEAK_MPS 0.050f
#define TH_STOP_SPEED_RMS_MPS 0.020f
#define TH_VEL_TARGET_IGNORED_M 3.0f

static uint32_t s_checks = 0U;
static uint32_t s_failures = 0U;

static void check(int condition, const char *what)
{
    s_checks++;
    if (condition)
    {
        printf("  ok   %s\n", what);
    }
    else
    {
        s_failures++;
        printf("  FAIL %s\n", what);
    }
}

/* ---------- deterministic RNG (xorshift32 + Box-Muller) ---------- */

static uint32_t s_rng = 0x12345678U;

static void rng_seed(uint32_t seed)
{
    s_rng = seed * 2654435761U + 0x9E3779B9U;
    if (s_rng == 0U)
    {
        s_rng = 0x12345678U;
    }
}

static float rng_uniform(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return (float)(s_rng >> 8) * (1.0f / 16777216.0f);
}

static float rng_gauss(void)
{
    float u1 = rng_uniform();
    float u2 = rng_uniform();

    if (u1 < 1.0e-6f)
    {
        u1 = 1.0e-6f;
    }
    return sqrtf(-2.0f * logf(u1)) * cosf(TEST_TWO_PI * u2);
}

static float wrap_pi(float angle)
{
    return atan2f(sinf(angle), cosf(angle));
}

static float deg_of_rad(float rad)
{
    return rad * (180.0f / TEST_PI);
}

/* ---------- plant: first-order actuator + body/world kinematics ---------- */

typedef struct
{
    float dt;
    float tau_v;
    float tau_w;
    float av;
    float bv;
    float aw;
    float bw;

    float x;
    float y;
    float yaw;
    float vx;
    float vy;
    float omega;

    float delay_buf[2][3];
    uint32_t delay_steps;
} plant_t;

static void plant_init(plant_t *p, float yaw0, uint32_t delay_steps)
{
    memset(p, 0, sizeof(*p));
    p->dt = TEST_DT;
    p->tau_v = TEST_TAU_V;
    p->tau_w = TEST_TAU_W;
    p->av = expf(-p->dt / p->tau_v);
    p->aw = expf(-p->dt / p->tau_w);
    p->bv = 1.0f - p->av;
    p->bw = 1.0f - p->aw;
    p->yaw = wrap_pi(yaw0);
    p->delay_steps = delay_steps;
}

/*
 * One 100 Hz plant step. cmd is the body command [vx,vy,omega] after the
 * controller's clamp; it is delayed by delay_steps samples and then drives
 * first-order velocity responses. dist is an optional external body velocity /
 * angular-rate disturbance (used only by the disturbance scenario). Yaw and
 * position are integrated with midpoint yaw.
 */
static void plant_step(plant_t *p, const float cmd[3], const float dist[3])
{
    float u_app[3];
    float vx_t;
    float vy_t;
    float w_t;
    float yaw_mid;
    uint32_t i;

    if (p->delay_steps == 0U)
    {
        u_app[0] = cmd[0];
        u_app[1] = cmd[1];
        u_app[2] = cmd[2];
    }
    else
    {
        u_app[0] = p->delay_buf[0][0];
        u_app[1] = p->delay_buf[0][1];
        u_app[2] = p->delay_buf[0][2];
        for (i = 0U; (i + 1U) < p->delay_steps; i++)
        {
            p->delay_buf[i][0] = p->delay_buf[i + 1U][0];
            p->delay_buf[i][1] = p->delay_buf[i + 1U][1];
            p->delay_buf[i][2] = p->delay_buf[i + 1U][2];
        }
        p->delay_buf[p->delay_steps - 1U][0] = cmd[0];
        p->delay_buf[p->delay_steps - 1U][1] = cmd[1];
        p->delay_buf[p->delay_steps - 1U][2] = cmd[2];
    }

    p->vx = p->av * p->vx + p->bv * u_app[0];
    p->vy = p->av * p->vy + p->bv * u_app[1];
    p->omega = p->aw * p->omega + p->bw * u_app[2];

    vx_t = p->vx + dist[0];
    vy_t = p->vy + dist[1];
    w_t = p->omega + dist[2];

    yaw_mid = p->yaw + 0.5f * w_t * p->dt;
    p->x += (vx_t * cosf(yaw_mid) - vy_t * sinf(yaw_mid)) * p->dt;
    p->y += (vx_t * sinf(yaw_mid) + vy_t * cosf(yaw_mid)) * p->dt;
    p->yaw = wrap_pi(p->yaw + w_t * p->dt);
}

/* ---------- scenario definitions & metrics ---------- */

typedef struct
{
    float t;
    float x;
    float y;
} waypoint_t;

typedef struct
{
    const char *name;
    waypoint_t wp[TEST_MAX_WAYPOINTS];
    uint32_t wp_count;
    float duration;
    float hold_s;
    float yaw0;
    float yaw_ref;
    int gate_xtrack;
    int gate_yaw_settle;
    int is_disturbance;
    float dist_t0;
    float dist_t1;
    float dist_vx;
    float dist_vy;
    float dist_omega;
} scenario_t;

typedef struct
{
    float t;
    float x;
    float y;
    float yaw;
    float vx;
    float vy;
    float omega;
    uint8_t sat_mask;
} sample_t;

typedef struct
{
    uint32_t error;
    float final_pos_m;
    float final_yaw_deg;
    float overshoot_pct;
    float xtrack_rms_m;
    float xtrack_peak_m;
    float hold_pos_rms_m;
    float hold_pos_peak_m;
    float hold_yaw_rms_deg;
    float hold_yaw_peak_deg;
    float settle_s;
    float yaw_settle_s;
    float yaw_peak_deg;
    float dist_pos_peak_m;
    float dist_yaw_peak_deg;
    float recover_s;
    uint32_t sat_steps;
    uint32_t sat_vx_steps;
    uint32_t sat_vy_steps;
    uint32_t sat_omega_steps;
    uint32_t hold_sat_steps;
} run_metrics_t;

static sample_t s_samples[TEST_MAX_STEPS];

/*
 * Scenario set. Sequential forward+strafe starts its second waypoint at 3.5 s;
 * hold windows are the last 2 s of each scenario. yaw_ref is always 0; initial
 * yaw 0.5 rad is the heading-error test. The disturbance is a 0.3 s external
 * body velocity/yaw-rate bump while holding position at x = 0.4 m.
 */
static const scenario_t s_scenarios[] =
{
    {
        "fwd_0.6",
        {{0.0f, 0.6f, 0.0f}},
        1U, 5.0f, 2.0f, 0.0f, 0.0f, 1, 0, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "fwd_1.0",
        {{0.0f, 1.0f, 0.0f}},
        1U, 6.5f, 2.0f, 0.0f, 0.0f, 1, 0, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "left_0.35",
        {{0.0f, 0.0f, 0.35f}},
        1U, 4.5f, 2.0f, 0.0f, 0.0f, 1, 0, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "right_0.35",
        {{0.0f, 0.0f, -0.35f}},
        1U, 4.5f, 2.0f, 0.0f, 0.0f, 1, 0, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "fwd+strafe",
        {{0.0f, 0.6f, 0.0f}, {3.5f, 0.6f, 0.3f}},
        2U, 7.5f, 2.0f, 0.0f, 0.0f, 1, 0, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "hold_0.4",
        {{0.0f, 0.4f, 0.0f}},
        1U, 5.5f, 2.0f, 0.0f, 0.0f, 1, 0, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "yaw_init_hold",
        {{0.0f, 0.0f, 0.0f}},
        1U, 4.5f, 2.0f, 0.5f, 0.0f, 0, 1, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "yaw_init_fwd",
        {{0.0f, 0.6f, 0.0f}},
        1U, 6.0f, 2.0f, 0.5f, 0.0f, 0, 1, 0,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    },
    {
        "yaw_disturb",
        {{0.0f, 0.4f, 0.0f}},
        1U, 6.5f, 2.0f, 0.0f, 0.0f, 0, 0, 1,
        3.2f, 3.5f, 0.0f, 0.15f, 1.5f
    }
};

#define SCENARIO_COUNT ((uint32_t)(sizeof(s_scenarios) / sizeof(s_scenarios[0])))

static const scenario_t *find_scenario(const char *name)
{
    uint32_t i;

    for (i = 0U; i < SCENARIO_COUNT; i++)
    {
        if (strcmp(s_scenarios[i].name, name) == 0)
        {
            return &s_scenarios[i];
        }
    }
    return NULL;
}

static void run_scenario(const mecanum_lqr_t *base_ctrl, const scenario_t *sc,
                         uint32_t seed, run_metrics_t *m)
{
    mecanum_lqr_t ctrl = *base_ctrl;
    plant_t plant;
    uint32_t steps;
    uint32_t i;
    uint32_t j;

    memset(m, 0, sizeof(*m));
    plant_init(&plant, sc->yaw0, TEST_DELAY_STEPS);
    rng_seed(seed);

    steps = (uint32_t)(sc->duration / TEST_DT + 0.5f);
    if (steps > TEST_MAX_STEPS)
    {
        steps = TEST_MAX_STEPS;
    }

    for (i = 0U; i < steps; i++)
    {
        float t = (float)i * TEST_DT;
        float xr = sc->wp[0].x;
        float yr = sc->wp[0].y;
        float dist[3] = {0.0f, 0.0f, 0.0f};
        mecanum_pose_t pose;
        float vx_meas;
        float vy_meas;
        float omega_meas;
        float cmd[3];
        int rc;

        for (j = 0U; j < sc->wp_count; j++)
        {
            if (t >= (sc->wp[j].t - 1.0e-6f))
            {
                xr = sc->wp[j].x;
                yr = sc->wp[j].y;
            }
        }

        if (sc->is_disturbance &&
            (t >= (sc->dist_t0 - 1.0e-6f)) &&
            (t < (sc->dist_t1 - 1.0e-6f)))
        {
            dist[0] = sc->dist_vx;
            dist[1] = sc->dist_vy;
            dist[2] = sc->dist_omega;
        }

        /* Measurements: EKF-like pose + body velocity + gyro rate noise. */
        pose.x = plant.x + rng_gauss() * TEST_NOISE_POS_M;
        pose.y = plant.y + rng_gauss() * TEST_NOISE_POS_M;
        pose.yaw = wrap_pi(plant.yaw + rng_gauss() * TEST_NOISE_YAW_RAD);
        vx_meas = plant.vx + dist[0] + rng_gauss() * TEST_NOISE_VEL_MPS;
        vy_meas = plant.vy + dist[1] + rng_gauss() * TEST_NOISE_VEL_MPS;
        omega_meas = plant.omega + dist[2] + rng_gauss() * TEST_NOISE_OMEGA_RPS;

        rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_POSITION,
                              xr, yr, sc->yaw_ref, 0.0f, 0.0f,
                              &pose, vx_meas, vy_meas, omega_meas,
                              &cmd[0], &cmd[1], &cmd[2]);
        if (rc != 0)
        {
            m->error = 1U;
            return;
        }

        s_samples[i].sat_mask = ctrl.last_sat_mask;
        plant_step(&plant, cmd, dist);

        s_samples[i].t = t + TEST_DT;
        s_samples[i].x = plant.x;
        s_samples[i].y = plant.y;
        s_samples[i].yaw = plant.yaw;
        s_samples[i].vx = plant.vx + dist[0];
        s_samples[i].vy = plant.vy + dist[1];
        s_samples[i].omega = plant.omega + dist[2];
    }

    {
        const sample_t *last = &s_samples[steps - 1U];
        float xr = sc->wp[sc->wp_count - 1U].x;
        float yr = sc->wp[sc->wp_count - 1U].y;
        float dx = last->x - xr;
        float dy = last->y - yr;
        float yaw_err_deg = fabsf(deg_of_rad(wrap_pi(last->yaw - sc->yaw_ref)));
        float hold_start = sc->duration - sc->hold_s;
        float sum_pos2 = 0.0f;
        float sum_yaw2 = 0.0f;
        uint32_t hold_n = 0U;
        uint32_t out_any = 0U;
        uint32_t out_yaw = 0U;
        float last_out_t = 0.0f;
        float last_yaw_out_t = 0.0f;

        m->final_pos_m = hypotf(dx, dy);
        m->final_yaw_deg = yaw_err_deg;

        /* Per-segment overshoot and cross-track error. */
        for (j = 0U; j < sc->wp_count; j++)
        {
            float ts = sc->wp[j].t;
            float te = (j + 1U < sc->wp_count) ? sc->wp[j + 1U].t : sc->duration;
            float x0 = (j == 0U) ? 0.0f : sc->wp[j - 1U].x;
            float y0 = (j == 0U) ? 0.0f : sc->wp[j - 1U].y;
            float seg_dx = sc->wp[j].x - x0;
            float seg_dy = sc->wp[j].y - y0;
            float len = hypotf(seg_dx, seg_dy);
            float ux;
            float uy;
            float sum_cross2 = 0.0f;
            float cross_peak = 0.0f;
            float max_proj = -1.0e9f;
            uint32_t n_seg = 0U;

            if (len < 1.0e-6f)
            {
                continue;
            }
            ux = seg_dx / len;
            uy = seg_dy / len;

            for (i = 0U; i < steps; i++)
            {
                float t = s_samples[i].t;
                int in_seg;

                if (j + 1U < sc->wp_count)
                {
                    in_seg = (t >= (ts - 1.0e-6f)) && (t < (te - 1.0e-6f));
                }
                else
                {
                    in_seg = (t >= (ts - 1.0e-6f)) && (t <= (te + 1.0e-6f));
                }
                if (!in_seg)
                {
                    continue;
                }

                {
                    float px = s_samples[i].x - x0;
                    float py = s_samples[i].y - y0;
                    float proj = px * ux + py * uy;
                    float cross = -px * uy + py * ux;
                    float abs_cross = fabsf(cross);

                    if (proj > max_proj)
                    {
                        max_proj = proj;
                    }
                    if (abs_cross > cross_peak)
                    {
                        cross_peak = abs_cross;
                    }
                    sum_cross2 += cross * cross;
                    n_seg++;
                }
            }

            if (n_seg > 0U)
            {
                float overshoot = 0.0f;
                float cross_rms = sqrtf(sum_cross2 / (float)n_seg);

                if (max_proj > len)
                {
                    overshoot = (max_proj - len) / len * 100.0f;
                }
                if (overshoot > m->overshoot_pct)
                {
                    m->overshoot_pct = overshoot;
                }
                if (cross_rms > m->xtrack_rms_m)
                {
                    m->xtrack_rms_m = cross_rms;
                }
                if (cross_peak > m->xtrack_peak_m)
                {
                    m->xtrack_peak_m = cross_peak;
                }
            }
        }

        /* Hold-window RMS/peak and saturation. */
        for (i = 0U; i < steps; i++)
        {
            const sample_t *s = &s_samples[i];
            float pe = hypotf(s->x - xr, s->y - yr);
            float ye = fabsf(deg_of_rad(wrap_pi(s->yaw - sc->yaw_ref)));
            int outside = (pe > TH_POS_FINAL_M) || (ye > TH_YAW_FINAL_DEG);

            if (ye > m->yaw_peak_deg)
            {
                m->yaw_peak_deg = ye;
            }
            if (s->sat_mask != 0U)
            {
                m->sat_steps++;
                if ((s->sat_mask & 0x01U) != 0U)
                {
                    m->sat_vx_steps++;
                }
                if ((s->sat_mask & 0x02U) != 0U)
                {
                    m->sat_vy_steps++;
                }
                if ((s->sat_mask & 0x04U) != 0U)
                {
                    m->sat_omega_steps++;
                }
            }
            if (outside)
            {
                out_any = 1U;
                last_out_t = s->t;
            }
            if (ye > TH_YAW_FINAL_DEG)
            {
                out_yaw = 1U;
                last_yaw_out_t = s->t;
            }

            if (s->t >= (hold_start - 1.0e-6f))
            {
                sum_pos2 += pe * pe;
                sum_yaw2 += ye * ye;
                if (pe > m->hold_pos_peak_m)
                {
                    m->hold_pos_peak_m = pe;
                }
                if (ye > m->hold_yaw_peak_deg)
                {
                    m->hold_yaw_peak_deg = ye;
                }
                if (s->sat_mask != 0U)
                {
                    m->hold_sat_steps++;
                }
                hold_n++;
            }
        }

        if (hold_n > 0U)
        {
            m->hold_pos_rms_m = sqrtf(sum_pos2 / (float)hold_n);
            m->hold_yaw_rms_deg = sqrtf(sum_yaw2 / (float)hold_n);
        }
        m->settle_s = out_any ? last_out_t : 0.0f;
        m->yaw_settle_s = out_yaw ? last_yaw_out_t : 0.0f;

        if (sc->is_disturbance)
        {
            float peak_pos = 0.0f;
            float peak_yaw = 0.0f;
            uint32_t rec_out = 0U;
            float last_rec_out_t = sc->dist_t1;

            for (i = 0U; i < steps; i++)
            {
                const sample_t *s = &s_samples[i];
                float pe = hypotf(s->x - xr, s->y - yr);
                float ye = fabsf(deg_of_rad(wrap_pi(s->yaw - sc->yaw_ref)));

                if (s->t >= (sc->dist_t0 - 1.0e-6f))
                {
                    if (pe > peak_pos)
                    {
                        peak_pos = pe;
                    }
                    if (ye > peak_yaw)
                    {
                        peak_yaw = ye;
                    }
                }
                if ((s->t >= (sc->dist_t1 - 1.0e-6f)) &&
                    ((pe > TH_POS_FINAL_M) || (ye > TH_YAW_FINAL_DEG)))
                {
                    rec_out = 1U;
                    last_rec_out_t = s->t;
                }
            }
            m->dist_pos_peak_m = peak_pos;
            m->dist_yaw_peak_deg = peak_yaw;
            m->recover_s = rec_out ? (last_rec_out_t - sc->dist_t1) : 0.0f;
        }
    }
}

static void aggregate_worst(const run_metrics_t *runs, uint32_t n,
                            run_metrics_t *out)
{
    uint32_t j;
    const run_metrics_t *r;

    memset(out, 0, sizeof(*out));
    for (j = 0U; j < n; j++)
    {
        r = &runs[j];
        out->error |= r->error;
        if (r->final_pos_m > out->final_pos_m) out->final_pos_m = r->final_pos_m;
        if (r->final_yaw_deg > out->final_yaw_deg) out->final_yaw_deg = r->final_yaw_deg;
        if (r->overshoot_pct > out->overshoot_pct) out->overshoot_pct = r->overshoot_pct;
        if (r->xtrack_rms_m > out->xtrack_rms_m) out->xtrack_rms_m = r->xtrack_rms_m;
        if (r->xtrack_peak_m > out->xtrack_peak_m) out->xtrack_peak_m = r->xtrack_peak_m;
        if (r->hold_pos_rms_m > out->hold_pos_rms_m) out->hold_pos_rms_m = r->hold_pos_rms_m;
        if (r->hold_pos_peak_m > out->hold_pos_peak_m) out->hold_pos_peak_m = r->hold_pos_peak_m;
        if (r->hold_yaw_rms_deg > out->hold_yaw_rms_deg) out->hold_yaw_rms_deg = r->hold_yaw_rms_deg;
        if (r->hold_yaw_peak_deg > out->hold_yaw_peak_deg) out->hold_yaw_peak_deg = r->hold_yaw_peak_deg;
        if (r->settle_s > out->settle_s) out->settle_s = r->settle_s;
        if (r->yaw_settle_s > out->yaw_settle_s) out->yaw_settle_s = r->yaw_settle_s;
        if (r->yaw_peak_deg > out->yaw_peak_deg) out->yaw_peak_deg = r->yaw_peak_deg;
        if (r->dist_pos_peak_m > out->dist_pos_peak_m) out->dist_pos_peak_m = r->dist_pos_peak_m;
        if (r->dist_yaw_peak_deg > out->dist_yaw_peak_deg) out->dist_yaw_peak_deg = r->dist_yaw_peak_deg;
        if (r->recover_s > out->recover_s) out->recover_s = r->recover_s;
        if (r->sat_steps > out->sat_steps) out->sat_steps = r->sat_steps;
        if (r->sat_vx_steps > out->sat_vx_steps) out->sat_vx_steps = r->sat_vx_steps;
        if (r->sat_vy_steps > out->sat_vy_steps) out->sat_vy_steps = r->sat_vy_steps;
        if (r->sat_omega_steps > out->sat_omega_steps) out->sat_omega_steps = r->sat_omega_steps;
        if (r->hold_sat_steps > out->hold_sat_steps) out->hold_sat_steps = r->hold_sat_steps;
    }
}

static int scenario_failures(const scenario_t *sc, const run_metrics_t *m,
                             int verbose)
{
    int f = 0;
    float hold_start = sc->duration - sc->hold_s;

    if (m->error)
    {
        if (verbose) printf("  FAIL %s: mecanum_lqr_step returned -1\n", sc->name);
        f++;
    }
    if (m->final_pos_m > TH_POS_FINAL_M)
    {
        if (verbose) printf("  FAIL %s: final position %.2f mm > %.1f mm\n", sc->name, m->final_pos_m * 1000.0f, TH_POS_FINAL_M * 1000.0f);
        f++;
    }
    if (m->final_yaw_deg > TH_YAW_FINAL_DEG)
    {
        if (verbose) printf("  FAIL %s: final yaw %.2f deg > %.1f deg\n", sc->name, m->final_yaw_deg, TH_YAW_FINAL_DEG);
        f++;
    }
    if (m->overshoot_pct > TH_OVERSHOOT_PCT)
    {
        if (verbose) printf("  FAIL %s: overshoot %.1f%% > %.1f%%\n", sc->name, m->overshoot_pct, TH_OVERSHOOT_PCT);
        f++;
    }
    if (m->hold_pos_peak_m > TH_HOLD_POS_PEAK_M)
    {
        if (verbose) printf("  FAIL %s: hold position peak %.2f mm > %.1f mm\n", sc->name, m->hold_pos_peak_m * 1000.0f, TH_HOLD_POS_PEAK_M * 1000.0f);
        f++;
    }
    if (m->hold_yaw_peak_deg > TH_HOLD_YAW_PEAK_DEG)
    {
        if (verbose) printf("  FAIL %s: hold yaw peak %.2f deg > %.1f deg\n", sc->name, m->hold_yaw_peak_deg, TH_HOLD_YAW_PEAK_DEG);
        f++;
    }
    if (m->hold_sat_steps != 0U)
    {
        if (verbose) printf("  FAIL %s: %u saturated steps during hold\n", sc->name, m->hold_sat_steps);
        f++;
    }
    if (m->settle_s > (hold_start + 0.02f))
    {
        if (verbose) printf("  FAIL %s: settle %.2f s > hold start %.2f s\n", sc->name, m->settle_s, hold_start);
        f++;
    }
    if (sc->gate_xtrack && (m->xtrack_peak_m > TH_XTRACK_PEAK_M))
    {
        if (verbose) printf("  FAIL %s: cross-track peak %.2f mm > %.1f mm\n", sc->name, m->xtrack_peak_m * 1000.0f, TH_XTRACK_PEAK_M * 1000.0f);
        f++;
    }
    if (sc->gate_yaw_settle && (m->yaw_settle_s > TH_YAW_SETTLE_S))
    {
        if (verbose) printf("  FAIL %s: yaw settle %.2f s > %.2f s\n", sc->name, m->yaw_settle_s, TH_YAW_SETTLE_S);
        f++;
    }
    if (!sc->is_disturbance && (fabsf(sc->yaw0) < 1.0e-6f) &&
        (m->yaw_peak_deg > TH_YAW_FINAL_DEG))
    {
        if (verbose) printf("  FAIL %s: peak yaw %.2f deg > %.1f deg\n", sc->name, m->yaw_peak_deg, TH_YAW_FINAL_DEG);
        f++;
    }
    if (sc->is_disturbance)
    {
        if (m->dist_pos_peak_m > TH_DIST_POS_PEAK_M)
        {
            if (verbose) printf("  FAIL %s: disturbance position peak %.2f mm > %.1f mm\n", sc->name, m->dist_pos_peak_m * 1000.0f, TH_DIST_POS_PEAK_M * 1000.0f);
            f++;
        }
        if (m->dist_yaw_peak_deg > TH_DIST_YAW_PEAK_DEG)
        {
            if (verbose) printf("  FAIL %s: disturbance yaw peak %.2f deg > %.1f deg\n", sc->name, m->dist_yaw_peak_deg, TH_DIST_YAW_PEAK_DEG);
            f++;
        }
        if (m->recover_s > TH_DIST_RECOVER_S)
        {
            if (verbose) printf("  FAIL %s: disturbance recovery %.2f s > %.2f s\n", sc->name, m->recover_s, TH_DIST_RECOVER_S);
            f++;
        }
    }
    return f;
}

static int report_scenario(const scenario_t *sc, const run_metrics_t *m)
{
    int fails = scenario_failures(sc, m, 0);

    printf("[%s] %-13s pos=%5.2fmm yaw=%4.2fdeg yaw_pk=%5.2fdeg over=%4.1f%% "
           "xtrk=%4.1f/%4.1fmm settle=%4.2fs yaw_settle=%4.2fs sat=%3u/%u (vx=%u vy=%u w=%u)\n",
           (fails == 0) ? "PASS" : "FAIL", sc->name,
           m->final_pos_m * 1000.0f, m->final_yaw_deg, m->yaw_peak_deg,
           m->overshoot_pct, m->xtrack_rms_m * 1000.0f,
           m->xtrack_peak_m * 1000.0f, m->settle_s, m->yaw_settle_s,
           m->sat_steps, (uint32_t)(sc->duration / TEST_DT + 0.5f),
           m->sat_vx_steps, m->sat_vy_steps, m->sat_omega_steps);
    printf("       hold %.1fs: pos RMS=%4.2fmm peak=%4.2fmm | yaw RMS=%4.2fdeg peak=%4.2fdeg | hold_sat=%u",
           sc->hold_s, m->hold_pos_rms_m * 1000.0f, m->hold_pos_peak_m * 1000.0f,
           m->hold_yaw_rms_deg, m->hold_yaw_peak_deg, m->hold_sat_steps);
    if (sc->is_disturbance)
    {
        printf(" | dist: pos_pk=%4.1fmm yaw_pk=%4.1fdeg recover=%4.2fs",
               m->dist_pos_peak_m * 1000.0f, m->dist_yaw_peak_deg, m->recover_s);
    }
    printf("\n");

    if (fails != 0)
    {
        (void)scenario_failures(sc, m, 1);
    }
    return fails;
}

/* ---------- velocity-mode test ---------- */

typedef struct
{
    uint32_t error;
    float vx_err_rms_mps;
    float vx_err_peak_mps;
    float vy_err_rms_mps;
    float vy_err_peak_mps;
    float stop_speed_rms_mps;
    float stop_speed_peak_mps;
    float final_yaw_deg;
    float yaw_settle_s;
    float final_pos_m;
    uint32_t sat_steps;
} vel_metrics_t;

static void run_velocity_mode(const mecanum_lqr_t *base_ctrl, uint32_t seed,
                              vel_metrics_t *m)
{
    mecanum_lqr_t ctrl = *base_ctrl;
    plant_t plant;
    uint32_t steps = (uint32_t)(2.5f / TEST_DT + 0.5f);
    uint32_t i;
    float sum_vx2 = 0.0f;
    float sum_vy2 = 0.0f;
    float sum_stop2 = 0.0f;
    uint32_t n_steady = 0U;
    uint32_t n_stop = 0U;
    uint32_t yaw_out = 0U;
    float last_yaw_out_t = 0.0f;

    memset(m, 0, sizeof(*m));
    plant_init(&plant, 0.5f, TEST_DELAY_STEPS);
    rng_seed(seed);

    for (i = 0U; i < steps; i++)
    {
        float t = (float)i * TEST_DT;
        float ffx = (t < 1.5f) ? 0.30f : 0.0f;
        float ffy = (t < 1.5f) ? -0.15f : 0.0f;
        float dist[3] = {0.0f, 0.0f, 0.0f};
        mecanum_pose_t pose;
        float vx_meas;
        float vy_meas;
        float omega_meas;
        float cmd[3];
        int rc;

        pose.x = plant.x + rng_gauss() * TEST_NOISE_POS_M;
        pose.y = plant.y + rng_gauss() * TEST_NOISE_POS_M;
        pose.yaw = wrap_pi(plant.yaw + rng_gauss() * TEST_NOISE_YAW_RAD);
        vx_meas = plant.vx + rng_gauss() * TEST_NOISE_VEL_MPS;
        vy_meas = plant.vy + rng_gauss() * TEST_NOISE_VEL_MPS;
        omega_meas = plant.omega + rng_gauss() * TEST_NOISE_OMEGA_RPS;

        /*
         * Position targets are deliberately (9, 9) to prove velocity mode
         * ignores x_ref/y_ref; yaw_ref is still honoured.
         */
        rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_VELOCITY,
                              9.0f, 9.0f, 0.0f, ffx, ffy,
                              &pose, vx_meas, vy_meas, omega_meas,
                              &cmd[0], &cmd[1], &cmd[2]);
        if (rc != 0)
        {
            m->error = 1U;
            return;
        }
        if (ctrl.last_sat_mask != 0U)
        {
            m->sat_steps++;
        }

        plant_step(&plant, cmd, dist);

        {
            float ts = t + TEST_DT;
            float pe = hypotf(plant.x, plant.y);
            float ye = fabsf(deg_of_rad(wrap_pi(plant.yaw)));

            if ((ts >= 1.0f) && (ts < 1.5f))
            {
                float ex = plant.vx - 0.30f;
                float ey = plant.vy - (-0.15f);
                sum_vx2 += ex * ex;
                sum_vy2 += ey * ey;
                if (fabsf(ex) > m->vx_err_peak_mps) m->vx_err_peak_mps = fabsf(ex);
                if (fabsf(ey) > m->vy_err_peak_mps) m->vy_err_peak_mps = fabsf(ey);
                n_steady++;
            }
            if (ts >= 2.2f)
            {
                float spd = hypotf(plant.vx, plant.vy);
                sum_stop2 += spd * spd;
                if (spd > m->stop_speed_peak_mps) m->stop_speed_peak_mps = spd;
                n_stop++;
            }
            if (ye > TH_YAW_FINAL_DEG)
            {
                yaw_out = 1U;
                last_yaw_out_t = ts;
            }
            m->final_yaw_deg = ye;
            m->final_pos_m = pe;
        }
    }

    if (n_steady > 0U)
    {
        m->vx_err_rms_mps = sqrtf(sum_vx2 / (float)n_steady);
        m->vy_err_rms_mps = sqrtf(sum_vy2 / (float)n_steady);
    }
    if (n_stop > 0U)
    {
        m->stop_speed_rms_mps = sqrtf(sum_stop2 / (float)n_stop);
    }
    m->yaw_settle_s = yaw_out ? last_yaw_out_t : 0.0f;
}

static void aggregate_vel_worst(const vel_metrics_t *runs, uint32_t n,
                                vel_metrics_t *out)
{
    uint32_t j;
    const vel_metrics_t *r;

    memset(out, 0, sizeof(*out));
    for (j = 0U; j < n; j++)
    {
        r = &runs[j];
        out->error |= r->error;
        if (r->vx_err_rms_mps > out->vx_err_rms_mps) out->vx_err_rms_mps = r->vx_err_rms_mps;
        if (r->vx_err_peak_mps > out->vx_err_peak_mps) out->vx_err_peak_mps = r->vx_err_peak_mps;
        if (r->vy_err_rms_mps > out->vy_err_rms_mps) out->vy_err_rms_mps = r->vy_err_rms_mps;
        if (r->vy_err_peak_mps > out->vy_err_peak_mps) out->vy_err_peak_mps = r->vy_err_peak_mps;
        if (r->stop_speed_rms_mps > out->stop_speed_rms_mps) out->stop_speed_rms_mps = r->stop_speed_rms_mps;
        if (r->stop_speed_peak_mps > out->stop_speed_peak_mps) out->stop_speed_peak_mps = r->stop_speed_peak_mps;
        if (r->final_yaw_deg > out->final_yaw_deg) out->final_yaw_deg = r->final_yaw_deg;
        if (r->yaw_settle_s > out->yaw_settle_s) out->yaw_settle_s = r->yaw_settle_s;
        if (r->final_pos_m > out->final_pos_m) out->final_pos_m = r->final_pos_m;
        if (r->sat_steps > out->sat_steps) out->sat_steps = r->sat_steps;
    }
}

/* ---------- API / gain / validation tests ---------- */

static void test_api_and_gain(void)
{
    mecanum_lqr_t ctrl;
    mecanum_lqr_t copy;
    mecanum_pose_t pose;
    float vx_cmd = 7.0f;
    float vy_cmd = 7.0f;
    float omega_cmd = 7.0f;
    float max_gain_diff = 0.0f;
    uint32_t i;
    uint32_t j;
    int rc;

    printf("\n=== 1. API / default gain / DARE / validation ===\n");
    memset(&ctrl, 0xA5, sizeof(ctrl));
    mecanum_lqr_init(&ctrl);

    check(fabsf(ctrl.dt - 0.01f) < 1.0e-7f, "init dt = 0.01 s");
    check(fabsf(ctrl.tau_v - 0.10f) < 1.0e-7f && fabsf(ctrl.tau_w - 0.10f) < 1.0e-7f,
          "init tau_v = tau_w = 0.10 s");
    check(fabsf(ctrl.kp_x - 2.5f) < 1.0e-7f && fabsf(ctrl.kp_y - 2.5f) < 1.0e-7f,
          "init kp_x = kp_y = 2.5 1/s");
    check(fabsf(ctrl.max_vx - 0.4f) < 1.0e-7f &&
          fabsf(ctrl.max_vy - 0.4f) < 1.0e-7f &&
          fabsf(ctrl.max_omega - 1.5f) < 1.0e-7f,
          "init limits 0.4/0.4/1.5");
    check(fabsf(ctrl.k[0][0] - 3.1648428f) < 1.0e-5f &&
          fabsf(ctrl.k[1][1] - 3.1648428f) < 1.0e-5f &&
          fabsf(ctrl.k[2][2] - 12.353309f) < 1.0e-5f &&
          fabsf(ctrl.k[2][3] - 2.3140104f) < 1.0e-5f,
          "init fixed K = [3.16484, 3.16484, 12.35331, 2.31401]");
    check((ctrl.last_sat_mask == 0U) && (ctrl.last_raw[0] == 0.0f),
          "init diagnostics clear");

    copy = ctrl;
    rc = mecanum_lqr_compute_gain(&ctrl);
    check(rc == 0, "compute_gain() converges on defaults");
    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 4U; j++)
        {
            float d = fabsf(ctrl.k[i][j] - copy.k[i][j]);
            if (d > max_gain_diff)
            {
                max_gain_diff = d;
            }
        }
    }
    printf("       max |K_recomputed - K_default| = %.3e\n", max_gain_diff);
    check(max_gain_diff < 1.0e-4f, "recomputed DARE K matches built-in default K");

    /* Invalid DARE inputs must fail and leave K untouched. */
    ctrl = copy;
    ctrl.dt = 0.0f;
    check(mecanum_lqr_compute_gain(&ctrl) == -1, "compute_gain rejects dt=0");
    check(memcmp(ctrl.k, copy.k, sizeof(ctrl.k)) == 0, "failed compute leaves K unchanged");
    ctrl = copy;
    ctrl.q_yaw = 0.0f;
    check(mecanum_lqr_compute_gain(&ctrl) == -1, "compute_gain rejects q_yaw=0");
    ctrl = copy;

    check(mecanum_lqr_set_weights(&ctrl, 50.0f, 50.0f, 100.0f, 10.0f, 1.0f, 1.0f, 1.0f) == 0,
          "set_weights() recomputes gain");
    check(fabsf(ctrl.k[0][0] - 4.2903f) < 1.0e-3f,
          "Q=(50,50,100,10) -> K_v ~= 4.2903");
    check(mecanum_lqr_set_weights(&ctrl, -1.0f, 50.0f, 100.0f, 10.0f, 1.0f, 1.0f, 1.0f) == -1,
          "set_weights rejects negative Q");
    ctrl = copy;
    check(mecanum_lqr_set_outer_gains(&ctrl, 3.0f, 2.0f) == 0 &&
          fabsf(ctrl.kp_x - 3.0f) < 1.0e-7f && fabsf(ctrl.kp_y - 2.0f) < 1.0e-7f,
          "set_outer_gains() accepts non-negative gains");
    check(mecanum_lqr_set_outer_gains(&ctrl, -1.0f, 2.0f) == -1,
          "set_outer_gains rejects negative gain");
    check(mecanum_lqr_set_limits(&ctrl, 0.5f, 0.3f, 1.0f) == 0 &&
          fabsf(ctrl.max_vx - 0.5f) < 1.0e-7f,
          "set_limits() accepts positive limits");
    check(mecanum_lqr_set_limits(&ctrl, 0.0f, 0.3f, 1.0f) == -1,
          "set_limits rejects zero limit");
    ctrl = copy;
    check(mecanum_lqr_set_plant(&ctrl, 0.01f, 0.08f, 0.12f) == 0 &&
          fabsf(ctrl.tau_v - 0.08f) < 1.0e-7f && fabsf(ctrl.tau_w - 0.12f) < 1.0e-7f,
          "set_plant() accepts positive tau and recomputes gain");
    check(mecanum_lqr_set_plant(&ctrl, 0.01f, 0.0f, 0.12f) == -1,
          "set_plant rejects tau_v=0");

    /* Step validation and output zeroing on errors. */
    ctrl = copy;
    memset(&pose, 0, sizeof(pose));
    vx_cmd = vy_cmd = omega_cmd = 7.0f;
    check(mecanum_lqr_step(NULL, MECANUM_LQR_MODE_VELOCITY, 0.0f, 0.0f, 0.0f,
                           0.0f, 0.0f, &pose, 0.0f, 0.0f, 0.0f,
                           &vx_cmd, &vy_cmd, &omega_cmd) == -1 &&
          vx_cmd == 0.0f && vy_cmd == 0.0f && omega_cmd == 0.0f,
          "step rejects NULL ctrl and zeroes outputs");
    vx_cmd = vy_cmd = omega_cmd = 7.0f;
    check(mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_VELOCITY, 0.0f, 0.0f, 0.0f,
                           0.0f, 0.0f, NULL, 0.0f, 0.0f, 0.0f,
                           &vx_cmd, &vy_cmd, &omega_cmd) == -1 &&
          vx_cmd == 0.0f,
          "step rejects NULL pose");
    vx_cmd = vy_cmd = omega_cmd = 7.0f;
    check(mecanum_lqr_step(&ctrl, (mecanum_lqr_mode_t)7, 0.0f, 0.0f, 0.0f,
                           0.0f, 0.0f, &pose, 0.0f, 0.0f, 0.0f,
                           &vx_cmd, &vy_cmd, &omega_cmd) == -1,
          "step rejects invalid mode");
    vx_cmd = vy_cmd = omega_cmd = 7.0f;
    check(mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_POSITION, NAN, 0.0f, 0.0f,
                           0.0f, 0.0f, &pose, 0.0f, 0.0f, 0.0f,
                           &vx_cmd, &vy_cmd, &omega_cmd) == -1,
          "position mode rejects NaN x_ref");
    check(mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_POSITION, 0.0f, 0.0f, 0.0f,
                           0.0f, 0.0f, &pose, NAN, 0.0f, 0.0f,
                           &vx_cmd, &vy_cmd, &omega_cmd) == -1,
          "step rejects NaN vx");

    /* Velocity mode ignores x_ref/y_ref (even NaN), position not involved. */
    vx_cmd = vy_cmd = omega_cmd = 7.0f;
    rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_VELOCITY, NAN, NAN, 0.0f,
                          0.0f, 0.0f, &pose, 0.0f, 0.0f, 0.0f,
                          &vx_cmd, &vy_cmd, &omega_cmd);
    check(rc == 0 && fabsf(vx_cmd) < 1.0e-6f && fabsf(vy_cmd) < 1.0e-6f &&
          fabsf(omega_cmd) < 1.0e-6f,
          "velocity mode ignores x_ref/y_ref (NaN accepted, zero output)");

    /* Output saturation and diagnostics. */
    rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_VELOCITY, 0.0f, 0.0f, 1.0f,
                          5.0f, -5.0f, &pose, 0.0f, 0.0f, 0.0f,
                          &vx_cmd, &vy_cmd, &omega_cmd);
    check(rc == 0 && fabsf(vx_cmd - ctrl.max_vx) < 1.0e-6f &&
          fabsf(vy_cmd + ctrl.max_vy) < 1.0e-6f &&
          fabsf(omega_cmd - ctrl.max_omega) < 1.0e-6f,
          "outputs clamped to +max_vx / -max_vy / +max_omega");
    check(ctrl.last_sat_mask == 0x07U && ctrl.last_raw[0] > ctrl.max_vx &&
          ctrl.last_raw[1] < -ctrl.max_vy && ctrl.last_raw[2] > ctrl.max_omega,
          "last_raw/last_sat_mask report saturation");

    /*
     * Yaw error wrap across the ±pi boundary: pose ~+pi, yaw_ref ~-pi gives a
     * -0.04 rad error (not ~2pi); the opposite pair gives +0.04 rad. Both must
     * produce small, non-saturated omega commands of the correct sign.
     */
    pose.x = 0.0f;
    pose.y = 0.0f;
    pose.yaw = TEST_PI - 0.02f;
    rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_VELOCITY, 0.0f, 0.0f,
                          -TEST_PI + 0.02f, 0.0f, 0.0f, &pose,
                          0.0f, 0.0f, 0.0f,
                          &vx_cmd, &vy_cmd, &omega_cmd);
    check(rc == 0 && omega_cmd > 0.2f && omega_cmd < 1.0f &&
          ctrl.last_sat_mask == 0U,
          "yaw wrap across +pi/-pi: small positive omega (not saturated)");
    pose.yaw = -TEST_PI + 0.02f;
    rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_VELOCITY, 0.0f, 0.0f,
                          TEST_PI - 0.02f, 0.0f, 0.0f, &pose,
                          0.0f, 0.0f, 0.0f,
                          &vx_cmd, &vy_cmd, &omega_cmd);
    check(rc == 0 && omega_cmd < -0.2f && omega_cmd > -1.0f &&
          ctrl.last_sat_mask == 0U,
          "yaw wrap across -pi/+pi: small negative omega (not saturated)");

    /* Position error rotation into body frame. */
    pose.x = 0.0f;
    pose.y = 0.0f;
    pose.yaw = 0.5f * TEST_PI;
    rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_POSITION, 0.01f, 0.0f,
                          0.5f * TEST_PI, 0.0f, 0.0f, &pose,
                          0.0f, 0.0f, 0.0f,
                          &vx_cmd, &vy_cmd, &omega_cmd);
    check(rc == 0 && fabsf(vx_cmd) < 1.0e-5f && vy_cmd < -0.05f &&
          vy_cmd > -0.15f && fabsf(omega_cmd) < 1.0e-5f,
          "position mode rotates world +x error to body -y at yaw=+pi/2");

    /* Hold at target with zero heading error: commands ~0. */
    pose.x = 0.5f;
    pose.y = 0.2f;
    pose.yaw = 0.0f;
    rc = mecanum_lqr_step(&ctrl, MECANUM_LQR_MODE_POSITION, 0.5f, 0.2f, 0.0f,
                          0.0f, 0.0f, &pose, 0.0f, 0.0f, 0.0f,
                          &vx_cmd, &vy_cmd, &omega_cmd);
    check(rc == 0 && fabsf(vx_cmd) < 1.0e-6f && fabsf(vy_cmd) < 1.0e-6f &&
          fabsf(omega_cmd) < 1.0e-6f,
          "position hold at target with zero velocity outputs ~0");
}

/* ---------- main ---------- */

int main(void)
{
    mecanum_lqr_t ctrl;
    mecanum_lqr_t ctrl_k0;
    run_metrics_t lqr_results[SCENARIO_COUNT];
    uint32_t i;
    uint32_t s;
    int sim_failures = 0;
    int vel_failures = 0;
    int baseline_ok = 1;
    vel_metrics_t vel_runs[TEST_SEEDS];
    vel_metrics_t vel_worst;

    printf("============================================================\n");
    printf("Mangguo AgriCore - mecanum LQR host simulation & API tests\n");
    printf("============================================================\n");
    printf("Controller: dt=0.01s tau_v=tau_w=0.10s kp=2.5 Q=diag(25,25,200,10) R=I\n");
    printf("Limits: vx=0.4m/s vy=0.4m/s omega=1.5rad/s\n");
    printf("Plant: first-order 100Hz, %u-step command delay, midpoint kinematics\n",
           TEST_DELAY_STEPS);
    printf("Noise: pos=%.1fmm yaw=%.3fdeg vel=%.3fm/s omega=%.3frad/s (Gaussian)\n",
           TEST_NOISE_POS_M * 1000.0f, deg_of_rad(TEST_NOISE_YAW_RAD),
           TEST_NOISE_VEL_MPS, TEST_NOISE_OMEGA_RPS);
    printf("Scenarios: %u, each worst-case over %u noise seeds; thresholds: "
           "pos<%.0fmm yaw<%.0fdeg over<%.0f%% xtrack<%.0fmm hold_sat=0\n\n",
           SCENARIO_COUNT, TEST_SEEDS, TH_POS_FINAL_M * 1000.0f,
           TH_YAW_FINAL_DEG, TH_OVERSHOOT_PCT,
           TH_XTRACK_PEAK_M * 1000.0f);

    test_api_and_gain();
    printf("\nAPI checks: %u/%u passed\n", s_checks - s_failures, s_checks);

    mecanum_lqr_init(&ctrl);

    printf("\n=== 2. Position / yaw-hold scenarios (worst of %u seeds) ===\n",
           TEST_SEEDS);
    for (i = 0U; i < SCENARIO_COUNT; i++)
    {
        run_metrics_t runs[TEST_SEEDS];

        for (s = 0U; s < TEST_SEEDS; s++)
        {
            run_scenario(&ctrl, &s_scenarios[i], s + 1U, &runs[s]);
        }
        aggregate_worst(runs, TEST_SEEDS, &lqr_results[i]);
        if (report_scenario(&s_scenarios[i], &lqr_results[i]) != 0)
        {
            sim_failures++;
        }
    }
    printf("\nSimulation scenarios: %u/%u passed\n",
           SCENARIO_COUNT - (uint32_t)sim_failures, SCENARIO_COUNT);

    printf("\n=== 3. Velocity mode: ff=(0.30,-0.15) m/s for 1.5s, then stop 1.0s ===\n");
    printf("Targets (9,9) passed deliberately; yaw0=0.5rad; yaw_ref=0; worst of %u seeds\n",
           TEST_SEEDS);
    for (s = 0U; s < TEST_SEEDS; s++)
    {
        run_velocity_mode(&ctrl, s + 1U, &vel_runs[s]);
    }
    aggregate_vel_worst(vel_runs, TEST_SEEDS, &vel_worst);
    printf("velocity: vx err RMS=%5.2fmm/s peak=%5.2fmm/s | vy err RMS=%5.2fmm/s peak=%5.2fmm/s\n",
           vel_worst.vx_err_rms_mps * 1000.0f, vel_worst.vx_err_peak_mps * 1000.0f,
           vel_worst.vy_err_rms_mps * 1000.0f, vel_worst.vy_err_peak_mps * 1000.0f);
    printf("stop: speed RMS=%5.2fmm/s peak=%5.2fmm/s | final yaw=%4.2fdeg yaw_settle=%4.2fs | final pos=%5.2fmm (target 9m away) sat=%u\n",
           vel_worst.stop_speed_rms_mps * 1000.0f,
           vel_worst.stop_speed_peak_mps * 1000.0f, vel_worst.final_yaw_deg,
           vel_worst.yaw_settle_s, vel_worst.final_pos_m * 1000.0f,
           vel_worst.sat_steps);
    if (vel_worst.error != 0U) vel_failures++;
    if (vel_worst.vx_err_rms_mps > TH_VEL_ERR_RMS_MPS) vel_failures++;
    if (vel_worst.vx_err_peak_mps > TH_VEL_ERR_PEAK_MPS) vel_failures++;
    if (vel_worst.vy_err_rms_mps > TH_VEL_ERR_RMS_MPS) vel_failures++;
    if (vel_worst.vy_err_peak_mps > TH_VEL_ERR_PEAK_MPS) vel_failures++;
    if (vel_worst.stop_speed_rms_mps > TH_STOP_SPEED_RMS_MPS) vel_failures++;
    if (vel_worst.final_yaw_deg > TH_YAW_FINAL_DEG) vel_failures++;
    if (vel_worst.yaw_settle_s > TH_YAW_SETTLE_S) vel_failures++;
    if (vel_worst.final_pos_m > TH_VEL_TARGET_IGNORED_M) vel_failures++;
    printf("[%s] velocity mode / target ignored / stop / yaw hold\n",
           (vel_failures == 0) ? "PASS" : "FAIL");

    printf("\n=== 4. Baseline: LQR vs K=0 (outer P + feedforward only, no inner feedback) ===\n");
    printf("%-14s %-5s %10s %10s %9s %10s %12s %12s\n",
           "scenario", "ctrl", "final_pos", "final_yaw", "settle", "recover",
           "xtrack_pk", "hold_yaw_pk");
    ctrl_k0 = ctrl;
    memset(ctrl_k0.k, 0, sizeof(ctrl_k0.k));

    {
        static const char *const cmp_names[3] =
        {
            "fwd_0.6", "yaw_init_fwd", "yaw_disturb"
        };
        uint32_t ci;

        for (ci = 0U; ci < 3U; ci++)
        {
            const scenario_t *sc = find_scenario(cmp_names[ci]);
            run_metrics_t k0_runs[TEST_SEEDS];
            run_metrics_t k0_agg;
            run_metrics_t lqr_agg;
            uint32_t lqr_idx = 0U;

            if (sc == NULL)
            {
                baseline_ok = 0;
                continue;
            }
            for (i = 0U; i < SCENARIO_COUNT; i++)
            {
                if (&s_scenarios[i] == sc)
                {
                    lqr_idx = i;
                    break;
                }
            }
            lqr_agg = lqr_results[lqr_idx];
            for (s = 0U; s < TEST_SEEDS; s++)
            {
                run_scenario(&ctrl_k0, sc, s + 1U, &k0_runs[s]);
            }
            aggregate_worst(k0_runs, TEST_SEEDS, &k0_agg);

            printf("%-14s %-5s %7.2fmm %7.2fdeg %7.2fs %8.2fs %9.2fmm %9.2fdeg\n",
                   sc->name, "LQR", lqr_agg.final_pos_m * 1000.0f,
                   lqr_agg.final_yaw_deg, lqr_agg.settle_s, lqr_agg.recover_s,
                   lqr_agg.xtrack_peak_m * 1000.0f, lqr_agg.hold_yaw_peak_deg);
            printf("%-14s %-5s %7.2fmm %7.2fdeg %7.2fs %8.2fs %9.2fmm %9.2fdeg\n",
                   sc->name, "K=0", k0_agg.final_pos_m * 1000.0f,
                   k0_agg.final_yaw_deg, k0_agg.settle_s, k0_agg.recover_s,
                   k0_agg.xtrack_peak_m * 1000.0f, k0_agg.hold_yaw_peak_deg);

            if (strcmp(sc->name, "yaw_init_fwd") == 0)
            {
                if (!((lqr_agg.final_yaw_deg < TH_YAW_FINAL_DEG) &&
                      (k0_agg.final_yaw_deg > TH_YAW_FINAL_DEG)))
                {
                    baseline_ok = 0;
                }
            }
            if (strcmp(sc->name, "yaw_disturb") == 0)
            {
                if (!((lqr_agg.final_yaw_deg < TH_YAW_FINAL_DEG) &&
                      (k0_agg.final_yaw_deg > TH_YAW_FINAL_DEG) &&
                      (lqr_agg.recover_s < TH_DIST_RECOVER_S) &&
                      (k0_agg.recover_s > TH_DIST_RECOVER_S)))
                {
                    baseline_ok = 0;
                }
            }
        }
    }
    printf("K=0 aligned forward still converges (ideal plant, outer P only); it cannot\n");
    printf("correct yaw initial error or reject the yaw disturbance -> LQR inner loop is\n");
    printf("needed for heading hold. [%s] baseline effect\n",
           baseline_ok ? "PASS" : "FAIL");

    printf("\n=== Summary ===\n");
    printf("API checks:          %u/%u %s\n", s_checks - s_failures, s_checks,
           (s_failures == 0U) ? "PASS" : "FAIL");
    printf("Simulation scenarios: %u/%u %s\n",
           SCENARIO_COUNT - (uint32_t)sim_failures, SCENARIO_COUNT,
           (sim_failures == 0) ? "PASS" : "FAIL");
    printf("Velocity mode:       %s\n", (vel_failures == 0) ? "PASS" : "FAIL");
    printf("Baseline effect:     %s\n", baseline_ok ? "PASS" : "FAIL");

    if ((s_failures == 0U) && (sim_failures == 0) && (vel_failures == 0) &&
        baseline_ok)
    {
        printf("\nTEST PASS\n");
        return 0;
    }
    printf("\nTEST FAIL\n");
    return 1;
}
