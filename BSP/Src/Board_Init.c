#include "Board_Init.h"
#include "Board_Lcd.h"
#include "Board_Sd.h"
#include "main.h"

void Board_EarlyInit(void)
{
    // CubeMX calls MX_DMA_Init() after some peripheral MspInit functions in
    // this project. DMA2 must be clocked before HAL_DMA_Init() touches its
    // registers, so enable the clock here.
    __HAL_RCC_DMA2_CLK_ENABLE();

    Board_Lcd_EarlyInit();
    Board_Sd_EarlyInit();
}
