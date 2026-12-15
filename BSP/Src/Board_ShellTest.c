// LetterShell 测试指令：Emm42 电机、CAN1 总线、HWT101 解析器。
// 这些命令只用于台架调试，不参与控制逻辑；正式业务请直接调用驱动库 API。
#include "Board_Shell.h"
#include "Board_Can.h"
#include "shell.h"
#include "can.h"
#include "emm42_motor.h"
#include "hwt101.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdlib.h>
#include <string.h>

#define SHELL_MOTOR_SLOTS      4U
#define SHELL_MOTOR_DEFAULT_RPM 600U
#define SHELL_MOTOR_DEFAULT_ACC 10U
#define SHELL_MOTOR_QUERY_WAIT_MS 50U

typedef struct
{
    uint8_t used;
    emm42_motor_t motor;
} Shell_MotorSlot_t;

static Shell_MotorSlot_t s_motor_slots[SHELL_MOTOR_SLOTS];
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
    uint32_t i;

    for (i = 0U; i < SHELL_MOTOR_SLOTS; i++)
    {
        if ((s_motor_slots[i].used != 0U) &&
            (s_motor_slots[i].motor.id == (uint8_t)id))
        {
            return &s_motor_slots[i].motor;
        }
    }
    return NULL;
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
    uint32_t i;
    emm42_motor_t *motor;

    if ((id <= 0) || (id > 255))
    {
        shellPrint(shell, "motor init: id must be 1..255\r\n");
        return -1;
    }
    motor = Shell_MotorFind(id);
    if (motor != NULL)
    {
        shellPrint(shell, "motor init: id=%ld already registered\r\n", id);
        return 0;
    }
    if (Board_Can1_IsStarted() == 0U)
    {
        shellPrint(shell, "motor init: CAN1 not started\r\n");
        return -1;
    }
    for (i = 0U; i < SHELL_MOTOR_SLOTS; i++)
    {
        if (s_motor_slots[i].used == 0U)
        {
            break;
        }
    }
    if (i >= SHELL_MOTOR_SLOTS)
    {
        shellPrint(shell, "motor init: no free shell slot (%u)\r\n",
                   (unsigned)SHELL_MOTOR_SLOTS);
        return -1;
    }
    if (emm42_motor_init(&s_motor_slots[i].motor, &hcan1, (uint8_t)id) != 0)
    {
        shellPrint(shell, "motor init: driver register failed (id in use?)\r\n");
        return -1;
    }
    s_motor_slots[i].used = 1U;
    shellPrint(shell, "motor id=%ld registered on CAN1\r\n", id);
    return 0;
}

static int Shell_MotorList(Shell *shell)
{
    uint32_t i;
    unsigned count = 0U;

    for (i = 0U; i < SHELL_MOTOR_SLOTS; i++)
    {
        if (s_motor_slots[i].used != 0U)
        {
            shellPrint(shell, "slot=%u id=%u en=%u pos=%ld\r\n", (unsigned)i,
                       (unsigned)s_motor_slots[i].motor.id,
                       (unsigned)s_motor_slots[i].motor.is_enabled,
                       (long)s_motor_slots[i].motor.real_position);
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

        if ((argc < 4) || (Shell_ParseLong(argv[3], &value) != 0))
        {
            shellPrint(shell, "usage: motor speed <id> <rpm> [acc]\r\n");
            return -1;
        }
        if ((argc >= 5) && (Shell_ParseLong(argv[4], &acc) != 0))
        {
            shellPrint(shell, "motor speed: bad acc\r\n");
            return -1;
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
                                                           EMM42_SYNC_DISABLE));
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
    uint32_t esr;

    (void)argc;
    (void)argv;
    if (Board_Can1_IsStarted() == 0U)
    {
        shellPrint(shell, "CAN1: not started\r\n");
        return 0;
    }
    esr = hcan1.Instance->ESR;
    shellPrint(shell, "CAN1 started, ESR=0x%08lX\r\n", (unsigned long)esr);
    shellPrint(shell, "TEC=%lu REC=%lu LEC=%lu BOFF=%lu\r\n",
               (unsigned long)((esr >> 16) & 0xFFU),
               (unsigned long)((esr >> 24) & 0xFFU),
               (unsigned long)((esr >> 4) & 0x07U),
               (unsigned long)((esr >> 2) & 0x01U));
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

static int Shell_ImuDecode(Shell *shell, int argc, char **argv)
{
    uint8_t frame[11];
    int i;

    // argv: imu decode b0 b1 ... b10
    if (argc < 13)
    {
        shellPrint(shell, "usage: imu decode <11 hex bytes>\r\n");
        return -1;
    }
    for (i = 0; i < 11; i++)
    {
        if (Shell_ParseHexByte(argv[i + 2], &frame[i]) != 0)
        {
            shellPrint(shell, "imu decode: bad hex '%s'\r\n", argv[i + 2]);
            return -1;
        }
    }
    (void)hwt101_parse_bytes(&s_imu, frame, sizeof(frame));
    Shell_ImuPrint(shell);
    return 0;
}

static int Shell_CmdImu(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();

    if (argc < 2)
    {
        shellPrint(shell, "imu test | decode <11 hex> | status\r\n");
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
        Shell_ImuPrint(shell);
        return 0;
    }
    shellPrint(shell, "imu test | decode <11 hex> | status\r\n");
    return -1;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    motor, Shell_CmdMotor, Emm42 motor test commands);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    can, Shell_CmdCan, show CAN1 bus status);
SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    imu, Shell_CmdImu, HWT101 parser test commands);
