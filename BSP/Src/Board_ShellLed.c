#include "Board_Shell.h"
#include "Board_Led.h"
#include "shell.h"
#include <string.h>

static int Shell_CmdLed(int argc, char **argv)
{
    Shell *shell = Board_Shell_Get();
    const char *verb = (argc >= 2) ? argv[1] : "status";

    if (strcmp(verb, "on") == 0)
    {
        Board_Led_Set(1U);
        shellPrint(shell, "led: ON\r\n");
        return 0;
    }
    if (strcmp(verb, "off") == 0)
    {
        Board_Led_Set(0U);
        shellPrint(shell, "led: OFF\r\n");
        return 0;
    }
    if (strcmp(verb, "toggle") == 0)
    {
        Board_Led_Toggle();
        shellPrint(shell, "led: %s\r\n", (Board_Led_IsOn() != 0U) ? "ON" : "OFF");
        return 0;
    }
    if ((strcmp(verb, "status") == 0) || (strcmp(verb, "help") == 0))
    {
        shellPrint(shell,
                   "led: %s (KEY1 toggle, KEY2 on, KEY3 off)\r\n",
                   (Board_Led_IsOn() != 0U) ? "ON" : "OFF");
        return 0;
    }
    shellPrint(shell, "usage: led [on|off|toggle|status]\r\n");
    return -1;
}

SHELL_EXPORT_CMD(
    SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
    led, Shell_CmdLed, "LED2 on/off/toggle/status; KEY1 toggle KEY2 on KEY3 off");
