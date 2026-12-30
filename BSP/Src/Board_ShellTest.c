// LetterShell 测试指令：Emm42 电机、CAN1/CAN2 总线、HWT101 解析器、传感器/电机 bench。
// 这些命令只用于台架调试，不参与控制逻辑；正式业务请直接调用驱动库 API。
#include "Board_Shell.h"
#include "Board_Can.h"
#include "Board_Config.h"
#include "Board_Flow.h"
#include "Board_Imu.h"
#include "Board_Localization.h"
#include "Board_Motor.h"
#include "shell.h"
#include "main.h"
#include "can.h"
#include "emm42_motor.h"
#include "hwt101.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdlib.h>
#include <string.h>

#define SHELL_MOTOR_DEFAULT_RPM 600U
#define SHELL_MOTOR_DEFAULT_ACC 10U
#define SHELL_MOTOR_QUERY_WAIT_MS 50U

static hwt101_t s_imu;

// 解析十进制/十六进制整数；base=0 时支持 0x 前缀。
static int Shell_ParseLong(const char *text, long *value)
{
    char *end = NULL;
    long parsed;

    if ((text == NULL) || (*text == '\0') || (value == NULL))
    {
        return -1;
    }
    parsed = strtol(text, &end, 0);
    if ((end == NULL) || (*end != '\0'))
    {
        return -1;
    }
    *value = parsed;
    return 0;
}

static int Shell_ParseHexByte(const char *text, uint8_t *value)
{
    char *end = NULL;
    unsigned long parsed;

    if ((text == NULL) || (*text == '\0') || (value == NULL))
    {
        return -1;
    }
    parsed = strtoul(text, &end, 16);
    if ((end == NULL) || (*end != '\0') || (parsed > 0xFFUL))
    {
        return -1;
    }
    *value = (uint8_t)parsed;
    return 0;
}

static emm42_motor_t *Shell_MotorFind(long id)
{
    if ((id <= 0) || (id > 255))
    {
        return NULL;
    }
    return Board_Motor_Find((uint8_t)id);
}

static void Shell_MotorUsage(Shell *shell)
{
    shellPrint(shell,
               "motor init <id> | list | status <id>\r\n"
               "motor enable <id> <0|1> | speed <id> <rpm> [acc]\r\n"
               "motor pos <id> <pulses> [abs|rel] [rpm] [acc]\r\n"
               "motor stop <id> | clear <id> | zero <id> [save]\r\n"
               "motor home <id> <0-3> | aborthome <id> | cal <id>\r\n"
               "motor release <id> | query <id> | raw <id> <hex...>\r\n");
}

static void Shell_MotorPrintSnapshot(Shell *shell, long id)
{
    emm42_motor_t *motor = Shell_MotorFind(id);
    emm42_motor_snapshot_t snap;

    if (motor == NULL)
    {
        return;
    }
    emm42_motor_get_snapshot(motor, &snap);
    shellPrint(shell, "id=%ld en=%u pos=%ld speed=%ld\r\n", id,
               (unsigned)snap.is_enabled, (long)snap.real_position,
               (long)snap.real_speed);
    shellPrint(shell, "status=0x%02X homing=0x%02X err=%ld\r\n",
               (unsigned)snap.status, (unsigned)snap.homing_status,
               (long)snap.position_error);
    shellPrint(shell, "volt=%umV curr=%umA enc=%u ver=%02X/%02X\r\n",
               (unsigned)snap.bus_voltage_mv, (unsigned)snap.phase_current_ma,
               (unsigned)snap.encoder, (unsigned)snap.fw_version,
               (unsigned)snap.hw_version);
    shellPrint(shell, "txerr=%lu rxerr=%lu drop=%lu ack=%02X/%02X\r\n",
               (unsigned long)snap.tx_error_count,
               (unsigned long)snap.rx_error_count,
               (unsigned long)snap.rx_drop_count,
               (unsigned)snap.last_cmd, (unsigned)snap.last_cmd_status);
}

static int Shell_MotorInit(Shell *shell, long id)
{
    uint8_t bus;

    if ((id <= 0) || (id > 255))
    {
        shellPrint(shell, "motor init: id must be 1..255\r\n");
        return -1;
    }
    if (Shell_MotorFind(id) != NULL)
    {
        shellPrint(shell, "motor init: id=%ld already registered\r\n", id);
        return 0;
    }
    bus = Board_Motor_CanForId((uint8_t)id);
    if (bus == 0U)
    {
        shellPrint(shell, "motor init: id=%ld not in FL1/FR2/RR3/RL4 map\r\n", id);
        return -1;
    }
    if (Board_Can_IsStarted(bus) == 0U)
    {
        shellPrint(shell, "motor init: CAN%u not started\r\n", (unsigned)bus);
        return -1;
    }
    if (Board_Motor_Register((uint8_t)id) != 0)
    {
        shellPrint(shell, "motor init: no free slot (%u) or driver register failed\r\n",
                   (unsigned)BOARD_MOTOR_COUNT);
        return -1;
    }
    shellPrint(shell, "motor id=%ld registered on CAN%u\r\n", id, (unsigned)bus);
    return 0;
}

