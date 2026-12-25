// Fat-fish logo display for the half-working 160x80 screen. LVGL is not used:
// the panel is written directly with blocking SPI, one 80x80 RGB565 logo per
// half-screen. The source is the front view of 资料/肥鱼图.png; the generated
// image data is in Board_LogoImage.c (Tools/make_fatfish_logo.py).
#include "Board_Logo.h"
#include "Board_LogoImage.h"
#include "Board_Config.h"
#include "Board_Lcd.h"

static void Board_Logo_DrawSide(uint8_t side)
{
    uint16_t x = (side == 0U) ? 0U : (uint16_t)BOARD_LOGO_IMAGE_WIDTH;

    (void)Board_Lcd_DrawImage(x, 0U, BOARD_LOGO_IMAGE_WIDTH, BOARD_LOGO_IMAGE_HEIGHT,
                              board_logo_rgb565);
}

void Board_Logo_Show(uint8_t side)
{
    Board_Lcd_Init();              // panel init + backlight on
    Board_Lcd_SetBacklight(0U);    // keep the panel dark while the GRAM is cleared
    (void)Board_Lcd_FillScreen(0xFFFFU);   // white background for the logo card

    if ((side == 0U) || (side == 2U))
    {
        Board_Logo_DrawSide(0U);
    }
    if ((side == 1U) || (side == 2U))
    {
        Board_Logo_DrawSide(1U);
    }

    Board_Lcd_SetBacklight(1U);
}

void Board_Logo_ShowDefault(void)
{
    Board_Logo_Show((uint8_t)BOARD_LOGO_SIDE);
}
