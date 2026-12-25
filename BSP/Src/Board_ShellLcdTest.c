// LCD diagnostic shell command (`lcdtest`): full-screen solid colours, colour
// bars, checkerboard and SPI prescaler switching. Used to separate panel/FPC/
// backlight damage from SPI timing or LVGL partial-refresh problems.
#include "Board_Shell.h"
#include "Board_Lcd.h"
#include "Board_Lvgl.h"
#include "shell.h"
#include <stdlib.h>
#include <string.h>

static int Lcd_ParseColor(const char *text, uint16_t *color)
{
    if ((text == NULL) || (color == NULL))
    {
        return 0;
    }
    if (strcmp(text, "white") == 0)   { *color = 0xFFFFU; return 1; }
    if (strcmp(text, "black") == 0)   { *color = 0x0000U; return 1; }
    if (strcmp(text, "red") == 0)     { *color = 0xF800U; return 1; }
    if (strcmp(text, "green") == 0)   { *color = 0x07E0U; return 1; }
    if (strcmp(text, "blue") == 0)    { *color = 0x001FU; return 1; }
    if (strcmp(text, "yellow") == 0)  { *color = 0xFFE0U; return 1; }
    if (strcmp(text, "cyan") == 0)    { *color = 0x07FFU; return 1; }
    if (strcmp(text, "magenta") == 0) { *color = 0xF81FU; return 1; }
    if (strcmp(text, "gray") == 0)    { *color = 0x8410U; return 1; }

    {
        char *end = NULL;
        unsigned long value = strtoul(text, &end, 0);
        if ((end != NULL) && (*end == '\0') && (value <= 0xFFFFUL))
        {
            *color = (uint16_t)value;
            return 1;
        }
    }
    return 0;
}

static void Lcd_Usage(Shell *shell)
{
    shellPrint(shell,
               "lcdtest fill <white|black|red|green|blue|yellow|cyan|magenta|gray|0xRRRR>\r\n"
               "lcdtest bars | checker | init | resume\r\n"
               "lcdtest speed <2|4|8|16>   (SPI1 prescaler, /2=42MHz)\r\n"
               "Note: fill/bars/checker/init pause LVGL; use 'lcdtest resume' to restore UI.\r\n");
}

static int Shell_CmdLcdTest(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();

    if (argc < 2)
    {
        Lcd_Usage(shell);
        return 0;
    }

    if ((strcmp(argv[1], "fill") == 0) && (argc >= 3))
    {
        uint16_t color = 0;
        if (!Lcd_ParseColor(argv[2], &color))
        {
            shellPrint(shell, "lcdtest: unknown color '%s'\r\n", argv[2]);
            return -1;
        }
        Board_Lvgl_SetPaused(1U);
        if (Board_Lcd_FillScreen(color))
        {
            shellPrint(shell, "lcdtest: fill 0x%04X OK (LVGL paused; 'lcdtest resume' to restore)\r\n",
                       (unsigned)color);
        }
        else
        {
            shellPrint(shell, "lcdtest: fill 0x%04X FAIL\r\n", (unsigned)color);
        }
        return 0;
    }

    if (strcmp(argv[1], "bars") == 0)
    {
        Board_Lvgl_SetPaused(1U);
        shellPrint(shell, "lcdtest: bars %s\r\n", Board_Lcd_DrawColorBars() ? "OK" : "FAIL");
        return 0;
    }

    if (strcmp(argv[1], "checker") == 0)
    {
        Board_Lvgl_SetPaused(1U);
        shellPrint(shell, "lcdtest: checker %s\r\n", Board_Lcd_DrawCheckerboard() ? "OK" : "FAIL");
        return 0;
    }

    if (strcmp(argv[1], "init") == 0)
    {
        Board_Lvgl_SetPaused(1U);
        Board_Lcd_Init();
        shellPrint(shell, "lcdtest: panel re-init done (LVGL paused)\r\n");
        return 0;
    }

    if (strcmp(argv[1], "resume") == 0)
    {
        Board_Lvgl_Resume();
        shellPrint(shell, "lcdtest: LVGL resumed\r\n");
        return 0;
    }

    if ((strcmp(argv[1], "speed") == 0) && (argc >= 3))
    {
        unsigned long div = strtoul(argv[2], NULL, 0);
        if ((div != 2UL) && (div != 4UL) && (div != 8UL) && (div != 16UL))
        {
            shellPrint(shell, "lcdtest: speed must be 2, 4, 8 or 16\r\n");
            return -1;
        }
        Board_Lvgl_SetPaused(1U);
        if (Board_Lcd_SetSpiPrescaler((uint8_t)div))
        {
            shellPrint(shell, "lcdtest: SPI1 prescaler /%lu (%s MHz) OK\r\n",
                       div, (div == 2UL) ? "42" : (div == 4UL) ? "21" :
                            (div == 8UL) ? "10.5" : "5.25");
        }
        else
        {
            shellPrint(shell, "lcdtest: speed %lu FAIL\r\n", div);
        }
        return 0;
    }

    Lcd_Usage(shell);
    return 0;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    lcdtest, Shell_CmdLcdTest, LCD test patterns and SPI speed diagnostic);