static int Shell_MotorList(Shell *shell)
{
    uint32_t id;
    unsigned count = 0U;

    for (id = 1U; id <= 255U; id++)
    {
        emm42_motor_t *motor = Board_Motor_Find((uint8_t)id);
        if (motor != NULL)
        {
            shellPrint(shell, "id=%u en=%u pos=%ld\r\n", (unsigned)motor->id,
                       (unsigned)motor->is_enabled,
                       (long)motor->real_position);
            count++;
        }
    }
    if (count == 0U)
    {
        shellPrint(shell, "no motor registered; use: motor init <id>\r\n");
    }
    return 0;
}

static int Shell_MotorSaveStatus(Shell *shell, const char *what, int result)
{
    if (result != 0)
    {
        shellPrint(shell, "%s: send failed\r\n", what);
    }
    return result;
}

static int Shell_CmdMotor(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();
    emm42_motor_t *motor;
    long id;
    long value;
    long mode;
    const char *verb;

    if (argc < 2)
    {
        Shell_MotorUsage(shell);
        return -1;
    }
    verb = argv[1];

    if (strcmp(verb, "list") == 0)
    {
        return Shell_MotorList(shell);
    }
    if (strcmp(verb, "init") == 0)
    {
        if ((argc < 3) || (Shell_ParseLong(argv[2], &id) != 0))
        {
            shellPrint(shell, "usage: motor init <id>\r\n");
            return -1;
        }
        return Shell_MotorInit(shell, id);
    }

    if (argc < 3)
    {
        Shell_MotorUsage(shell);
        return -1;
    }
    if (Shell_ParseLong(argv[2], &id) != 0)
    {
        shellPrint(shell, "motor: bad id '%s'\r\n", argv[2]);
        return -1;
    }
    motor = Shell_MotorFind(id);
    if (motor == NULL)
    {
        shellPrint(shell, "motor: id=%ld not registered\r\n", id);
        return -1;
    }

    if (strcmp(verb, "status") == 0)
    {
        Shell_MotorPrintSnapshot(shell, id);
        return 0;
    }
    if (strcmp(verb, "enable") == 0)
    {
        if ((argc < 4) || (Shell_ParseLong(argv[3], &value) != 0))
        {
            shellPrint(shell, "usage: motor enable <id> <0|1>\r\n");
            return -1;
        }
        return Shell_MotorSaveStatus(shell, "enable",
                                     emm42_motor_set_enable(motor, (uint8_t)(value != 0)));
    }
    if (strcmp(verb, "speed") == 0)
    {
        long acc = SHELL_MOTOR_DEFAULT_ACC;
        uint8_t dir;
        uint8_t sync = EMM42_SYNC_DISABLE;

        if ((argc < 4) || (Shell_ParseLong(argv[3], &value) != 0))
        {
            shellPrint(shell, "usage: motor speed <id> <rpm> [acc] [sync]\r\n");
            return -1;
        }
        if ((argc >= 5) && (Shell_ParseLong(argv[4], &acc) != 0))
        {
            shellPrint(shell, "motor speed: bad acc\r\n");
            return -1;
        }
        if ((argc >= 6) && (strcmp(argv[5], "sync") == 0))
        {
            sync = EMM42_SYNC_ENABLE;
        }
        dir = (value < 0) ? EMM42_DIR_CCW : EMM42_DIR_CW;
        if (value < 0)
        {
            value = -value;
        }
        if ((value > 65535) || (acc < 0) || (acc > 255))
        {
            shellPrint(shell, "motor speed: rpm 0..65535, acc 0..255\r\n");
            return -1;
        }
        return Shell_MotorSaveStatus(shell, "speed",
                                     emm42_motor_set_speed(motor, dir,
                                                           (uint16_t)value,
                                                           (uint8_t)acc,
                                                           sync));
    }
    if (strcmp(verb, "pos") == 0)
    {
        long pulses;
        long rpm = (long)SHELL_MOTOR_DEFAULT_RPM;
        long acc = SHELL_MOTOR_DEFAULT_ACC;
        uint8_t pos_mode = EMM42_POS_RELATIVE;
        uint8_t dir;

        if ((argc < 4) || (Shell_ParseLong(argv[3], &pulses) != 0))
        {
            shellPrint(shell, "usage: motor pos <id> <pulses> [abs|rel] [rpm] [acc]\r\n");
            return -1;
        }
        if ((argc >= 5) && (strcmp(argv[4], "abs") == 0))
        {
            pos_mode = EMM42_POS_ABSOLUTE;
        }
        else if ((argc >= 5) && (strcmp(argv[4], "rel") != 0))
        {
            shellPrint(shell, "motor pos: mode must be abs or rel\r\n");
            return -1;
        }
        if ((argc >= 6) && (Shell_ParseLong(argv[5], &rpm) != 0))
        {
            shellPrint(shell, "motor pos: bad rpm\r\n");
            return -1;
        }
        if ((argc >= 7) && (Shell_ParseLong(argv[6], &acc) != 0))
        {
            shellPrint(shell, "motor pos: bad acc\r\n");
            return -1;
        }
        dir = (pulses < 0) ? EMM42_DIR_CCW : EMM42_DIR_CW;
        if (pulses < 0)
        {
            pulses = -pulses;
        }
        if ((rpm <= 0) || (rpm > 65535) || (acc < 0) || (acc > 255))
        {
            shellPrint(shell, "motor pos: rpm 1..65535, acc 0..255\r\n");
            return -1;
        }
        return Shell_MotorSaveStatus(shell, "pos",
                                     emm42_motor_set_position(motor, dir,
                                                              (uint16_t)rpm,
                                                              (uint8_t)acc,
                                                              (uint32_t)pulses,
                                                              pos_mode,
                                                              EMM42_SYNC_DISABLE));
    }
    if (strcmp(verb, "stop") == 0)
    {
        return Shell_MotorSaveStatus(shell, "stop",
                                     emm42_motor_stop(motor));
    }
    if (strcmp(verb, "clear") == 0)
    {
        return Shell_MotorSaveStatus(shell, "clear",
                                     emm42_motor_clear_position(motor));
    }
    if (strcmp(verb, "zero") == 0)
    {
        uint8_t save = 0U;

        if ((argc >= 4) && (Shell_ParseLong(argv[3], &value) == 0) && (value != 0))
        {
            save = 1U;
        }
        return Shell_MotorSaveStatus(shell, "zero",
                                     emm42_motor_set_zero_point(motor, save));
    }
    if (strcmp(verb, "home") == 0)
    {
        if ((argc < 4) || (Shell_ParseLong(argv[3], &mode) != 0) ||
            (mode < 0) || (mode > 3))
        {
            shellPrint(shell, "usage: motor home <id> <0-3>\r\n");
            return -1;
        }
        return Shell_MotorSaveStatus(shell, "home",
                                     emm42_motor_trigger_homing(motor,
                                                                (uint8_t)mode,
                                                                EMM42_SYNC_DISABLE));
    }
    if (strcmp(verb, "aborthome") == 0)
    {
        return Shell_MotorSaveStatus(shell, "aborthome",
                                     emm42_motor_stop_homing(motor));
    }
    if (strcmp(verb, "cal") == 0)
    {
        return Shell_MotorSaveStatus(shell, "cal",
                                     emm42_motor_encoder_calibrate(motor));
    }
    if (strcmp(verb, "release") == 0)
    {
        return Shell_MotorSaveStatus(shell, "release",
                                     emm42_motor_release_stall_protection(motor));
    }
    if (strcmp(verb, "query") == 0)
    {
        int result = 0;

        result |= emm42_motor_query_position(motor);
        result |= emm42_motor_query_speed(motor);
        result |= emm42_motor_query_status(motor);
        result |= emm42_motor_query_homing_status(motor);
        result |= emm42_motor_query_voltage(motor);
        result |= emm42_motor_query_current(motor);
        result |= emm42_motor_query_encoder(motor);
        result |= emm42_motor_query_version(motor);
        if (result != 0)
        {
            shellPrint(shell, "query: one or more sends failed\r\n");
        }
        // 让 CAN RX 任务有时间收完回传再打印；shell 任务优先级更高，
        // 这里主动让出 CPU。
        vTaskDelay(pdMS_TO_TICKS(SHELL_MOTOR_QUERY_WAIT_MS));
        Shell_MotorPrintSnapshot(shell, id);
        return result;
    }
    if (strcmp(verb, "raw") == 0)
    {
        uint8_t command[16];
        uint8_t length = 0U;
        int i;

        if (argc < 4)
        {
            shellPrint(shell, "usage: motor raw <id> <hex...> (include checksum)\r\n");
            return -1;
        }
        for (i = 3; (i < argc) && (length < sizeof(command)); i++)
        {
            if (Shell_ParseHexByte(argv[i], &command[length]) != 0)
            {
                shellPrint(shell, "motor raw: bad hex '%s'\r\n", argv[i]);
                return -1;
            }
            length++;
        }
        return Shell_MotorSaveStatus(shell, "raw",
                                     emm42_motor_send_raw(motor, (uint8_t)id,
                                                          command, length));
    }

    Shell_MotorUsage(shell);
    return -1;
}

