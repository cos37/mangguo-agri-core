// Host geometry checks for Board_ShapePath (no HAL/RTOS needed).
#include "Board_ShapePath.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static float x[BOARD_SHAPE_MAX_POINTS];
static float y[BOARD_SHAPE_MAX_POINTS];

static float seg_len(uint8_t i)
{
    return hypotf(x[i + 1U] - x[i], y[i + 1U] - y[i]);
}

static void check_closed(uint8_t n)
{
    assert(n >= 2U);
    assert(fabsf(x[0]) < 1e-5f && fabsf(y[0]) < 1e-5f);
    assert(fabsf(x[n - 1U]) < 1e-5f && fabsf(y[n - 1U]) < 1e-5f);
}

int main(void)
{
    uint8_t n;
    uint8_t i;
    float min_x;
    float max_x;
    float min_y;
    float max_y;
    float first_seg;

    // 矩形：0,0 -> 宽,0 -> 宽,高 -> 0,高 -> 0,0。
    n = Board_Shape_Build(BOARD_SHAPE_RECT, 1.0f, 0.6f, x, y, BOARD_SHAPE_MAX_POINTS);
    assert(n == 5U);
    check_closed(n);
    assert(fabsf(x[1] - 1.0f) < 1e-6f && fabsf(y[1]) < 1e-6f);
    assert(fabsf(x[2] - 1.0f) < 1e-6f && fabsf(y[2] - 0.6f) < 1e-6f);
    assert(fabsf(x[3]) < 1e-6f && fabsf(y[3] - 0.6f) < 1e-6f);

    // 方波走同一矩形生成器（宽=高，size_b 被忽略）。
    n = Board_Shape_Build(BOARD_SHAPE_SQUARE, 0.5f, 0.0f, x, y, BOARD_SHAPE_MAX_POINTS);
    assert(n == 5U);
    check_closed(n);
    assert(fabsf(x[2] - 0.5f) < 1e-6f && fabsf(y[2] - 0.5f) < 1e-6f);

    // 五角星：5 段等长、闭合、全部在当前前方（x>=0），段长=2R*sin72°。
    n = Board_Shape_Build(BOARD_SHAPE_STAR, 0.8f, 0.0f, x, y, BOARD_SHAPE_MAX_POINTS);
    assert(n == 6U);
    check_closed(n);
    first_seg = seg_len(0U);
    assert(fabsf(first_seg - (0.8f * sinf(1.2566370614f))) < 2e-3f);
    for (i = 1U; i < 5U; i++)
    {
        assert(fabsf(seg_len(i) - first_seg) < 2e-4f);
    }
    min_x = max_x = x[0];
    for (i = 1U; i < n; i++)
    {
        if (x[i] < min_x) min_x = x[i];
        if (x[i] > max_x) max_x = x[i];
    }
    assert(min_x > -1e-5f);          // 起点的星形在前方展开
    assert(max_x < 0.8f);            // 直径 0.8m 的星不会超出外接圆

    // 心形：25 点闭合、左右关于 y 对称、宽=0.8m、前方展开且不越界。
    n = Board_Shape_Build(BOARD_SHAPE_HEART, 0.8f, 0.0f, x, y, BOARD_SHAPE_MAX_POINTS);
    assert(n == 25U);
    check_closed(n);
    min_x = max_x = x[0];
    min_y = max_y = y[0];
    for (i = 1U; i < n; i++)
    {
        if (x[i] < min_x) min_x = x[i];
        if (x[i] > max_x) max_x = x[i];
        if (y[i] < min_y) min_y = y[i];
        if (y[i] > max_y) max_y = y[i];
    }
    assert(min_x > -1e-5f);
    assert(max_x > 0.68f && max_x < 0.78f);
    assert(fabsf((max_y - min_y) - 0.8f) < 5e-3f);
    assert(fabsf(max_y + min_y) < 5e-3f);

    // 心形参数方程：下尖/顶部尖点导数为 0，t=pi/2 处的切线/位置与公式一致。
    {
        float px;
        float py;
        float dx;
        float dy;

        assert(Board_Shape_HeartAt(0.8f, 3.14159265f, &px, &py, &dx, &dy) == 1U);
        assert(fabsf(px) < 1e-5f && fabsf(py) < 1e-5f);
        assert(fabsf(dx) < 1e-5f && fabsf(dy) < 1e-5f);
        assert(Board_Shape_HeartAt(0.8f, 1.57079633f, &px, &py, &dx, &dy) == 1U);
        assert(fabsf(px - 0.525f) < 1e-4f);
        assert(fabsf(py - 0.4f) < 1e-4f);
        assert(fabsf(dx + 0.475f) < 1e-4f);
        assert(fabsf(dy) < 1e-5f);
        assert(Board_Shape_HeartAt(0.8f, 9.42477796f, &px, &py, &dx, &dy) == 1U);
        assert(fabsf(px) < 1e-4f && fabsf(py) < 1e-4f);
        assert(Board_Shape_HeartAt(0.0f, 3.14159265f, &px, &py, &dx, &dy) == 0U);
    }

    // 容量/参数检查。
    assert(Board_Shape_Build(BOARD_SHAPE_HEART, 0.8f, 0.0f, x, y, 24U) == 0U);
    assert(Board_Shape_Build(BOARD_SHAPE_STAR, 0.8f, 0.0f, x, y, 5U) == 0U);
    assert(Board_Shape_Build(BOARD_SHAPE_RECT, 0.0f, 0.6f, x, y, 33U) == 0U);
    assert(Board_Shape_Build(BOARD_SHAPE_RECT, 1.0f, 0.0f, x, y, 33U) == 0U);
    assert(Board_Shape_Build((Board_Shape_t)99, 1.0f, 0.6f, x, y, 33U) == 0U);

    printf("shape path: PASS\n");
    return 0;
}
