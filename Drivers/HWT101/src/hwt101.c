/**
 * @file hwt101.c
 * @brief HWT101 串口协议解析实现。
 */
#include "hwt101.h"
#include <string.h>

#define HWT101_YAW_SCALE    (180.0f / 32768.0f)
#define HWT101_OMEGA_SCALE  (2000.0f / 32768.0f)
#define HWT101_PI           3.14159265358979323846f

static int16_t hwt101_read_i16(const uint8_t *p)
{
    return (int16_t)(((uint16_t)p[1] << 8) | p[0]);
}

static uint8_t hwt101_checksum(const uint8_t *frame)
{
    uint8_t sum = 0U;
    uint32_t i;

    for (i = 0U; i < (HWT101_FRAME_LEN - 1U); i++)
    {
        sum = (uint8_t)(sum + frame[i]);
    }
    return sum;
}

void hwt101_init(hwt101_t *imu)
{
    if (imu == NULL)
    {
        return;
    }
    memset(imu, 0, sizeof(*imu));
}

static int hwt101_handle_frame(hwt101_t *imu)
{
    int16_t raw;

    if (hwt101_checksum(imu->frame) != imu->frame[HWT101_FRAME_LEN - 1U])
    {
        imu->checksum_error_count++;
        return 0;
    }

    imu->frame_count++;
    if (imu->frame[1] == HWT101_TYPE_ANGLE)
    {
        raw = hwt101_read_i16(&imu->frame[6]);
        imu->yaw_deg = (float)raw * HWT101_YAW_SCALE;
        imu->yaw_fresh = 1U;
        imu->yaw_count++;
        return 1;
    }
    if (imu->frame[1] == HWT101_TYPE_ANGULAR)
    {
        raw = hwt101_read_i16(&imu->frame[6]);
        imu->omega_dps = (float)raw * HWT101_OMEGA_SCALE;
        imu->omega_fresh = 1U;
        imu->omega_count++;
        return 1;
    }

    /* 其他维特帧类型已通过校验，但本库只消费角度和角速度包。 */
    return 0;
}

int hwt101_parse_byte(hwt101_t *imu, uint8_t byte)
{
    if (imu == NULL)
    {
        return 0;
    }

    if (imu->state == 0U)
    {
        if (byte == HWT101_HEADER)
        {
            imu->frame[0] = byte;
            imu->index = 1U;
            imu->state = 1U;
        }
        return 0;
    }

    if (imu->state == 1U)
    {
        if (byte == HWT101_HEADER)
        {
            /* 连续出现两个 0x55 时，后一个才是新帧头。 */
            imu->frame[0] = byte;
            imu->index = 1U;
            return 0;
        }
        imu->frame[1] = byte;
        imu->index = 2U;
        imu->state = 2U;
        return 0;
    }

    imu->frame[imu->index++] = byte;
    if (imu->index >= HWT101_FRAME_LEN)
    {
        int handled;
        imu->index = 0U;
        imu->state = 0U;
        handled = hwt101_handle_frame(imu);
        return handled;
    }
    return 0;
}

size_t hwt101_parse_bytes(hwt101_t *imu, const uint8_t *data, size_t length)
{
    size_t i;
    size_t handled = 0U;

    if ((imu == NULL) || (data == NULL))
    {
        return 0U;
    }
    for (i = 0U; i < length; i++)
    {
        if (hwt101_parse_byte(imu, data[i]))
        {
            handled++;
        }
    }
    return handled;
}

float hwt101_get_yaw_deg(const hwt101_t *imu)
{
    return (imu != NULL) ? imu->yaw_deg : 0.0f;
}

float hwt101_get_omega_dps(const hwt101_t *imu)
{
    return (imu != NULL) ? imu->omega_dps : 0.0f;
}

float hwt101_get_omega_rad_s(const hwt101_t *imu)
{
    return (imu != NULL) ? (imu->omega_dps * HWT101_PI / 180.0f) : 0.0f;
}

void hwt101_clear_fresh(hwt101_t *imu)
{
    if (imu != NULL)
    {
        imu->yaw_fresh = 0U;
        imu->omega_fresh = 0U;
    }
}
