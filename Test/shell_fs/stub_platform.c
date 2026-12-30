/* Host-side stand-ins for the firmware services Board_ShellFs.c touches:
 * LetterShell read/write callbacks, Board_Shell_Get(), Board_Storage_IsMounted()
 * and Board_Sd_IsReady(). Output is captured in memory; editor input is fed
 * from a scripted byte string. */
#include "stub_console.h"
#include "stub_fs.h"
#include "shell.h"
#include "Board_Shell.h"
#include "Board_Storage.h"
#include "Board_Sd.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define STUB_OUT_MAX 65536U

static Shell s_shell;
static char s_out[STUB_OUT_MAX];
static size_t s_out_len = 0U;
static const char *s_in = NULL;
static size_t s_in_len = 0U;
static size_t s_in_pos = 0U;

static signed short Stub_Read(char *data, unsigned short len)
{
    size_t n;

    if ((data == NULL) || (len == 0U) || (s_in == NULL) || (s_in_pos >= s_in_len))
    {
        return 0;
    }
    n = s_in_len - s_in_pos;
    if (n > (size_t)len)
    {
        n = (size_t)len;
    }
    memcpy(data, &s_in[s_in_pos], n);
    s_in_pos += n;
    return (signed short)n;
}

static signed short Stub_Write(char *data, unsigned short len)
{
    size_t n = (size_t)len;

    if ((data == NULL) || (len == 0U))
    {
        return 0;
    }
    if ((s_out_len + n) >= STUB_OUT_MAX)
    {
        n = (STUB_OUT_MAX - 1U) - s_out_len;
    }
    if (n > 0U)
    {
        memcpy(&s_out[s_out_len], data, n);
        s_out_len += n;
        s_out[s_out_len] = '\0';
    }
    return (signed short)len;
}

void StubConsole_Init(void)
{
    memset(&s_shell, 0, sizeof(s_shell));
    s_shell.read = Stub_Read;
    s_shell.write = Stub_Write;
    s_out_len = 0U;
    s_out[0] = '\0';
}

void StubConsole_Reset(const char *input)
{
    StubConsole_Init();
    StubConsole_SetInput(input);
}

void StubConsole_SetInput(const char *input)
{
    s_in = input;
    s_in_pos = 0U;
    s_in_len = (input != NULL) ? strlen(input) : 0U;
}

void StubConsole_ClearOutput(void)
{
    s_out_len = 0U;
    s_out[0] = '\0';
}

const char *StubConsole_Output(void)
{
    return s_out;
}

size_t StubConsole_OutputLen(void)
{
    return s_out_len;
}

Shell *Board_Shell_Get(void)
{
    return &s_shell;
}

uint8_t Board_Storage_IsMounted(void)
{
    return (StubFs_IsMounted() != 0) ? 1U : 0U;
}

uint8_t Board_Sd_IsReady(void)
{
    return (StubFs_IsReady() != 0) ? 1U : 0U;
}

void shellPrint(Shell *shell, const char *fmt, ...)
{
    char buf[512];
    va_list args;
    int len;

    if ((shell == NULL) || (shell->write == NULL))
    {
        return;
    }
    va_start(args, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (len <= 0)
    {
        return;
    }
    if (len >= (int)sizeof(buf))
    {
        len = (int)sizeof(buf) - 1;
    }
    (void)shell->write(buf, (unsigned short)len);
}
