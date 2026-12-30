/* Minimal LetterShell surface used by BSP/Src/Board_ShellFs.c.
 * The real shell.h defines a much larger Shell struct and command table;
 * the module only touches shell->read / shell->write, and the test harness
 * calls the command handlers directly. */
#ifndef STUB_SHELL_H
#define STUB_SHELL_H

#define SHELL_CMD_PERMISSION(permission)    (permission)
#define SHELL_CMD_TYPE(type)                ((type) << 8)
#define SHELL_TYPE_CMD_MAIN                 0
#define SHELL_CMD_DISABLE_RETURN            (1 << 13)

/* Keep the trailing semicolon after SHELL_EXPORT_CMD(...) legal at file scope. */
#define SHELL_EXPORT_CMD(attr, name, func, desc) extern int shell_export_##name

typedef struct shell_def
{
    signed short (*read)(char *, unsigned short);
    signed short (*write)(char *, unsigned short);
} Shell;

void shellPrint(Shell *shell, const char *fmt, ...);

#endif /* STUB_SHELL_H */