static int Shell_CmdCan(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();
    CAN_HandleTypeDef *cans[2] = {&hcan1, &hcan2};
    uint32_t i;
    uint32_t esr;
    emm42_tx_stats_t tx_stats;

    (void)argc;
    (void)argv;
    for (i = 0U; i < 2U; i++)
    {
        uint8_t bus = (uint8_t)(i + 1U);

        if (Board_Can_IsStarted(bus) == 0U)
        {
            esr = cans[i]->Instance->ESR;
            shellPrint(shell,
                       "CAN%u: not started (start_rc=%d state=%u err=0x%08lX ESR=0x%08lX)\r\n",
                       (unsigned)bus, Board_Can_StartResult(bus),
                       (unsigned)cans[i]->State,
                       (unsigned long)cans[i]->ErrorCode,
                       (unsigned long)esr);
            continue;
        }
        esr = cans[i]->Instance->ESR;
        shellPrint(shell, "CAN%u started, ESR=0x%08lX\r\n", (unsigned)bus,
                   (unsigned long)esr);
        shellPrint(shell, "CAN%u TEC=%lu REC=%lu LEC=%lu BOFF=%lu\r\n",
                   (unsigned)bus,
                   (unsigned long)((esr >> 16) & 0xFFU),
                   (unsigned long)((esr >> 24) & 0xFFU),
                   (unsigned long)((esr >> 4) & 0x07U),
                   (unsigned long)((esr >> 2) & 0x01U));
    }
    emm42_motor_get_tx_stats(&tx_stats);
    shellPrint(shell,
               "TXQ: used=%u high=%u full=%lu add_fail=%lu isr=%lu pump=%lu\r\n",
               (unsigned)tx_stats.used, (unsigned)tx_stats.high_water,
               (unsigned long)tx_stats.queue_full,
               (unsigned long)tx_stats.add_fail,
               (unsigned long)tx_stats.isr_calls,
               (unsigned long)tx_stats.pump_calls);
    return 0;
}

