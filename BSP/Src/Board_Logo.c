// Fat-fish logo display for the 160x80 screen. LVGL is not used: the panel is
// written directly with blocking SPI, black background + an 80x80 RGB565 image
// on the left half (0,0)..(80,80) by default; the remaining area stays black.
// The right half of this panel has a hardware stretch, so left is the good half.
// The source is 资料/肥鱼图2.png; generated data is in Board_LogoImage.c
// (Tools/make_fatfish_logo.py).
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
    (void)Board_Lcd_FillScreen(0x0000U);   // black background; only the logo is lit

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
