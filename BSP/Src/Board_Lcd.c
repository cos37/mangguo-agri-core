// ---------------------------------------------------------------------------
// ST7735S display transport on SPI1: init sequence + command/data helpers +
// asynchronous DMA pixel flush. LVGL glue lives in Board_Lvgl.c.
// ---------------------------------------------------------------------------
#include "Board_Lcd.h"
#include "Board_Config.h"
#include "main.h"
#include "spi.h"
#include "FreeRTOS.h"
#include "semphr.h"

static SemaphoreHandle_t s_lcd_idle = NULL;
static volatile Board_Lcd_TxDoneHook_t s_tx_done_hook = NULL;

static void Board_Lcd_Cs(uint8_t selected)
{
    HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, selected ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void Board_Lcd_Dc(uint8_t is_data)
{
    // PC4 is the panel DC/RS line. On the new board it is independent of the
    // backlight (PA6), so command bytes no longer gate the backlight.
    HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, is_data ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void Board_Lcd_SetBacklight(uint8_t on)
{
    // PA6 drives the low-side MOSFET gate of LEDK: high = backlight on.
    HAL_GPIO_WritePin(LCD_BL_GPIO_Port, LCD_BL_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static HAL_StatusTypeDef Board_Lcd_SendCmd(uint8_t cmd)
{
    HAL_StatusTypeDef status;
    Board_Lcd_Cs(1);
    Board_Lcd_Dc(0);
    status = HAL_SPI_Transmit(&hspi1, &cmd, 1U, BOARD_LCD_SPI_TIMEOUT_MS);
    Board_Lcd_Dc(1);
    Board_Lcd_Cs(0);
    return status;
}

static HAL_StatusTypeDef Board_Lcd_SendData(const uint8_t *data, uint16_t len)
{
    HAL_StatusTypeDef status;
    if ((data == NULL) || (len == 0U))
    {
        return HAL_OK;
    }
    Board_Lcd_Cs(1);
    Board_Lcd_Dc(1);
    status = HAL_SPI_Transmit(&hspi1, (uint8_t *)data, len, BOARD_LCD_SPI_TIMEOUT_MS);
    Board_Lcd_Cs(0);
    return status;
}

void Board_Lcd_EarlyInit(void)
{
    GPIO_InitTypeDef init = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    init.Pin = LCD_CS_Pin;
    init.Mode = GPIO_MODE_OUTPUT_PP;
    init.Pull = GPIO_NOPULL;
    init.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(LCD_CS_GPIO_Port, &init);

    init.Pin = LCD_DC_Pin;
    init.Mode = GPIO_MODE_OUTPUT_PP;
    init.Pull = GPIO_NOPULL;
    init.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    HAL_GPIO_Init(LCD_DC_GPIO_Port, &init);

    init.Pin = LCD_RST_Pin;
    init.Mode = GPIO_MODE_OUTPUT_PP;
    init.Pull = GPIO_NOPULL;
    init.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LCD_RST_GPIO_Port, &init);

    init.Pin = LCD_BL_Pin;
    init.Mode = GPIO_MODE_OUTPUT_PP;
    init.Pull = GPIO_NOPULL;
    init.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LCD_BL_GPIO_Port, &init);

    Board_Lcd_Cs(0);
    Board_Lcd_Dc(0);
    Board_Lcd_SetBacklight(0);  // off until the panel is initialized
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
}

static void Board_Lcd_WriteCmdData(uint8_t cmd, const uint8_t *data, uint16_t len)
{
    (void)Board_Lcd_SendCmd(cmd);
    if ((data != NULL) && (len != 0U))
    {
        (void)Board_Lcd_SendData(data, len);
    }
}

void Board_Lcd_Init(void)
{
    static const uint8_t b2[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
    static const uint8_t d0[] = {0xA4, 0xA1};
    static const uint8_t gamma_pos[] = {
        0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F,
        0x54, 0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23
    };
    static const uint8_t gamma_neg[] = {
        0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F,
        0x44, 0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23
    };
    uint8_t madctl = BOARD_LCD_MADCTL;

    if (s_lcd_idle == NULL)
    {
        s_lcd_idle = xSemaphoreCreateBinary();
        configASSERT(s_lcd_idle != NULL);
        (void)xSemaphoreGive(s_lcd_idle);
    }

    Board_Lcd_EarlyInit();

    // Hardware reset: low >= 10 ms, high >= 120 ms before commands.
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    HAL_Delay(10);
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_RESET);
    HAL_Delay(20);
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    HAL_Delay(120);

    // Panel init values from the 0.96" 80x160 ST7735 reference sequence.
    Board_Lcd_WriteCmdData(0x36, (const uint8_t[]){0x00}, 1);   // entry mode
    Board_Lcd_WriteCmdData(0x3A, (const uint8_t[]){0x05}, 1);   // 16-bit RGB565
    Board_Lcd_WriteCmdData(0xB2, b2, sizeof(b2));
    Board_Lcd_WriteCmdData(0xB7, (const uint8_t[]){0x35}, 1);
    Board_Lcd_WriteCmdData(0xBB, (const uint8_t[]){0x19}, 1);
    Board_Lcd_WriteCmdData(0xC0, (const uint8_t[]){0x2C}, 1);
    Board_Lcd_WriteCmdData(0xC2, (const uint8_t[]){0x01}, 1);
    Board_Lcd_WriteCmdData(0xC3, (const uint8_t[]){0x12}, 1);
    Board_Lcd_WriteCmdData(0xC4, (const uint8_t[]){0x20}, 1);
    Board_Lcd_WriteCmdData(0xC6, (const uint8_t[]){0x0F}, 1);
    Board_Lcd_WriteCmdData(0xD0, d0, sizeof(d0));
    Board_Lcd_WriteCmdData(0xE0, gamma_pos, sizeof(gamma_pos));
    Board_Lcd_WriteCmdData(0xE1, gamma_neg, sizeof(gamma_neg));
    Board_Lcd_WriteCmdData(BOARD_LCD_INVERSION, NULL, 0);        // display inversion on
    Board_Lcd_WriteCmdData(0x11, NULL, 0);                       // sleep out
    HAL_Delay(120);
    Board_Lcd_WriteCmdData(0x29, NULL, 0);                       // display on
    Board_Lcd_WriteCmdData(0x36, &madctl, 1);

    // Keep DC high (data mode) and switch the independent PA6 backlight on.
    Board_Lcd_Dc(1);
    Board_Lcd_Cs(0);
    Board_Lcd_SetBacklight(1);
}

void Board_Lcd_BusAcquire(void)
{
    if (s_lcd_idle != NULL)
    {
        (void)xSemaphoreTake(s_lcd_idle, portMAX_DELAY);
    }
}

void Board_Lcd_BusRelease(void)
{
    if (s_lcd_idle != NULL)
    {
        (void)xSemaphoreGive(s_lcd_idle);
    }
}

uint8_t Board_Lcd_SetWindow(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    uint16_t xs = (uint16_t)(x1 + BOARD_LCD_X_OFFSET);
    uint16_t xe = (uint16_t)(x2 + BOARD_LCD_X_OFFSET);
    uint16_t ys = (uint16_t)(y1 + BOARD_LCD_Y_OFFSET);
    uint16_t ye = (uint16_t)(y2 + BOARD_LCD_Y_OFFSET);
    uint8_t col[4] = {(uint8_t)(xs >> 8), (uint8_t)xs, (uint8_t)(xe >> 8), (uint8_t)xe};
    uint8_t row[4] = {(uint8_t)(ys >> 8), (uint8_t)ys, (uint8_t)(ye >> 8), (uint8_t)ye};

    if ((Board_Lcd_SendCmd(0x2A) != HAL_OK) ||
        (Board_Lcd_SendData(col, sizeof(col)) != HAL_OK) ||
        (Board_Lcd_SendCmd(0x2B) != HAL_OK) ||
        (Board_Lcd_SendData(row, sizeof(row)) != HAL_OK) ||
        (Board_Lcd_SendCmd(0x2C) != HAL_OK))
    {
        return 0;
    }
    return 1;
}

uint8_t Board_Lcd_StartPixelsDma(const uint8_t *data, uint32_t len)
{
    if ((data == NULL) || (len == 0U) || (len > 0xFFFFU) || (s_lcd_idle == NULL))
    {
        return 0;
    }

    Board_Lcd_Cs(1);
    Board_Lcd_Dc(1);
    if (HAL_SPI_Transmit_DMA(&hspi1, (uint8_t *)data, (uint16_t)len) != HAL_OK)
    {
        Board_Lcd_Cs(0);
        return 0;
    }
    return 1;
}

void Board_Lcd_SetTxDoneHook(Board_Lcd_TxDoneHook_t hook)
{
    s_tx_done_hook = hook;
}

static void Board_Lcd_DmaFinished(void)
{
    BaseType_t woken = pdFALSE;
    Board_Lcd_TxDoneHook_t hook = s_tx_done_hook;

    Board_Lcd_Cs(0);
    Board_Lcd_Dc(1);
    if (hook != NULL)
    {
        hook();
    }
    if (s_lcd_idle != NULL)
    {
        (void)xSemaphoreGiveFromISR(s_lcd_idle, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *spi)
{
    if (spi->Instance == SPI1)
    {
        Board_Lcd_DmaFinished();
    }
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *spi)
{
    if (spi->Instance == SPI1)
    {
        Board_Lcd_DmaFinished();
    }
}

/* ---------------------------------------------------------------------------
 * Diagnostic helpers (`lcdtest` shell command)
 * ------------------------------------------------------------------------- */

#if BOARD_LCD_WIDTH > BOARD_LCD_HEIGHT
#define BOARD_LCD_TEST_LINE_PIXELS  BOARD_LCD_WIDTH
#else
#define BOARD_LCD_TEST_LINE_PIXELS  BOARD_LCD_HEIGHT
#endif
static uint16_t s_test_line[BOARD_LCD_TEST_LINE_PIXELS];

static uint16_t Board_Lcd_ColorToWire(uint16_t rgb565)
{
    /* SPI sends the high byte first; store the swapped value so the panel gets
     * RGB565 MSB-first. */
    return (uint16_t)((rgb565 >> 8) | (rgb565 << 8));
}

static uint8_t Board_Lcd_SendTestFrame(void)
{
    uint16_t row;

    if (!Board_Lcd_SetWindow(0U, 0U, (uint16_t)(BOARD_LCD_WIDTH - 1U),
                             (uint16_t)(BOARD_LCD_HEIGHT - 1U)))
    {
        return 0;
    }
    for (row = 0U; row < BOARD_LCD_HEIGHT; row++)
    {
        if (Board_Lcd_SendData((const uint8_t *)s_test_line,
                               (uint16_t)(BOARD_LCD_WIDTH * 2U)) != HAL_OK)
        {
            return 0;
        }
    }
    return 1;
}

uint8_t Board_Lcd_FillScreen(uint16_t rgb565)
{
    uint16_t i;
    uint16_t wire = Board_Lcd_ColorToWire(rgb565);
    uint8_t ok;

    for (i = 0U; i < BOARD_LCD_WIDTH; i++)
    {
        s_test_line[i] = wire;
    }
    Board_Lcd_BusAcquire();
    ok = Board_Lcd_SendTestFrame();
    Board_Lcd_BusRelease();
    return ok;
}

uint8_t Board_Lcd_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           uint16_t rgb565)
{
    uint16_t row;
    uint16_t i;
    uint16_t wire = Board_Lcd_ColorToWire(rgb565);

    if ((w == 0U) || (h == 0U) ||
        (((uint32_t)x + (uint32_t)w) > BOARD_LCD_WIDTH) ||
        (((uint32_t)y + (uint32_t)h) > BOARD_LCD_HEIGHT))
    {
        return 0U;
    }

    for (i = 0U; i < w; i++)
    {
        s_test_line[i] = wire;
    }
    Board_Lcd_BusAcquire();
    if (!Board_Lcd_SetWindow(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U)))
    {
        Board_Lcd_BusRelease();
        return 0U;
    }
    for (row = 0U; row < h; row++)
    {
        if (Board_Lcd_SendData((const uint8_t *)s_test_line,
                               (uint16_t)(w * 2U)) != HAL_OK)
        {
            Board_Lcd_BusRelease();
            return 0U;
        }
    }
    Board_Lcd_BusRelease();
    return 1U;
}

uint8_t Board_Lcd_DrawImage(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            const uint8_t *data)
{
    uint16_t row;
    uint32_t row_bytes;

    if ((data == NULL) || (w == 0U) || (h == 0U) ||
        (((uint32_t)x + (uint32_t)w) > BOARD_LCD_WIDTH) ||
        (((uint32_t)y + (uint32_t)h) > BOARD_LCD_HEIGHT))
    {
        return 0U;
    }

    row_bytes = (uint32_t)w * 2U;
    Board_Lcd_BusAcquire();
    if (!Board_Lcd_SetWindow(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U)))
    {
        Board_Lcd_BusRelease();
        return 0U;
    }
    for (row = 0U; row < h; row++)
    {
        if (Board_Lcd_SendData(data + ((uint32_t)row * row_bytes),
                               (uint16_t)row_bytes) != HAL_OK)
        {
            Board_Lcd_BusRelease();
            return 0U;
        }
    }
    Board_Lcd_BusRelease();
    return 1U;
}

uint8_t Board_Lcd_DrawColorBars(void)
{
    static const uint16_t colors[8] = {
        0xFFFFU, 0xFFE0U, 0x07FFU, 0x07E0U,
        0xF81FU, 0xF800U, 0x001FU, 0x0000U
    };
    uint16_t i;
    uint16_t bar_width = (uint16_t)(BOARD_LCD_WIDTH / 8U);
    uint8_t ok;

    for (i = 0U; i < BOARD_LCD_WIDTH; i++)
    {
        uint16_t bar = (uint16_t)(i / bar_width);
        if (bar > 7U)
        {
            bar = 7U;
        }
        s_test_line[i] = Board_Lcd_ColorToWire(colors[bar]);
    }
    Board_Lcd_BusAcquire();
    ok = Board_Lcd_SendTestFrame();
    Board_Lcd_BusRelease();
    return ok;
}

uint8_t Board_Lcd_DrawCheckerboard(void)
{
    uint16_t row;
    uint16_t col;
    uint8_t ok = 1U;

    Board_Lcd_BusAcquire();
    if (!Board_Lcd_SetWindow(0U, 0U, (uint16_t)(BOARD_LCD_WIDTH - 1U),
                             (uint16_t)(BOARD_LCD_HEIGHT - 1U)))
    {
        Board_Lcd_BusRelease();
        return 0;
    }
    for (row = 0U; row < BOARD_LCD_HEIGHT; row++)
    {
        uint16_t by = (uint16_t)(row / 8U);
        for (col = 0U; col < BOARD_LCD_WIDTH; col++)
        {
            uint16_t bx = (uint16_t)(col / 8U);
            uint16_t color = (((bx + by) & 1U) != 0U) ? 0xFFFFU : 0x0000U;
            s_test_line[col] = Board_Lcd_ColorToWire(color);
        }
        if (Board_Lcd_SendData((const uint8_t *)s_test_line,
                               (uint16_t)(BOARD_LCD_WIDTH * 2U)) != HAL_OK)
        {
            ok = 0U;
            break;
        }
    }
    Board_Lcd_BusRelease();
    return ok;
}

uint8_t Board_Lcd_SetSpiPrescaler(uint8_t div)
{
    uint32_t br;

    switch (div)
    {
        case 2U:  br = 0U; break;
        case 4U:  br = 1U; break;
        case 8U:  br = 2U; break;
        case 16U: br = 3U; break;
        default:  return 0U;
    }

    Board_Lcd_BusAcquire();
    __HAL_SPI_DISABLE(&hspi1);
    MODIFY_REG(hspi1.Instance->CR1, SPI_CR1_BR_Msk, (br << SPI_CR1_BR_Pos));
    __HAL_SPI_ENABLE(&hspi1);
    Board_Lcd_BusRelease();
    return 1U;
}