// newlib-nano 默认不带浮点 printf（未链接 -u _printf_float），
// 这里把角度/角速度放大 1000 倍后用整数打印。
static void Shell_ImuPrintMilli(Shell *shell, const char *label, float value)
{
    int32_t milli = (int32_t)(value * 1000.0f);
    int32_t magnitude = (milli < 0) ? -milli : milli;

    shellPrint(shell, "%s=%s%ld.%03ld\r\n", label, (milli < 0) ? "-" : "",
               (long)(magnitude / 1000), (long)(magnitude % 1000));
}

static void Shell_ImuPrint(Shell *shell)
{
    Shell_ImuPrintMilli(shell, "yaw(deg)", hwt101_get_yaw_deg(&s_imu));
    Shell_ImuPrintMilli(shell, "omega(dps)", hwt101_get_omega_dps(&s_imu));
    Shell_ImuPrintMilli(shell, "omega(rad/s)", hwt101_get_omega_rad_s(&s_imu));
    shellPrint(shell, "frames=%lu yaw=%lu omega=%lu csum_err=%lu\r\n",
               (unsigned long)s_imu.frame_count,
               (unsigned long)s_imu.yaw_count,
               (unsigned long)s_imu.omega_count,
               (unsigned long)s_imu.checksum_error_count);
}

static int Shell_ImuTest(Shell *shell)
{
    // +90 度，raw=0x4000；校验和 = 前 10 字节累加
    static const uint8_t angle_frame[11] =
        {0x55U, 0x53U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x40U, 0x00U, 0x00U, 0xE8U};
    // +1000 dps，raw=0x4000
    static const uint8_t omega_frame[11] =
        {0x55U, 0x52U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x40U, 0x00U, 0x00U, 0xE7U};

    hwt101_init(&s_imu);
    (void)hwt101_parse_bytes(&s_imu, angle_frame, sizeof(angle_frame));
    (void)hwt101_parse_bytes(&s_imu, omega_frame, sizeof(omega_frame));
    shellPrint(shell, "imu test: expect yaw=90 omega=1000\r\n");
    Shell_ImuPrint(shell);
    return 0;
}

static int Shell_HexNibble(char c)
{
    if ((c >= '0') && (c <= '9'))
    {
        return (int)(c - '0');
    }
    if ((c >= 'a') && (c <= 'f'))
    {
        return (int)(c - 'a') + 10;
    }
    if ((c >= 'A') && (c <= 'F'))
    {
        return (int)(c - 'A') + 10;
    }
    return -1;
}

static void Shell_ImuPrintLive(Shell *shell)
{
    Board_Imu_Snapshot_t snap;
    uint32_t age_ms;

    if (!Board_Imu_GetSnapshot(&snap))
    {
        shellPrint(shell, "imu: snapshot unavailable\r\n");
        return;
    }
    age_ms = (snap.last_frame_ms != 0U) ? (HAL_GetTick() - snap.last_frame_ms) : 0U;
    shellPrint(shell,
               "imu: ready=%u frames=%lu yaw=%lu omega=%lu csum_err=%lu age=%lums\r\n",
               (unsigned)snap.ready, (unsigned long)snap.frames,
               (unsigned long)snap.yaw_frames,
               (unsigned long)snap.omega_frames,
               (unsigned long)snap.checksum_errors,
               (unsigned long)age_ms);
    Shell_ImuPrintMilli(shell, "yaw(deg)", snap.yaw_deg);
    Shell_ImuPrintMilli(shell, "omega(dps)", snap.omega_dps);
    Shell_ImuPrintMilli(shell, "omega(rad/s)", snap.omega_rad_s);
}

