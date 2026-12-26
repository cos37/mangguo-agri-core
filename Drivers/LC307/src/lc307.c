/**
 * @file    lc307.c
 * @brief   LC307 光流模块协议解析与配置命令实现。
 */
#include "lc307.h"
#include <string.h>

/* 官方配置表，每两个字节一组：地址、数据。对应 60 Hz 的 BF3901 配置。 */
static const uint8_t s_config_table[LC307_CONFIG_PAIR_COUNT * 2U] = {
    0x12, 0x80, 0x11, 0x30, 0x1B, 0x06, 0x6B, 0x43, 0x12, 0x20, 0x3A, 0x00, 0x15, 0x02, 0x62, 0x81,
    0x08, 0xA0, 0x06, 0x68, 0x2B, 0x20, 0x92, 0x25, 0x27, 0x97, 0x17, 0x01, 0x18, 0x79, 0x19, 0x00,
    0x1A, 0xA0, 0x03, 0x00, 0x13, 0x00, 0x01, 0x13, 0x02, 0x20, 0x87, 0x16, 0x8C, 0x01, 0x8D, 0xCC,
    0x13, 0x07, 0x33, 0x10, 0x34, 0x1D, 0x35, 0x46, 0x36, 0x40, 0x37, 0xA4, 0x38, 0x7C, 0x65, 0x46,
    0x66, 0x46, 0x6E, 0x20, 0x9B, 0xA4, 0x9C, 0x7C, 0xBC, 0x0C, 0xBD, 0xA4, 0xBE, 0x7C, 0x20, 0x09,
    0x09, 0x03, 0x72, 0x2F, 0x73, 0x2F, 0x74, 0xA7, 0x75, 0x12, 0x79, 0x8D, 0x7A, 0x00, 0x7E, 0xFA,
    0x70, 0x0F, 0x7C, 0x84, 0x7D, 0xBA, 0x5B, 0xC2, 0x76, 0x90, 0x7B, 0x55, 0x71, 0x46, 0x77, 0xDD,
    0x13, 0x0F, 0x8A, 0x10, 0x8B, 0x20, 0x8E, 0x21, 0x8F, 0x40, 0x94, 0x41, 0x95, 0x7E, 0x96, 0x7F,
    0x97, 0xF3, 0x13, 0x07, 0x24, 0x58, 0x97, 0x48, 0x25, 0x08, 0x94, 0xB5, 0x95, 0xC0, 0x80, 0xF4,
    0x81, 0xE0, 0x82, 0x1B, 0x83, 0x37, 0x84, 0x39, 0x85, 0x58, 0x86, 0xFF, 0x89, 0x15, 0x8A, 0xB8,
    0x8B, 0x99, 0x39, 0x98, 0x3F, 0x98, 0x90, 0xA0, 0x91, 0xE0, 0x40, 0x20, 0x41, 0x28, 0x42, 0x26,
    0x43, 0x25, 0x44, 0x1F, 0x45, 0x1A, 0x46, 0x16, 0x47, 0x12, 0x48, 0x0F, 0x49, 0x0D, 0x4B, 0x0B,
    0x4C, 0x0A, 0x4E, 0x08, 0x4F, 0x06, 0x50, 0x06, 0x5A, 0x56, 0x51, 0x1B, 0x52, 0x04, 0x53, 0x4A,
    0x54, 0x26, 0x57, 0x75, 0x58, 0x2B, 0x5A, 0xD6, 0x51, 0x28, 0x52, 0x1E, 0x53, 0x9E, 0x54, 0x70,
    0x57, 0x50, 0x58, 0x07, 0x5C, 0x28, 0xB0, 0xE0, 0xB1, 0xC0, 0xB2, 0xB0, 0xB3, 0x4F, 0xB4, 0x63,
    0xB4, 0xE3, 0xB1, 0xF0, 0xB2, 0xA0, 0x55, 0x00, 0x56, 0x40, 0x96, 0x50, 0x9A, 0x30, 0x6A, 0x81,
    0x23, 0x33, 0xA0, 0xD0, 0xA1, 0x31, 0xA6, 0x04, 0xA2, 0x0F, 0xA3, 0x2B, 0xA4, 0x0F, 0xA5, 0x2B,
    0xA7, 0x9A, 0xA8, 0x1C, 0xA9, 0x11, 0xAA, 0x16, 0xAB, 0x16, 0xAC, 0x3C, 0xAD, 0xF0, 0xAE, 0x57,
    0xC6, 0xAA, 0xD2, 0x78, 0xD0, 0xB4, 0xD1, 0x00, 0xC8, 0x10, 0xC9, 0x12, 0xD3, 0x09, 0xD4, 0x2A,
    0xEE, 0x4C, 0x7E, 0xFA, 0x74, 0xA7, 0x78, 0x4E, 0x60, 0xE7, 0x61, 0xC8, 0x6D, 0x70, 0x1E, 0x39,
    0x98, 0x1A, 0x9D, 0xF0,
};

static int16_t lc307_read_i16(const uint8_t *p)
{
    return (int16_t)(((uint16_t)p[1] << 8) | p[0]);
}

static uint16_t lc307_read_u16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[1] << 8) | p[0]);
}

void lc307_init(lc307_t *flow)
{
    if (flow == NULL)
    {
        return;
    }
    memset(flow, 0, sizeof(*flow));
}

