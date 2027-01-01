#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#include "main.h"

// ---------------------------------------------------------------------------
// HS096T01H13: 0.96" 80x160 ST7735, 16-bit RGB565, 4-wire SPI on SPI1.
// Pins come from CubeMX (main.h) so changing them in the .ioc updates the build:
//   SCK=PA5, MOSI=PA7, CS=PA4, DC=PC4, RST=PC5, BL=PA6
// Note: on the new core board DC (PC4), RST (PC5) and backlight (PA6, low-side
// MOSFET gate to LEDK, high = on) are independent. The old board shared DC and
// backlight on PD3; that caveat no longer applies. PA6 is no longer SPI1 MISO.
// ---------------------------------------------------------------------------
// Display rotation:
//   0 = portrait  80x160  (MADCTL 0xC8, original)
//   1 = landscape 160x80  (90 deg,  MADCTL 0x68)  -- appeared upside down on the board
//   2 = portrait  80x160  (180 deg, MADCTL 0x08)
//   3 = landscape 160x80  (270 deg, MADCTL 0xA8)  <-- current (1 rotated by 180 deg)
// If the landscape image appears upside down, switch between 1 and 3.
#define BOARD_LCD_ROTATION      3

#if (BOARD_LCD_ROTATION == 0) || (BOARD_LCD_ROTATION == 2)
#define BOARD_LCD_WIDTH         80U
#define BOARD_LCD_HEIGHT        160U
// 80x160 ST7735 panels have a 132x162 controller GRAM; these offsets centre it.
#define BOARD_LCD_X_OFFSET      26U
#define BOARD_LCD_Y_OFFSET      1U
#if BOARD_LCD_ROTATION == 0
#define BOARD_LCD_MADCTL        0xC8U   // portrait, MY|MX|RGB
#else
#define BOARD_LCD_MADCTL        0x08U   // portrait 180deg, RGB
#endif
#else
#define BOARD_LCD_WIDTH         160U
#define BOARD_LCD_HEIGHT        80U
// In landscape (MV=1) the GRAM offsets swap: X=1 (row offset), Y=26 (column offset).
#define BOARD_LCD_X_OFFSET      1U
#define BOARD_LCD_Y_OFFSET      23U   // 26 - 3: shift the image up 3 px (user correction)
#if BOARD_LCD_ROTATION == 1
#define BOARD_LCD_MADCTL        0x68U   // landscape 90deg, MX|MV|RGB
#else
#define BOARD_LCD_MADCTL        0xA8U   // landscape 270deg, MY|MV|RGB
#endif
#endif
// 0x20 = INVOFF, 0x21 = INVON. On this panel 0x21 made white show as black
// (verified with lcdtest fill white), so keep inversion off.
#define BOARD_LCD_INVERSION     0x20U

// Fat-fish logo placement: 0=left 80x80 half (default), 1=right 80x80 half,
// 2=both. The rest of the screen is black. The right half of this panel shows
// a hardware "pulled" distortion, so the logo is kept on the healthy left half.
// Use the `logo left|right|both` shell command to redraw without reflashing.
#define BOARD_LOGO_SIDE         0

// SD card detect on PA15 (pulled up): card present pulls the pin low.
#define BOARD_SD_CD_ACTIVE_LOW  1

#define BOARD_LCD_SPI_TIMEOUT_MS 100U