static int Shell_ImuDecode(Shell *shell, int argc, char **argv)
{
    uint8_t frame[11];
    const char *hex;
    int i;

    // 22 个连续十六进制字符；LetterShell 最多 8 个参数，不能按空格拆 11 字节。
    if (argc < 3)
    {
        shellPrint(shell, "usage: imu decode <22 hex chars, no spaces>\r\n");
        return -1;
    }
    hex = argv[2];
    if (strlen(hex) != 22U)
    {
        shellPrint(shell, "imu decode: need exactly 22 hex chars\r\n");
        return -1;
    }
    for (i = 0; i < 11; i++)
    {
        int hi = Shell_HexNibble(hex[i * 2]);
        int lo = Shell_HexNibble(hex[i * 2 + 1]);
        if ((hi < 0) || (lo < 0))
        {
            shellPrint(shell, "imu decode: bad hex at byte %d\r\n", i);
            return -1;
        }
        frame[i] = (uint8_t)((hi << 4) | lo);
    }
    hwt101_init(&s_imu);
    (void)hwt101_parse_bytes(&s_imu, frame, sizeof(frame));
    Shell_ImuPrint(shell);
    return 0;
}

static int Shell_ImuLive(Shell *shell, int argc, char **argv)
{
    uint32_t duration_ms = 1000U;
    uint32_t start_ms;
    uint32_t last_frames = 0U;
    Board_Imu_Snapshot_t snap;

    if (argc > 2)
    {
        duration_ms = (uint32_t)strtoul(argv[2], NULL, 0);
        if (duration_ms < 100U)
        {
            duration_ms = 100U;
        }
        if (duration_ms > 10000U)
        {
            duration_ms = 10000U;
        }
    }
    start_ms = HAL_GetTick();
    if (!Board_Imu_GetSnapshot(&snap))
    {
        shellPrint(shell, "imu: snapshot unavailable\r\n");
        return -1;
    }
    last_frames = snap.frames;
    while ((HAL_GetTick() - start_ms) < duration_ms)
    {
        if (Board_Imu_GetSnapshot(&snap) && (snap.frames != last_frames))
        {
            last_frames = snap.frames;
            shellPrint(shell, "frame=%lu ", (unsigned long)snap.frames);
            shellPrint(shell, "yaw_mdeg=%ld omega_mdps=%ld\r\n",
                       (long)(snap.yaw_deg * 1000.0f),
                       (long)(snap.omega_dps * 1000.0f));
        }
        vTaskDelay(pdMS_TO_TICKS(10U));
    }
    Shell_ImuPrintLive(shell);
    return 0;
}

static int Shell_CmdImu(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();

    if (argc < 2)
    {
        shellPrint(shell,
                   "imu test | decode <22 hex> | status | live [ms] | init\r\n");
        return -1;
    }
    if (strcmp(argv[1], "test") == 0)
    {
        return Shell_ImuTest(shell);
    }
    if (strcmp(argv[1], "decode") == 0)
    {
        return Shell_ImuDecode(shell, argc, argv);
    }
    if (strcmp(argv[1], "status") == 0)
    {
        Shell_ImuPrintLive(shell);
        return 0;
    }
    if (strcmp(argv[1], "live") == 0)
    {
        return Shell_ImuLive(shell, argc, argv);
    }
    if (strcmp(argv[1], "init") == 0)
    {
        Board_Imu_RequestInit();
        shellPrint(shell, "imu: reinit requested\r\n");
        return 0;
    }
    shellPrint(shell, "imu test | decode <22 hex> | status | live [ms] | init\r\n");
    return -1;
}

static void Shell_BenchPrintFlow(Shell *shell, const Board_Flow_Snapshot_t *flow)
{
    int32_t wx_milli = (int32_t)(flow->data.flow_x_rad_s * 1000.0f);
    int32_t wy_milli = (int32_t)(flow->data.flow_y_rad_s * 1000.0f);
    int32_t wx_abs = (wx_milli < 0) ? -wx_milli : wx_milli;
    int32_t wy_abs = (wy_milli < 0) ? -wy_milli : wy_milli;

    shellPrint(shell,
               "flow: x=%d y=%d wx=%s%ld.%03ld wy=%s%ld.%03ld rad/s q=%u "
               "valid=%u t=%uus dist=%u ver=%u\r\n",
               (int)flow->data.flow_x, (int)flow->data.flow_y,
               (wx_milli < 0) ? "-" : "", (long)(wx_abs / 1000),
               (long)(wx_abs % 1000),
               (wy_milli < 0) ? "-" : "", (long)(wy_abs / 1000),
               (long)(wy_abs % 1000),
               (unsigned)flow->data.quality, (unsigned)flow->data.valid,
               (unsigned)flow->data.timespan_us,
               (unsigned)flow->data.ground_distance,
               (unsigned)flow->data.version);
}

