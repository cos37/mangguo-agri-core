#ifndef BOARD_SHELL_FS_H
#define BOARD_SHELL_FS_H

#include "shell.h"

// LetterShell FatFs file commands + line editor. The commands self-register
// with SHELL_EXPORT_CMD in Board_ShellFs.c; the handlers are declared here so
// the host-side test harness (Test/shell_fs) can call them directly.
//
// Editor capacity is fixed (no malloc): 64 lines x 100 bytes/line.
// Line length is counted in bytes (LF/CR not counted); UTF-8 CJK is 3 bytes
// per character, so roughly 33 CJK characters fit on one line.
#define BOARD_SHELLFS_EDIT_MAX_LINES    64U
#define BOARD_SHELLFS_EDIT_LINE_CHARS   100U

int Board_ShellFs_CmdMkdir(int argc, char *argv[]);
int Board_ShellFs_CmdTouch(int argc, char *argv[]);
int Board_ShellFs_CmdCat(int argc, char *argv[]);
int Board_ShellFs_CmdWrite(int argc, char *argv[]);
int Board_ShellFs_CmdAppend(int argc, char *argv[]);
int Board_ShellFs_CmdPwd(int argc, char *argv[]);
int Board_ShellFs_CmdEdit(int argc, char *argv[]);

#endif /* BOARD_SHELL_FS_H */