// ---------------------------------------------------------------------------
// 底盘 / 里程计 / EKF（2026-12-27 用户提供）
// 麦轮 X 型：左前/右后 A 型，右前/左后 B 型；电机正转 = 轮子向前。
// 车宽/车长按轮心距理解；若实际是外廓尺寸，需要改成轮心距再标定。
// ---------------------------------------------------------------------------
#define BOARD_MOTOR_ID_FL       1U
#define BOARD_MOTOR_ID_FR       2U
#define BOARD_MOTOR_ID_RR       4U   // 2026-12-30 用户确认：4 号电机装在右后
#define BOARD_MOTOR_ID_RL       3U   // 2026-12-30 用户确认：3 号电机装在左后
// 2026-12-30 双 CAN 拓扑（3/4 号电机对调后，按轮位即左/右分）：
//   CAN1 = 左前 FL(ID1) + 左后 RL(ID3)，接底板 CN3（PD0/PD1）；
//   CAN2 = 右前 FR(ID2) + 右后 RR(ID4)，接底板 CN4（PB12/PB13）。
// 每条总线独立 1Mbps、两端各 120Ω；两侧的电机电源/地仍按星形单点共地。
// 若以后改变接线/轮位，只改 ID/CAN 宏；Board_Motor_CanForId() 会据此选 hcan1/hcan2。
#define BOARD_MOTOR_CAN_FL      1U
#define BOARD_MOTOR_CAN_FR      2U
#define BOARD_MOTOR_CAN_RR      2U
#define BOARD_MOTOR_CAN_RL      1U
// 2026-12-30 用户实测更新：车体宽 21.5 cm、长 12.15 cm（按轮心距/轴距使用）。
#define BOARD_TRACK_WIDTH_M     0.215f     // 左右轮心距：21.5 cm
#define BOARD_WHEELBASE_M       0.1215f    // 前后轮心距：12.15 cm
#define BOARD_WHEEL_DIAMETER_M  0.077f     // 麦轮直径：7.7 cm
#define BOARD_WHEEL_RADIUS_M    (0.5f * BOARD_WHEEL_DIAMETER_M)
#define BOARD_GEAR_RATIO        5.18f      // 电机:轮 = 5.18:1
// 2027-01-01：0.91 来自快加速轮滑时的 0.94/0.96m 反算；缓启动后打滑减少，0.91 会继续让车多走
// （1.18m 那次）。先恢复 1.0 用 extrap 版实测实际 1.04m（EKF 0.998m），按 actual/EKF 重标为 1.04。
#define BOARD_ODOM_SCALE        1.04f
// 2027-01-02: 反向单测 1m 实际 95cm，EKF/odom 认为 1.00m -> 倒车 odom 多计约 5%。
// 仅倒车（body_vx < -0.02m/s）时把 odom 增量再乘 0.99/1.04，前进仍用 1.04。
#define BOARD_ODOM_SCALE_REV    0.99f
#define BOARD_ENCODER_COUNTS_PER_REV 65536.0f // Emm42 实时位置：65536/电机圈
// 方向标定：若单轮正转方向相反，把对应 sign 改 -1；HWT101 装反同理。
// 2026-12-27 实车测试：右侧两轮（FR=ID2、RR=ID3）电机正转方向与左侧相反，
// 实测所有轮 +80rpm 时车体原地逆时针转；将右侧命令取反后前进 yaw 基本不变。
// 因此 FR/RR 的轮端符号取 -1（EKF/里程计按此把电机轴量换成轮子向前）。
#define BOARD_WHEEL_SIGN_FL     1.0f
#define BOARD_WHEEL_SIGN_FR     -1.0f
#define BOARD_WHEEL_SIGN_RR     -1.0f
#define BOARD_WHEEL_SIGN_RL     1.0f
// 2026-12-27 晚实车标定：raw 四轮 +40 时 HWT101 yaw 增大（+16°），但该轮向组合
// 物理上是左前/右后反向（车体顺时针），而 LQR 要的是 CCW 为正。若不取反，
// 正 yaw 误差 → 负 omega 指令 → raw 四轮 + → yaw 继续增大，航向正反馈发散
// （50Hz 0.1m 实测 yaw -82° 跑到 +111°）。因此 IMU yaw/omega 符号取 -1。
#define BOARD_IMU_YAW_SIGN      -1.0f
#define BOARD_IMU_OMEGA_SIGN    -1.0f
// 0 = 上电不自动查询电机，接好电机后 Shell `ekf start`；1 = 上电自动运行。
// 实测无电机时自动运行会因 CAN 无应答/错误被动让 ekf 任务占约 60% CPU，先默认 0。
#define BOARD_EKF_AUTO_START    0U

// LC307 光流计（USART6 / CN9）2026-12-30 用户实测离地高度 6.164 cm。
// 光流原始值 flow_x/y 换算：rad/s = raw/200；m = rad/s * height * timespan(s)。
// 2026-12-31 手持光流计标定（模块拿在手里，前进 30cm / 右移 19cm）：
//   - 前进：sum_x=+136,  sum_y=+12679 → forward = +flow_y；
//   - 右移：sum_x=-4310, sum_y=+284   → right = -flow_x，left = +flow_x；
//   - 两个方向基本正交，手持时没有 28.5° 安装角；
//   - 高度未同步测量，故 magnitude 不用于高度/scale；scale 暂保留手动推车得到的 2.0；
//   - 若模块装回车上时与手持朝向不同，需要再按车上方向修正 sign/rotation。
// 2026-12-31 抬高光流后 odom-only 30cm 标定：
//   odom=294mm；flow sum_y=19518, sum_x=2471（方向角约 +7.2°）。
//   按手册 raw/10000*height，等效高度约 15cm 时 flow 位移≈294mm，scale≈1.0。
//   （若实际量得 10cm，则 height=0.10、scale=1.5；两者乘积等效。）
#define BOARD_FLOW_HEIGHT_M     0.150f
#define BOARD_FLOW_FORWARD_SIGN 1.0f
#define BOARD_FLOW_LEFT_SIGN    1.0f
#define BOARD_FLOW_SCALE        1.0f
#define BOARD_FLOW_ROT_DEG       7.2f
// 重新启用 flow 融合，跑 50cm 验证 EKF 是否跟随 odom。
// 2026-12-31 22:xx 诊断：1m/s 实测 1.25m，odom 1.241m、EKF 1.007m，flow 高速欠计约 20%；
// 先临时关闭 flow 融合验证控制/yaw 与 odom 位置，flow 高速标定后再恢复。
#define BOARD_FLOW_FUSION        0U
// 光流帧年龄超过此值不作为位置观测（光流 50Hz；80ms 约 4 帧）。
#define BOARD_FLOW_MAX_AGE_MS   80U

#endif /* BOARD_CONFIG_H */