static int Shell_BenchSensors(Shell *shell, int argc, char **argv)
{
    uint32_t duration_ms = 2000U;
    uint32_t t0;
    uint32_t t1;
    uint32_t elapsed;
    uint32_t df;
    uint32_t di;
    uint32_t flow_age_ms;
    uint32_t imu_age_ms;
    uint8_t flow_pass;
    uint8_t imu_pass;
    Board_Flow_Snapshot_t f0;
    Board_Flow_Snapshot_t f1;
    Board_Imu_Snapshot_t i0;
    Board_Imu_Snapshot_t i1;

    if (argc > 2)
    {
        duration_ms = (uint32_t)strtoul(argv[2], NULL, 0);
        if (duration_ms < 200U)
        {
            duration_ms = 200U;
        }
        if (duration_ms > 10000U)
        {
            duration_ms = 10000U;
        }
    }
    {
        uint32_t wait_start = HAL_GetTick();
        for (;;)
        {
            if (!Board_Flow_GetSnapshot(&f0) || !Board_Imu_GetSnapshot(&i0))
            {
                shellPrint(shell, "bench sensors: snapshot unavailable\r\n");
                return -1;
            }
            if ((f0.ready && i0.ready) ||
                ((HAL_GetTick() - wait_start) >= 6000U))
            {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(100U));
        }
    }
    shellPrint(shell, "bench sensors: window=%lums\r\n",
               (unsigned long)duration_ms);
    t0 = HAL_GetTick();
    vTaskDelay(pdMS_TO_TICKS(duration_ms));
    t1 = HAL_GetTick();
    elapsed = (t1 >= t0) ? (t1 - t0) : 1U;
    if (!Board_Flow_GetSnapshot(&f1) || !Board_Imu_GetSnapshot(&i1))
    {
        shellPrint(shell, "bench sensors: snapshot failed\r\n");
        return -1;
    }
    df = (f1.frames >= f0.frames) ? (f1.frames - f0.frames) : 0U;
    di = (i1.frames >= i0.frames) ? (i1.frames - i0.frames) : 0U;
    flow_age_ms = (f1.last_frame_ms != 0U) ?
        (HAL_GetTick() - f1.last_frame_ms) : 0U;
    imu_age_ms = (i1.last_frame_ms != 0U) ?
        (HAL_GetTick() - i1.last_frame_ms) : 0U;
    flow_pass = (f1.ready && f1.valid && (df > 0U)) ? 1U : 0U;
    imu_pass = (i1.ready && (di > 0U)) ? 1U : 0U;

    shellPrint(shell,
               "LC307: %s ready=%u valid=%u frames=%lu (+%lu, %luHz) "
               "csum_err=%lu fmt_err=%lu invalid=%lu config_try=%lu age=%lums\r\n",
               flow_pass ? "PASS" : "FAIL",
               (unsigned)f1.ready, (unsigned)f1.valid,
               (unsigned long)f1.frames, (unsigned long)df,
               (unsigned long)(((uint64_t)df * 1000U) / elapsed),
               (unsigned long)f1.checksum_errors,
               (unsigned long)f1.format_errors,
               (unsigned long)f1.invalid_frames,
               (unsigned long)f1.config_attempts,
               (unsigned long)flow_age_ms);
    if (f1.frames > 0U)
    {
        Shell_BenchPrintFlow(shell, &f1);
    }
    shellPrint(shell,
               "HWT101: %s ready=%u frames=%lu (+%lu, %luHz) yaw=%lu omega=%lu "
               "csum_err=%lu age=%lums\r\n",
               imu_pass ? "PASS" : "FAIL",
               (unsigned)i1.ready, (unsigned long)i1.frames,
               (unsigned long)di,
               (unsigned long)(((uint64_t)di * 1000U) / elapsed),
               (unsigned long)i1.yaw_frames,
               (unsigned long)i1.omega_frames,
               (unsigned long)i1.checksum_errors,
               (unsigned long)imu_age_ms);
    if (i1.frames > 0U)
    {
        Shell_ImuPrintMilli(shell, "imu yaw(deg)", i1.yaw_deg);
        Shell_ImuPrintMilli(shell, "imu omega(dps)", i1.omega_dps);
        Shell_ImuPrintMilli(shell, "imu omega(rad/s)", i1.omega_rad_s);
    }
    return 0;
}

static uint8_t Shell_BenchQueryMotor(Shell *shell, emm42_motor_t *motor, long id)
{
    emm42_motor_snapshot_t snap;
    int result = 0;

    result |= emm42_motor_query_position(motor);
    result |= emm42_motor_query_speed(motor);
    result |= emm42_motor_query_status(motor);
    result |= emm42_motor_query_homing_status(motor);
    result |= emm42_motor_query_voltage(motor);
    result |= emm42_motor_query_current(motor);
    result |= emm42_motor_query_encoder(motor);
    result |= emm42_motor_query_version(motor);
    if (result != 0)
    {
        shellPrint(shell, "bench motor: one or more queries failed to send\r\n");
    }
    vTaskDelay(pdMS_TO_TICKS(100U));
    Shell_MotorPrintSnapshot(shell, id);
    emm42_motor_get_snapshot(motor, &snap);
    return snap.ack_fresh;
}