static int lc307_handle_frame(lc307_t *flow)
{
    lc307_data_t *data;
    uint8_t checksum = 0U;
    uint32_t i;

    if (flow->frame[LC307_FRAME_LEN - 1U] != LC307_TAIL)
    {
        flow->format_errors++;
        return 0;
    }
    for (i = LC307_CHECKSUM_FIRST; i <= LC307_CHECKSUM_INDEX - 1U; i++)
    {
        checksum ^= flow->frame[i];
    }
    if (checksum != flow->frame[LC307_CHECKSUM_INDEX])
    {
        flow->checksum_errors++;
        return 0;
    }

    data = &flow->data;
    data->flow_x = lc307_read_i16(&flow->frame[2]);
    data->flow_y = lc307_read_i16(&flow->frame[4]);
    data->timespan_us = lc307_read_u16(&flow->frame[6]);
    data->ground_distance = lc307_read_u16(&flow->frame[8]);
    data->quality = flow->frame[10];
    data->version = flow->frame[11];
    data->valid = (data->quality != 0U) ? 1U : 0U;
    data->flow_x_rad_s = (float)data->flow_x / LC307_FLOW_COUNTS_PER_RAD_S;
    data->flow_y_rad_s = (float)data->flow_y / LC307_FLOW_COUNTS_PER_RAD_S;

    flow->frame_count++;
    if (data->valid == 0U)
    {
        flow->invalid_count++;
    }
    flow->fresh = 1U;
    return 1;
}

int lc307_parse_byte(lc307_t *flow, uint8_t byte)
{
    if (flow == NULL)
    {
        return 0;
    }

    if (flow->state == 0U)
    {
        if (byte == LC307_HEADER)
        {
            flow->frame[0] = byte;
            flow->index = 1U;
            flow->state = 1U;
        }
        return 0;
    }

    if (flow->state == 1U)
    {
        if (byte != LC307_LENGTH)
        {
            flow->format_errors++;
            /* 若这个字节本身就是新帧头（例如上次在 0xFE 后丢字节），从这里重新对齐。 */
            if (byte == LC307_HEADER)
            {
                flow->frame[0] = byte;
                flow->index = 1U;
                flow->state = 1U;
            }
            else
            {
                flow->index = 0U;
                flow->state = 0U;
            }
            return 0;
        }
        flow->frame[1] = byte;
        flow->index = 2U;
        flow->state = 2U;
        return 0;
    }

    flow->frame[flow->index++] = byte;
    if (flow->index >= LC307_FRAME_LEN)
    {
        int handled;
        flow->index = 0U;
        flow->state = 0U;
        handled = lc307_handle_frame(flow);
        /* 帧尾错误/校验失败时，最后这个字节可能是下一帧帧头，不能直接丢掉。 */
        if ((handled == 0) && (byte == LC307_HEADER))
        {
            flow->frame[0] = byte;
            flow->index = 1U;
            flow->state = 1U;
        }
        return handled;
    }
    return 0;
}

size_t lc307_parse_bytes(lc307_t *flow, const uint8_t *data, size_t length)
{
    size_t i;
    size_t handled = 0U;

    if ((flow == NULL) || (data == NULL))
    {
        return 0U;
    }
    for (i = 0U; i < length; i++)
    {
        if (lc307_parse_byte(flow, data[i]))
        {
            handled++;
        }
    }
    return handled;
}

int lc307_get_data(const lc307_t *flow, lc307_data_t *out)
{
    if (flow == NULL)
    {
        return 0;
    }
    if (out != NULL)
    {
        *out = flow->data;
    }
    return (flow->data.valid != 0U) ? 1 : 0;
}

void lc307_clear_fresh(lc307_t *flow)
{
    if (flow != NULL)
    {
        flow->fresh = 0U;
    }
}

int lc307_data_to_velocity(const lc307_data_t *data, float height_m,
                           float *vx_m_s, float *vy_m_s)
{
    if ((data == NULL) || (data->valid == 0U) || (height_m <= 0.0f))
    {
        if (vx_m_s != NULL)
        {
            *vx_m_s = 0.0f;
        }
        if (vy_m_s != NULL)
        {
            *vy_m_s = 0.0f;
        }
        return 0;
    }
    if (vx_m_s != NULL)
    {
        *vx_m_s = data->flow_x_rad_s * height_m;
    }
    if (vy_m_s != NULL)
    {
        *vy_m_s = data->flow_y_rad_s * height_m;
    }
    return 1;
}

const uint8_t *lc307_get_config_table(size_t *pair_count)
{
    if (pair_count != NULL)
    {
        *pair_count = LC307_CONFIG_PAIR_COUNT;
    }
    return s_config_table;
}

size_t lc307_build_start_command(uint8_t out[LC307_START_CMD_LEN])
{
    static const uint8_t start_cmd[LC307_START_CMD_LEN] = {
        0xAA, 0xAB, 0x96, 0x26, 0xBC, 0x50, 0x5C
    };

    if (out == NULL)
    {
        return 0U;
    }
    memcpy(out, start_cmd, sizeof(start_cmd));
    return sizeof(start_cmd);
}

size_t lc307_build_register_command(uint8_t addr, uint8_t value,
                                    uint8_t out[LC307_REG_CMD_LEN])
{
    if (out == NULL)
    {
        return 0U;
    }
    out[0] = 0xBBU;
    out[1] = 0xDCU;
    out[2] = addr;
    out[3] = value;
    out[4] = (uint8_t)(0xDCU ^ addr ^ value);
    return LC307_REG_CMD_LEN;
}
