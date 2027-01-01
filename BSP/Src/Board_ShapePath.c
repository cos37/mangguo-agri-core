// 形状路径生成：矩形/五角星/心形；只做几何，不访问控制或 HAL。
#include "Board_ShapePath.h"
#include <math.h>

#define SHAPE_PI 3.14159265358979323846f
#define SHAPE_HEART_SEGMENTS 24U

static uint8_t Shape_Rect(float width_m, float height_m, float *x, float *y)
{
    x[0] = 0.0f;
    y[0] = 0.0f;
    x[1] = width_m;
    y[1] = 0.0f;
    x[2] = width_m;
    y[2] = height_m;
    x[3] = 0.0f;
    y[3] = height_m;
    x[4] = 0.0f;
    y[4] = 0.0f;
    return 5U;
}

// 五角星用一笔画顺序（隔一个顶点连接）。起点取左下顶点（角度 144°），
// 这样星形基本落在车体前方；顶点 0 指向当前前方（“上”）。
static uint8_t Shape_Star(float diameter_m, float *x, float *y)
{
    const float radius = 0.5f * diameter_m;
    const float step = (2.0f * SHAPE_PI) / 5.0f;
    const float start_x = radius * cosf(2.0f * step);
    const float start_y = radius * sinf(2.0f * step);
    uint8_t i;

    for (i = 0U; i < 6U; i++)
    {
        uint8_t k = (uint8_t)((2U + 2U * i) % 5U);
        float angle = (float)k * step;

        x[i] = radius * cosf(angle) - start_x;
        y[i] = radius * sinf(angle) - start_y;
    }
    x[0] = 0.0f;
    y[0] = 0.0f;
    x[5] = 0.0f;
    y[5] = 0.0f;
    return 6U;
}

// 心形经典参数曲线：横轴映射到车体左右（left），纵轴映射到车体前方（forward）。
// 从下尖 (t=pi) 开始绕一圈；width_m 是左右总宽（标准曲线水平跨度 32）。
static uint8_t Shape_Heart(float width_m, float *x, float *y)
{
    const float scale = width_m / 32.0f;
    uint8_t i;

    for (i = 0U; i <= SHAPE_HEART_SEGMENTS; i++)
    {
        float t = SHAPE_PI + (2.0f * SHAPE_PI) * (float)i /
                                (float)SHAPE_HEART_SEGMENTS;
        float st = sinf(t);
        float x_std = 16.0f * st * st * st;
        float y_std = 13.0f * cosf(t) - 5.0f * cosf(2.0f * t) -
                      2.0f * cosf(3.0f * t) - cosf(4.0f * t);

        x[i] = (y_std + 17.0f) * scale;
        y[i] = x_std * scale;
    }
    x[0] = 0.0f;
    y[0] = 0.0f;
    x[SHAPE_HEART_SEGMENTS] = 0.0f;
    y[SHAPE_HEART_SEGMENTS] = 0.0f;
    return (uint8_t)(SHAPE_HEART_SEGMENTS + 1U);
}

uint8_t Board_Shape_Build(Board_Shape_t shape, float size_a_m, float size_b_m,
                          float *x_m, float *y_m, uint8_t capacity)
{
    uint8_t count;

    if ((x_m == NULL) || (y_m == NULL) || !isfinite(size_a_m) ||
        !isfinite(size_b_m) || (size_a_m <= 0.0f))
    {
        return 0U;
    }
    switch (shape)
    {
        case BOARD_SHAPE_SQUARE:
            if (capacity < 5U)
            {
                return 0U;
            }
            count = Shape_Rect(size_a_m, size_a_m, x_m, y_m);
            break;
        case BOARD_SHAPE_RECT:
            if ((size_b_m <= 0.0f) || (capacity < 5U))
            {
                return 0U;
            }
            count = Shape_Rect(size_a_m, size_b_m, x_m, y_m);
            break;
        case BOARD_SHAPE_STAR:
            if (capacity < 6U)
            {
                return 0U;
            }
            count = Shape_Star(size_a_m, x_m, y_m);
            break;
        case BOARD_SHAPE_HEART:
            if (capacity < (SHAPE_HEART_SEGMENTS + 1U))
            {
                return 0U;
            }
            count = Shape_Heart(size_a_m, x_m, y_m);
            break;
        default:
            count = 0U;
            break;
    }
    return count;
}