static int Shell_BenchMotor(Shell *shell, int argc, char **argv)
{
    long id;
    long rpm = 60;
    long duration_ms = 1000;
    uint16_t speed_rpm;
    uint8_t dir;
    emm42_motor_t *motor;
    uint8_t ack_run;
    uint8_t ack_final;
    int rc = 0;

    if ((argc < 3) || (Shell_ParseLong(argv[2], &id) != 0) ||
        (id <= 0) || (id > 255))
    {
        shellPrint(shell, "usage: bench motor <id> [rpm] [ms]\r\n");
        return -1;
    }
    if ((argc > 3) && (Shell_ParseLong(argv[3], &rpm) != 0))
    {
        shellPrint(shell, "bench motor: bad rpm\r\n");
        return -1;
    }
    if ((argc > 4) && (Shell_ParseLong(argv[4], &duration_ms) != 0))
    {
        shellPrint(shell, "bench motor: bad duration\r\n");
        return -1;
    }
    if ((rpm == 0) || (rpm < -600) || (rpm > 600))
    {
        shellPrint(shell, "bench motor: rpm must be -600..-1 or 1..600\r\n");
        return -1;
    }
    if ((duration_ms < 200) || (duration_ms > 5000))
    {
        shellPrint(shell, "bench motor: duration 200..5000 ms\r\n");
        return -1;
    }
    motor = Shell_MotorFind(id);
    if (motor == NULL)
    {
        if (Shell_MotorInit(shell, id) != 0)
        {
            return -1;
        }
        motor = Shell_MotorFind(id);
        if (motor == NULL)
        {
            return -1;
        }
    }
    dir = (rpm < 0) ? EMM42_DIR_CCW : EMM42_DIR_CW;
    speed_rpm = (uint16_t)((rpm < 0) ? -rpm : rpm);
    shellPrint(shell,
               "bench motor: id=%ld rpm=%ld ms=%ld; enable -> speed -> query -> "
               "stop/disable\r\n",
               id, rpm, duration_ms);
    rc |= emm42_motor_set_enable(motor, 1U);
    rc |= emm42_motor_set_speed(motor, dir, speed_rpm, 10U,
                                EMM42_SYNC_DISABLE);
    if (rc != 0)
    {
        shellPrint(shell, "bench motor: enable/speed send failed\r\n");
    }
    vTaskDelay(pdMS_TO_TICKS((uint32_t)duration_ms));
    ack_run = Shell_BenchQueryMotor(shell, motor, id);
    (void)emm42_motor_stop(motor);
    (void)emm42_motor_set_enable(motor, 0U);
    vTaskDelay(pdMS_TO_TICKS(100U));
    shellPrint(shell, "bench motor: stop/disable sent; final snapshot:\r\n");
    ack_final = Shell_BenchQueryMotor(shell, motor, id);
    shellPrint(shell, "bench motor: %s (reply=%u/%u)\r\n",
               ((ack_run != 0U) || (ack_final != 0U)) ? "PASS" : "FAIL",
               (unsigned)ack_run, (unsigned)ack_final);
    return 0;
}

// 发送广播 FF 66，触发所有已用 sync=1 预置速度/位置的电机（台架单轮同步测试用）。
// 双 CAN：id=0 时 CAN1/CAN2 各发一次广播；id=1..4 时按该 ID 所在总线单独发。
static int Shell_BenchTrigger(Shell *shell, int argc, char **argv)
{
    static const uint8_t trigger_cmd[3] = {0xFFU, 0x66U, EMM42_CHECKSUM_BYTE};
    long id = 0; /* 0 = 广播；1..255 = 指定地址 */
    emm42_motor_t *motor;
    int rc;

    if ((argc >= 3) && (Shell_ParseLong(argv[2], &id) != 0))
    {
        shellPrint(shell, "bench trigger: bad id\r\n");
        return -1;
    }
    if ((id < 0) || (id > 255))
    {
        shellPrint(shell, "bench trigger: id 0..255 (0=broadcast)\r\n");
        return -1;
    }
    if (id == 0)
    {
        rc = Board_Motor_BroadcastSyncTrigger();
        shellPrint(shell, "bench trigger: %s (broadcast CAN1+CAN2)\r\n",
                   (rc == 0) ? "sent" : "send failed");
        return rc;
    }
    motor = Shell_MotorFind(id);
    if (motor == NULL)
    {
        shellPrint(shell, "bench trigger: motor not registered\r\n");
        return -1;
    }
    rc = emm42_motor_send_raw(motor, (uint8_t)id, trigger_cmd,
                              (uint8_t)sizeof(trigger_cmd));
    shellPrint(shell, "bench trigger: %s (addr=%ld)\r\n",
               (rc == 0) ? "sent" : "send failed", id);
    return rc;
}

