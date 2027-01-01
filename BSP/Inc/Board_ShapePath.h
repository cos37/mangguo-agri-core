#ifndef BOARD_SHAPE_PATH_H
#define BOARD_SHAPE_PATH_H

#include <stdint.h>

// 形状路径生成（纯 C，无 HAL/RTOS）：坐标 x=车体当前前方、y=车体当前左方，单位 m。
// 每条路径从 (0,0) 开始，并以 (0,0) 结束；点与点之间用直线段连接。
// 这些点相对测试起点/当前 yaw 的局部坐标系，由 Board_ControlTest 转成世界系后逐段执行。
#define BOARD_SHAPE_MAX_POINTS 33U

typedef enum
{
    BOARD_SHAPE_SQUARE = 0,   // 方波（control test）：x/y 各边长相等
    BOARD_SHAPE_RECT,         // 矩形：size_a=宽(x)，size_b=高(y)
    BOARD_SHAPE_STAR,         // 五角星（一笔画五芒星）：size_a=外接圆直径
    BOARD_SHAPE_HEART         // 心形折线：size_a=宽(y 方向)，约 24 段
} Board_Shape_t;

// 生成点位；返回写入点数（含起点和终点），0 表示形状/参数/容量非法。
// 矩形/方波返回 5 点（4 段），五角星返回 6 点（5 段），心形返回 25 点（24 段）。
uint8_t Board_Shape_Build(Board_Shape_t shape, float size_a_m, float size_b_m,
                          float *x_m, float *y_m, uint8_t capacity);

#endif /* BOARD_SHAPE_PATH_H */