// 四轮同步台架动作：先用 sync=1 下发四轮轮速，再广播 FF 66 同步触发。
// 方向参数使用物理车体方向；轮向符号由 Board_Motor 统一处理。
static int Shell_BenchMove(Shell *shell, int argc, char **argv)
{
    static const float dir_sign[4][4] =
    {
        { 1.0f,  1.0f,  1.0f,  1.0f}, /* fwd: FL FR RL RR */
        {-1.0f, -1.0f, -1.0f, -1.0f}, /* back */
        {-1.0f,  1.0f,  1.0f, -1.0f}, /* left: FL- FR+ RL+ RR- */
        { 1.0f, -1.0f, -1.0f,  1.0f}  /* right: FL+ FR- RL- RR+ */
    };
    const char *dir_name;
    long rpm = 80;
    long duration_ms = 1200;
    uint32_t dir_index;
    uint32_t i;
    float wheel_rpm[4];
    int rc;

    if (argc < 3)
    {
        shellPrint(shell,
                   "usage: bench move <fwd|back|left|right> [motor_rpm] [ms]\r\n");
        return -1;
    }
    if (strcmp(argv[2], "fwd") == 0)
    {
        dir_index = 0U;
        dir_name = "fwd";
    }
    else if (strcmp(argv[2], "back") == 0)
    {
        dir_index = 1U;
        dir_name = "back";
    }
    else if (strcmp(argv[2], "left") == 0)
    {
        dir_index = 2U;
        dir_name = "left";
    }
    else if (strcmp(argv[2], "right") == 0)
    {
        dir_index = 3U;
        dir_name = "right";
    }
    else
    {
        shellPrint(shell, "bench move: dir must be fwd|back|left|right\r\n");
        return -1;
    }
    if ((argc > 3) && (Shell_ParseLong(argv[3], &rpm) != 0))
    {
        shellPrint(shell, "bench move: bad rpm\r\n");
        return -1;
    }
    if ((argc > 4) && (Shell_ParseLong(argv[4], &duration_ms) != 0))
    {
        shellPrint(shell, "bench move: bad duration\r\n");
        return -1;
    }
    if ((rpm < 1) || (rpm > 600) || (duration_ms < 200) || (duration_ms > 5000))
    {
        shellPrint(shell, "bench move: rpm 1..600, ms 200..5000\r\n");
        return -1;
    }
    if (Board_Localization_IsEnabled() != 0U)
    {
        shellPrint(shell, "bench move: EKF is running; run ekf stop first\r\n");
        return -1;
    }

    // 输入 rpm 是电机轴 rpm；Board_Motor_SetWheelRpmSync 接收轮端 rpm。
    for (i = 0U; i < 4U; i++)
    {
        wheel_rpm[i] = dir_sign[dir_index][i] * ((float)rpm / BOARD_GEAR_RATIO);
    }
    shellPrint(shell,
               "bench move: dir=%s motor_rpm=%ld ms=%ld; sync enable->set->trigger->stop\r\n",
               dir_name, rpm, duration_ms);
    // 使能帧只做 best effort（有些电机 enable 应答会丢，但命令已生效）；真正的门禁是
    // 四轮 sync=1 速度都必须 ACK，之后才广播 FF 66，确保不会只触发一部分电机。
    rc = Board_Motor_EnableAll(1U, 0U);
    if (rc != 0)
    {
        shellPrint(shell, "bench move: enable send failed\r\n");
        (void)Board_Motor_StopAll();
        return -1;
    }
    vTaskDelay(pdMS_TO_TICKS(100U));
    rc = Board_Motor_SetWheelRpmSync(wheel_rpm, 10U, 1U);
    if (rc != 0)
    {
        shellPrint(shell, "bench move: sync ACK/trigger failed (no motion)\r\n");
        (void)Board_Motor_StopAll();
        (void)Board_Motor_EnableAll(0U, 0U);
        return -1;
    }
    vTaskDelay(pdMS_TO_TICKS((uint32_t)duration_ms));
    (void)Board_Motor_StopAll();
    vTaskDelay(pdMS_TO_TICKS(100U));
    shellPrint(shell, "bench move: stop sent\r\n");
    (void)Board_Motor_EnableAll(0U, 0U);
    shellPrint(shell, "bench move: %s\r\n", rc == 0 ? "PASS" : "FAIL");
    return 0;
}

static int Shell_CmdBench(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();

    if (argc < 2)
    {
        shellPrint(shell,
                   "bench sensors [ms] | bench motor <id> [rpm] [ms] | "
                   "bench move <fwd|back|left|right> [rpm] [ms]\r\n");
        return 0;
    }
    if (strcmp(argv[1], "sensors") == 0)
    {
        return Shell_BenchSensors(shell, argc, argv);
    }
    if (strcmp(argv[1], "motor") == 0)
    {
        return Shell_BenchMotor(shell, argc, argv);
    }
    if (strcmp(argv[1], "move") == 0)
    {
        return Shell_BenchMove(shell, argc, argv);
    }
    if (strcmp(argv[1], "trigger") == 0)
    {
        return Shell_BenchTrigger(shell, argc, argv);
    }
    shellPrint(shell,
               "bench sensors [ms] | bench motor <id> [rpm] [ms] | "
               "bench move <fwd|back|left|right> [rpm] [ms]\r\n");
    return 0;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    motor, Shell_CmdMotor, Emm42 motor test commands);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    can, Shell_CmdCan, show CAN1/CAN2 bus status);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    imu, Shell_CmdImu, HWT101 live/parser test commands);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    bench, Shell_CmdBench, sensors/motor bench: bench sensors [ms] | bench motor <id> [rpm] [ms]);
