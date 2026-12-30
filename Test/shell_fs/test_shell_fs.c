/* Host-side functional tests for BSP/Src/Board_ShellFs.c.
 * Compiles the real shell FS module against an in-memory FatFs stub and a
 * scripted LetterShell console. Run: mingw32-make -C Test/shell_fs
 */
#include "Board_ShellFs.h"
#include "Board_Shell.h"
#include "stub_console.h"
#include "stub_fs.h"
#include <stdio.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

static void check_cond(int ok, const char *what, int line)
{
    if (ok)
    {
        g_pass++;
    }
    else
    {
        g_fail++;
        printf("FAIL test_shell_fs.c:%d: %s\n", line, what);
    }
}

static int out_has(const char *needle)
{
    return (strstr(StubConsole_Output(), needle) != NULL) ? 1 : 0;
}

static int out_count(const char *needle)
{
    const char *p = StubConsole_Output();
    size_t n = strlen(needle);
    int count = 0;

    if (n == 0U)
    {
        return 0;
    }
    while ((p = strstr(p, needle)) != NULL)
    {
        count++;
        p += n;
    }
    return count;
}

static void dump_output(void)
{
    size_t len = StubConsole_OutputLen();
    size_t show = (len > 1500U) ? 1500U : len;

    printf("--- captured output (%u bytes%s) ---\n", (unsigned)len,
           (show < len) ? ", first 1500 shown" : "");
    fwrite(StubConsole_Output(), 1U, show, stdout);
    printf("\n--- end output ---\n");
}

static void expect_out_impl(int ok, const char *what, int line)
{
    if (ok)
    {
        g_pass++;
        return;
    }
    g_fail++;
    printf("FAIL test_shell_fs.c:%d: %s\n", line, what);
    dump_output();
}

#define EXPECT_OUT(s)       expect_out_impl(out_has(s), "output has: " s, __LINE__)
#define EXPECT_NO_OUT(s)    expect_out_impl(!out_has(s), "output lacks: " s, __LINE__)
#define EXPECT_OUT_COUNT(s, n) expect_out_impl(out_count(s) == (n), "output count: " s, __LINE__)
#define CHECK(cond)         check_cond((cond) != 0, #cond, __LINE__)

static void expect_file_impl(const char *path, const void *expected, size_t expected_len, int line)
{
    char buf[8192];
    uint32_t len = 0U;

    if (StubFs_ReadAll(path, buf, sizeof(buf), &len) != 0)
    {
        g_fail++;
        printf("FAIL test_shell_fs.c:%d: file %s is missing\n", line, path);
        return;
    }
    if ((len != (uint32_t)expected_len) ||
        ((expected_len > 0U) && (memcmp(buf, expected, expected_len) != 0)))
    {
        uint32_t i;
        g_fail++;
        printf("FAIL test_shell_fs.c:%d: file %s mismatch: got %lu byte(s), want %u\n",
               line, path, (unsigned long)len, (unsigned)expected_len);
        printf("  got : ");
        for (i = 0U; (i < len) && (i < 64U); i++)
        {
            printf("%02X ", (unsigned)(unsigned char)buf[i]);
        }
        printf("\n  want: ");
        for (i = 0U; (i < (uint32_t)expected_len) && (i < 64U); i++)
        {
            printf("%02X ", (unsigned)((const unsigned char *)expected)[i]);
        }
        printf("\n");
        return;
    }
    g_pass++;
}

#define EXPECT_FILE(path, expected) \
    expect_file_impl(path, expected, sizeof(expected) - 1U, __LINE__)
#define EXPECT_FILE_BYTES(path, data, len) \
    expect_file_impl(path, data, (size_t)(len), __LINE__)

static void expect_absent(const char *path, int line)
{
    if (!StubFs_Exists(path))
    {
        g_pass++;
        return;
    }
    g_fail++;
    printf("FAIL test_shell_fs.c:%d: %s should not exist\n", line, path);
}
#define EXPECT_NO_FILE(path) expect_absent(path, __LINE__)

static void expect_dir(const char *path, int line)
{
    if (StubFs_IsDir(path))
    {
        g_pass++;
        return;
    }
    g_fail++;
    printf("FAIL test_shell_fs.c:%d: %s should be a directory\n", line, path);
}
#define EXPECT_DIR(path) expect_dir(path, __LINE__)

static void run_args(int (*fn)(int, char **), int argc, const char **args)
{
    char *av[9];
    int i;

    StubConsole_ClearOutput();
    for (i = 0; i < argc; i++)
    {
        av[i] = (char *)args[i];
    }
    av[argc] = NULL;
    (void)fn(argc, av);
}

#define RUN1(fn, a0) run_args(fn, 1, (const char *[]){a0})
#define RUN2(fn, a0, a1) run_args(fn, 2, (const char *[]){a0, a1})
#define RUN3(fn, a0, a1, a2) run_args(fn, 3, (const char *[]){a0, a1, a2})
#define RUN4(fn, a0, a1, a2, a3) run_args(fn, 4, (const char *[]){a0, a1, a2, a3})
#define RUN5(fn, a0, a1, a2, a3, a4) run_args(fn, 5, (const char *[]){a0, a1, a2, a3, a4})

static void run_edit(const char *path, const char *input)
{
    StubConsole_SetInput(input);
    run_args(Board_ShellFs_CmdEdit, 2, (const char *[]){"edit", path});
    StubConsole_SetInput(NULL);
}

static void fresh(void)
{
    StubFs_Reset();
    StubConsole_Reset(NULL);
}

/* ------------------------------------------------------------------------- */
/* Tests                                                                     */
/* ------------------------------------------------------------------------- */

static void test_mount_guard(void)
{
    fresh();
    StubFs_SetMounted(0);
    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "foo");
    EXPECT_OUT("mkdir: SD volume 0: is not mounted");
    EXPECT_OUT("run 'sdmount'");
    EXPECT_NO_OUT("created");
    EXPECT_NO_FILE("/foo");

    RUN2(Board_ShellFs_CmdTouch, "touch", "a.txt");
    EXPECT_OUT("touch: SD volume 0: is not mounted");
    RUN2(Board_ShellFs_CmdCat, "cat", "a.txt");
    EXPECT_OUT("cat: SD volume 0: is not mounted");
    RUN3(Board_ShellFs_CmdWrite, "write", "a.txt", "x");
    EXPECT_OUT("write: SD volume 0: is not mounted");
    RUN3(Board_ShellFs_CmdAppend, "append", "a.txt", "x");
    EXPECT_OUT("append: SD volume 0: is not mounted");
    RUN1(Board_ShellFs_CmdPwd, "pwd");
    EXPECT_OUT("pwd: SD volume 0: is not mounted");
    run_edit("a.txt", "append x\rquit\r");
    EXPECT_OUT("edit: SD volume 0: is not mounted");
    EXPECT_NO_FILE("/a.txt");

    StubFs_SetMounted(1);
    StubFs_SetReady(0);
    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "bar");
    EXPECT_OUT("mkdir: SD card is not ready (removed?)");
    EXPECT_NO_OUT("created");
    EXPECT_NO_FILE("/bar");
    RUN2(Board_ShellFs_CmdCat, "cat", "bar");
    EXPECT_OUT("cat: SD card is not ready (removed?)");
}

static void test_mkdir(void)
{
    fresh();
    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "notes");
    EXPECT_OUT("mkdir: 'notes' created");
    EXPECT_DIR("/notes");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "notes");
    EXPECT_OUT("mkdir: create 'notes' failed: res=8 (already exists)");
    EXPECT_NO_OUT("mkdir: 'notes' created");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "missing/sub");
    EXPECT_OUT("mkdir: create 'missing/sub' failed: res=5 (path not found)");
    EXPECT_NO_FILE("/missing/sub");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "0:/abs");
    EXPECT_OUT("mkdir: '0:/abs' created");
    EXPECT_DIR("/abs");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "notes/sub");
    EXPECT_OUT("mkdir: 'notes/sub' created");
    EXPECT_DIR("/notes/sub");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "My Long Folder");
    EXPECT_OUT("mkdir: 'My Long Folder' created");
    EXPECT_DIR("/My Long Folder");

    StubFs_PutFile("/file.txt", "x", 1U);
    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "file.txt");
    EXPECT_OUT("mkdir: create 'file.txt' failed: res=8 (already exists)");
    EXPECT_FILE("file.txt", "x");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "");
    EXPECT_OUT("usage: mkdir <dir>");
}

static void test_touch(void)
{
    fresh();
    RUN2(Board_ShellFs_CmdTouch, "touch", "empty.txt");
    EXPECT_OUT("touch: 'empty.txt' created (0 byte(s))");
    CHECK(StubFs_Exists("/empty.txt"));
    CHECK(StubFs_Size("/empty.txt") == 0U);

    StubFs_PutFile("/keep.txt", "abc", 3U);
    RUN2(Board_ShellFs_CmdTouch, "touch", "keep.txt");
    EXPECT_OUT("touch: 'keep.txt' already exists (3 byte(s)); unchanged");
    EXPECT_FILE("keep.txt", "abc");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "notes");
    RUN2(Board_ShellFs_CmdTouch, "touch", "notes");
    EXPECT_OUT("touch: 'notes' is a directory");

    RUN2(Board_ShellFs_CmdTouch, "touch", "missing/a.txt");
    EXPECT_OUT("touch: stat 'missing/a.txt' failed: res=5 (path not found)");

    RUN2(Board_ShellFs_CmdTouch, "touch", "My Long Note.txt");
    EXPECT_OUT("touch: 'My Long Note.txt' created (0 byte(s))");
    EXPECT_FILE("My Long Note.txt", "");

    RUN2(Board_ShellFs_CmdTouch, "touch", "");
    EXPECT_OUT("usage: touch <file>");
}

static void test_pwd_and_cwd(void)
{
    fresh();
    RUN1(Board_ShellFs_CmdPwd, "pwd");
    EXPECT_OUT("pwd: 0:/\r\n");

    StubFs_AddDir("/notes");
    CHECK(StubFs_SetCwd("/notes") == 0);
    RUN1(Board_ShellFs_CmdPwd, "pwd");
    EXPECT_OUT("pwd: 0:/notes\r\n");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "sub");
    EXPECT_OUT("mkdir: 'sub' created");
    EXPECT_DIR("/notes/sub");

    RUN2(Board_ShellFs_CmdTouch, "touch", "a.txt");
    EXPECT_OUT("touch: 'a.txt' created");
    CHECK(StubFs_Exists("/notes/a.txt"));

    RUN3(Board_ShellFs_CmdWrite, "write", "a.txt", "hello");
    EXPECT_OUT("write: 'a.txt' overwritten, 7 byte(s)");
    EXPECT_FILE("/notes/a.txt", "hello\r\n");

    RUN2(Board_ShellFs_CmdCat, "cat", "a.txt");
    EXPECT_OUT("hello\r\n");
    EXPECT_NO_OUT("failed");

    RUN2(Board_ShellFs_CmdCat, "cat", "/notes/a.txt");
    EXPECT_OUT("hello\r\n");

    RUN2(Board_ShellFs_CmdCat, "cat", "0:/notes/a.txt");
    EXPECT_OUT("hello\r\n");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "../top");
    EXPECT_OUT("mkdir: '../top' created");
    EXPECT_DIR("/top");

    RUN2(Board_ShellFs_CmdTouch, "touch", "sub/b.txt");
    EXPECT_OUT("touch: 'sub/b.txt' created");
    CHECK(StubFs_Exists("/notes/sub/b.txt"));

    StubFs_FailGetCwd(FR_DISK_ERR, 0);
    RUN1(Board_ShellFs_CmdPwd, "pwd");
    EXPECT_OUT("pwd: get cwd failed: res=1 (disk I/O error)");
    EXPECT_OUT("SD card/mount problem");
}

static void test_write(void)
{
    fresh();
    RUN4(Board_ShellFs_CmdWrite, "write", "a.txt", "hello", "world");
    EXPECT_OUT("write: 'a.txt' created, 13 byte(s) (text + CRLF)");
    EXPECT_FILE("a.txt", "hello world\r\n");

    RUN3(Board_ShellFs_CmdWrite, "write", "a.txt", "new");
    EXPECT_OUT("write: 'a.txt' overwritten, 5 byte(s) (text + CRLF)");
    EXPECT_FILE("a.txt", "new\r\n");

    RUN2(Board_ShellFs_CmdWrite, "write", "a.txt");
    EXPECT_OUT("write: 'a.txt' truncated, empty (0 byte(s))");
    EXPECT_FILE("a.txt", "");

    RUN3(Board_ShellFs_CmdWrite, "write", "sp.txt", "  lead");
    EXPECT_FILE("sp.txt", "  lead\r\n");

    RUN3(Board_ShellFs_CmdWrite, "write", "My Note.txt", "hi");
    EXPECT_OUT("write: 'My Note.txt' created, 4 byte(s)");
    EXPECT_FILE("/My Note.txt", "hi\r\n");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "dir");
    RUN3(Board_ShellFs_CmdWrite, "write", "dir", "x");
    EXPECT_OUT("write: 'dir' is a directory");

    RUN3(Board_ShellFs_CmdWrite, "write", "nodir/x.txt", "x");
    EXPECT_OUT("write: stat 'nodir/x.txt' failed: res=5 (path not found)");

    RUN2(Board_ShellFs_CmdWrite, "write", "");
    EXPECT_OUT("usage: write <file>");

    RUN1(Board_ShellFs_CmdWrite, "write");
    EXPECT_OUT("usage: write <file>");
}

static void test_append(void)
{
    fresh();
    StubFs_PutFile("/n.txt", "abc", 3U);
    RUN3(Board_ShellFs_CmdAppend, "append", "n.txt", "def");
    EXPECT_OUT("append: 'n.txt' appended, +7 byte(s), now 10 byte(s)");
    EXPECT_FILE("n.txt", "abc\r\ndef\r\n");

    RUN3(Board_ShellFs_CmdAppend, "append", "n.txt", "ghi");
    EXPECT_OUT("append: 'n.txt' appended, +5 byte(s), now 15 byte(s)");
    EXPECT_FILE("n.txt", "abc\r\ndef\r\nghi\r\n");

    RUN3(Board_ShellFs_CmdAppend, "append", "new.txt", "first");
    EXPECT_OUT("append: 'new.txt' created, +7 byte(s), now 7 byte(s)");
    EXPECT_FILE("new.txt", "first\r\n");

    RUN2(Board_ShellFs_CmdAppend, "append", "new.txt");
    EXPECT_OUT("append: 'new.txt' appended, +2 byte(s), now 9 byte(s)");
    EXPECT_FILE("new.txt", "first\r\n\r\n");

    StubFs_PutFile("/empty.txt", "", 0U);
    RUN2(Board_ShellFs_CmdAppend, "append", "empty.txt");
    EXPECT_OUT("append: 'empty.txt' appended, +2 byte(s), now 2 byte(s)");
    EXPECT_FILE("empty.txt", "\r\n");

    StubFs_PutFile("/mac.txt", "x\r", 2U);
    RUN3(Board_ShellFs_CmdAppend, "append", "mac.txt", "y");
    EXPECT_FILE("mac.txt", "x\ry\r\n");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "dir");
    RUN3(Board_ShellFs_CmdAppend, "append", "dir", "x");
    EXPECT_OUT("append: 'dir' is a directory");

    RUN3(Board_ShellFs_CmdAppend, "append", "nodir/x.txt", "x");
    EXPECT_OUT("append: stat 'nodir/x.txt' failed: res=5 (path not found)");

    RUN1(Board_ShellFs_CmdAppend, "append");
    EXPECT_OUT("usage: append <file>");
}

static void test_cat_text(void)
{
    fresh();
    StubFs_PutFile("/c.txt", "line1\r\nline2\nline3\rline4", 24U);
    RUN2(Board_ShellFs_CmdCat, "cat", "c.txt");
    EXPECT_OUT("line1\r\nline2\r\nline3\r\nline4\r\n");
    CHECK(StubConsole_OutputLen() == 28U);

    StubFs_PutFile("/lf.txt", "abc\n", 4U);
    RUN2(Board_ShellFs_CmdCat, "cat", "lf.txt");
    CHECK(strcmp(StubConsole_Output(), "abc\r\n") == 0);

    StubFs_PutFile("/cr.txt", "abc\r", 4U);
    RUN2(Board_ShellFs_CmdCat, "cat", "cr.txt");
    CHECK(strcmp(StubConsole_Output(), "abc\r\n") == 0);

    StubFs_PutFile("/nonl.txt", "abc", 3U);
    RUN2(Board_ShellFs_CmdCat, "cat", "nonl.txt");
    CHECK(strcmp(StubConsole_Output(), "abc\r\n") == 0);

    StubFs_PutFile("/nl.txt", "\r\n", 2U);
    RUN2(Board_ShellFs_CmdCat, "cat", "nl.txt");
    CHECK(strcmp(StubConsole_Output(), "\r\n") == 0);

    /* Alias `read` maps to the same handler; the harness calls it directly. */
    RUN2(Board_ShellFs_CmdCat, "read", "c.txt");
    EXPECT_OUT("line1\r\nline2\r\nline3\r\nline4\r\n");
}

static void test_cat_ctrl_and_errors(void)
{
    static const unsigned char data[] = {
        'a', '\t', 'b', 0x01, 'c', 0x7F, 'd', 0x00, 'e', 0x1B, 'f'
    };
    fresh();
    StubFs_PutFile("/bin.txt", data, (uint32_t)sizeof(data));
    RUN2(Board_ShellFs_CmdCat, "cat", "bin.txt");
    EXPECT_OUT("a\tb.c.d.e.f\r\n");

    StubFs_PutFile("/empty.txt", "", 0U);
    RUN2(Board_ShellFs_CmdCat, "cat", "empty.txt");
    EXPECT_OUT("cat: 'empty.txt' is empty (0 byte(s))");

    RUN2(Board_ShellFs_CmdCat, "cat", "missing.txt");
    EXPECT_OUT("cat: stat 'missing.txt' failed: res=4 (file not found)");

    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "d");
    RUN2(Board_ShellFs_CmdCat, "cat", "d");
    EXPECT_OUT("cat: 'd' is a directory");

    RUN2(Board_ShellFs_CmdCat, "cat", "");
    EXPECT_OUT("usage: cat <file>");

    RUN1(Board_ShellFs_CmdCat, "cat");
    EXPECT_OUT("usage: cat <file>");

    StubFs_FailStat(FR_DISK_ERR, 0);
    RUN2(Board_ShellFs_CmdCat, "cat", "missing.txt");
    EXPECT_OUT("cat: stat 'missing.txt' failed: res=1 (disk I/O error)");

    StubFs_PutFile("/r.txt", "abcdef", 6U);
    StubFs_FailRead(FR_DISK_ERR, 0);
    RUN2(Board_ShellFs_CmdCat, "cat", "r.txt");
    EXPECT_OUT("cat: read 'r.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("SD card/mount problem");

    StubFs_FailClose(FR_DISK_ERR, 0);
    RUN2(Board_ShellFs_CmdCat, "cat", "r.txt");
    EXPECT_OUT("cat: close 'r.txt' failed: res=1 (disk I/O error)");

    StubFs_FailOpen(FR_DISK_ERR, 0);
    RUN2(Board_ShellFs_CmdCat, "cat", "r.txt");
    EXPECT_OUT("cat: open 'r.txt' failed: res=1 (disk I/O error)");
}

static void test_cat_limits(void)
{
    char big[9000];
    fresh();
    memset(big, 'A', sizeof(big));
    StubFs_PutFile("/big.txt", big, (uint32_t)sizeof(big));

    RUN2(Board_ShellFs_CmdCat, "cat", "big.txt");
    EXPECT_OUT("cat: 'big.txt' is 9000 byte(s); shown 2048 (limit 2048; use 'cat <file> <max>', cap 8192)");
    EXPECT_OUT_COUNT("A", 2048);
    /* 2048 A + CRLF + the note line. */
    CHECK(out_has("shown 2048"));

    RUN3(Board_ShellFs_CmdCat, "cat", "big.txt", "100");
    EXPECT_OUT("shown 100 (limit 100; use 'cat <file> <max>', cap 8192)");
    EXPECT_OUT_COUNT("A", 100);

    RUN3(Board_ShellFs_CmdCat, "cat", "big.txt", "99999");
    EXPECT_OUT("shown 8192 (limit 8192; use 'cat <file> <max>', cap 8192)");
    EXPECT_OUT_COUNT("A", 8192);

    RUN3(Board_ShellFs_CmdCat, "cat", "big.txt", "0");
    EXPECT_OUT("cat: invalid max '0' (expected 1..8192)");
    RUN3(Board_ShellFs_CmdCat, "cat", "big.txt", "abc");
    EXPECT_OUT("cat: invalid max 'abc' (expected 1..8192)");
    RUN3(Board_ShellFs_CmdCat, "cat", "big.txt", "-1");
    EXPECT_OUT("cat: invalid max '-1' (expected 1..8192)");

    /* max larger than the file: no truncation note */
    StubFs_PutFile("/small.txt", "xyz", 3U);
    RUN3(Board_ShellFs_CmdCat, "cat", "small.txt", "100");
    EXPECT_NO_OUT("shown");
    CHECK(strcmp(StubConsole_Output(), "xyz\r\n") == 0);
}

static void test_write_append_failures(void)
{
    fresh();
    StubFs_FailOpen(FR_DISK_ERR, 0);
    RUN3(Board_ShellFs_CmdWrite, "write", "a.txt", "x");
    EXPECT_OUT("write: open 'a.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("SD card/mount problem");
    EXPECT_NO_FILE("/a.txt");

    StubFs_SetCapacity(3U);
    RUN3(Board_ShellFs_CmdWrite, "write", "a.txt", "abcdef");
    EXPECT_OUT("write: store 'a.txt' failed: res=7 (access denied or disk full)");
    EXPECT_OUT("write: 'a.txt' may be partial/truncated now");
    EXPECT_FILE("a.txt", "abc");

    /* append to an existing file when only 2 bytes of space remain:
     * separator CRLF fits, the new text does not; original bytes are intact. */
    StubFs_SetCapacity(4U);
    StubFs_PutFile("/ap.txt", "ab", 2U);
    RUN3(Board_ShellFs_CmdAppend, "append", "ap.txt", "xy");
    EXPECT_OUT("append: store 'ap.txt' failed: res=7 (access denied or disk full)");
    EXPECT_OUT("append: 'ap.txt' may be partial; original 2 byte(s) are not overwritten");
    EXPECT_FILE("ap.txt", "ab\r\n");

    StubFs_PutFile("/rd.txt", "ab", 2U);
    StubFs_FailRead(FR_DISK_ERR, 0);
    RUN3(Board_ShellFs_CmdAppend, "append", "rd.txt", "xy");
    EXPECT_OUT("append: seek/read 'rd.txt' failed: res=1 (disk I/O error)");
    EXPECT_FILE("rd.txt", "ab");

    StubFs_FailOpen(FR_DISK_ERR, 0);
    RUN3(Board_ShellFs_CmdAppend, "append", "new.txt", "x");
    EXPECT_OUT("append: open 'new.txt' failed: res=1 (disk I/O error)");
    EXPECT_NO_FILE("/new.txt");

    /* mkdir failure carries the SD hint too. */
    StubFs_FailMkdir(FR_DISK_ERR, 0);
    RUN2(Board_ShellFs_CmdMkdir, "mkdir", "md");
    EXPECT_OUT("mkdir: create 'md' failed: res=1 (disk I/O error)");
    EXPECT_OUT("SD card/mount problem");
    EXPECT_NO_FILE("/md");
}

static void test_edit_new_save(void)
{
    fresh();
    run_edit("note.txt",
             "append first line\r\n"
             "append second line\r"
             "show\r"
             "save\r"
             "quit\r\n");
    EXPECT_OUT("edit: new file 'note.txt' (buffer empty; created on 'save')");
    EXPECT_OUT("edit: appended line 1 (10 char(s); unsaved)");
    EXPECT_OUT("edit: appended line 2 (11 char(s); unsaved)");
    EXPECT_OUT("edit: 2 line(s) [modified]");
    EXPECT_OUT(" 1: first line\r\n");
    EXPECT_OUT(" 2: second line\r\n");
    EXPECT_OUT("edit: saved 2 line(s), 25 byte(s) to 'note.txt'");
    EXPECT_OUT("edit: quit\r\n");
    EXPECT_NO_OUT("discarded");
    EXPECT_OUT("edit*> ");
    EXPECT_FILE("note.txt", "first line\r\nsecond line\r\n");
}

static void test_edit_modify(void)
{
    fresh();
    StubFs_PutFile("/e.txt", "alpha\r\nbeta\r\ngamma\r\n", 20U);
    run_edit("e.txt",
             "insert 2 inserted\r"
             "add tail\r"
             "set 1 ALPHA\r"
             "del 4\r"
             "show\r"
             "save\r"
             "quit\r");
    EXPECT_OUT("edit: 'e.txt' loaded: 3 line(s), 20 byte(s)");
    EXPECT_OUT("edit: inserted at line 2 (8 char(s); unsaved)");
    EXPECT_OUT("edit: appended line 5 (4 char(s); unsaved)");
    EXPECT_OUT("edit: line 1 updated (5 char(s); unsaved)");
    EXPECT_OUT("edit: deleted line 4 (4 line(s) left; unsaved)");
    EXPECT_OUT(" 1: ALPHA\r\n 2: inserted\r\n 3: beta\r\n 4: tail\r\n");
    EXPECT_OUT("edit: saved 4 line(s), 29 byte(s) to 'e.txt'");
    EXPECT_OUT("edit: quit\r\n");
    EXPECT_NO_OUT("discarded");
    EXPECT_FILE("e.txt", "ALPHA\r\ninserted\r\nbeta\r\ntail\r\n");
}

static void test_edit_discard(void)
{
    fresh();
    StubFs_PutFile("/orig.txt", "keep\r\n", 6U);
    run_edit("orig.txt", "append lost\rquit\r");
    EXPECT_OUT("edit: 'orig.txt' loaded: 1 line(s), 6 byte(s)");
    EXPECT_OUT("edit: quit, unsaved changes discarded; 'orig.txt' unchanged on disk");
    EXPECT_FILE("orig.txt", "keep\r\n");

    run_edit("never.txt", "append x\rcancel\r");
    EXPECT_OUT("edit: new file 'never.txt' (buffer empty; created on 'save')");
    EXPECT_OUT("edit: quit, unsaved changes discarded; 'never.txt' unchanged on disk");
    EXPECT_NO_FILE("/never.txt");

    /* Save then quit must not print the discard warning. */
    run_edit("saved.txt", "append ok\rsave\rquit\r");
    EXPECT_OUT("edit: saved 1 line(s), 4 byte(s) to 'saved.txt'");
    EXPECT_OUT("edit: quit\r\n");
    EXPECT_NO_OUT("discarded");
    EXPECT_FILE("saved.txt", "ok\r\n");

    /* Explicit `save` on an empty new buffer creates a zero-byte file. */
    run_edit("empty_new.txt", "save\rquit\r");
    EXPECT_OUT("edit: saved 0 line(s), 0 byte(s) to 'empty_new.txt'");
    EXPECT_OUT("edit: quit\r\n");
    CHECK(StubFs_Exists("/empty_new.txt"));
    CHECK(StubFs_Size("/empty_new.txt") == 0U);
}

static void test_edit_aliases_errors(void)
{
    fresh();
    run_edit("x.txt",
             "a one\r"
             "i 2 two\r"
             "list\r"
             "replace 1 ONE\r"
             "d 3\r"
             "?\r"
             "unknown\r"
             "q\r");
    EXPECT_OUT(" 1: one\r\n 2: two\r\n");
    EXPECT_OUT("edit: inserted at line 2 (3 char(s); unsaved)");
    EXPECT_OUT("edit: line 1 updated (3 char(s); unsaved)");
    EXPECT_OUT("edit: del line must be 1..2");
    EXPECT_OUT("edit commands (line numbers are 1-based):");
    EXPECT_OUT("insert <n> <text>");
    EXPECT_OUT("edit: unknown command 'unknown' (try 'help')");
    EXPECT_OUT("edit: quit, unsaved changes discarded; 'x.txt' unchanged on disk");
    EXPECT_NO_FILE("/x.txt");

    /* range / parse errors on an empty buffer */
    run_edit("r.txt",
             "insert 0 x\r"
             "insert 2 x\r"
             "set 1 x\r"
             "del 1\r"
             "set 3x y\r"
             "insert abc\r"
             "quit\r");
    EXPECT_OUT("edit: insert line must be 1..1");
    EXPECT_OUT("edit: set line must be 1..0");
    EXPECT_OUT("edit: del line must be 1..0");
    EXPECT_OUT("edit: usage: set <n> <text>");
    EXPECT_OUT("edit: usage: insert <n> <text>");
    EXPECT_OUT("edit: quit\r\n");
    EXPECT_NO_FILE("/r.txt");

    /* clear a line with `set n` without text; preserve leading spaces. */
    StubFs_PutFile("/b.txt", "base\r\n", 6U);
    run_edit("b.txt",
             "set 1\r"
             "insert 1   lead\r"
             "set 2  two spaces\r"
             "append\r"
             "show\r"
             "save\r"
             "quit\r");
    EXPECT_OUT(" 1:   lead\r\n");
    EXPECT_OUT(" 2:  two spaces\r\n");
    EXPECT_OUT(" 3: \r\n");
    EXPECT_OUT("edit: saved 3 line(s), 23 byte(s) to 'b.txt'");
    EXPECT_FILE("b.txt", "  lead\r\n two spaces\r\n\r\n");
}

static void test_edit_load_variants(void)
{
    fresh();
    StubFs_PutFile("/mix.txt", "a\r\nb\nc\rd", 8U);
    run_edit("mix.txt", "show\rsave\rquit\r");
    EXPECT_OUT("edit: 'mix.txt' loaded: 4 line(s), 8 byte(s)");
    EXPECT_OUT(" 1: a\r\n 2: b\r\n 3: c\r\n 4: d\r\n");
    EXPECT_OUT("edit: saved 4 line(s), 12 byte(s) to 'mix.txt'");
    EXPECT_FILE("mix.txt", "a\r\nb\r\nc\r\nd\r\n");

    StubFs_PutFile("/crlf.txt", "\r\n", 2U);
    run_edit("crlf.txt", "show\rsave\rquit\r");
    EXPECT_OUT("edit: 'crlf.txt' loaded: 1 line(s), 2 byte(s)");
    EXPECT_OUT(" 1: \r\n");
    EXPECT_FILE("crlf.txt", "\r\n");

    StubFs_PutFile("/zero.txt", "", 0U);
    run_edit("zero.txt", "show\rappend z\rsave\rquit\r");
    EXPECT_OUT("edit: 'zero.txt' loaded: 0 line(s), 0 byte(s)");
    EXPECT_OUT("  (empty buffer)");
    EXPECT_OUT("edit: saved 1 line(s), 3 byte(s) to 'zero.txt'");
    EXPECT_FILE("zero.txt", "z\r\n");

    StubFs_PutFile("/tab.txt", "a\tb", 3U);
    run_edit("tab.txt", "show\rsave\rquit\r");
    EXPECT_OUT(" 1: a\tb\r\n");
    EXPECT_FILE("tab.txt", "a\tb\r\n");

    /* Edit a file in a subdirectory via cwd-relative path. */
    StubFs_AddDir("/notes");
    CHECK(StubFs_SetCwd("/notes") == 0);
    StubFs_PutFile("rel.txt", "r\r\n", 3U);
    run_edit("rel.txt", "append s\rsave\rquit\r");
    EXPECT_OUT("edit: 'rel.txt' loaded: 1 line(s), 3 byte(s)");
    EXPECT_FILE("/notes/rel.txt", "r\r\ns\r\n");
}

static void test_edit_capacity(void)
{
    char buf[8192];
    char input[4096];
    size_t pos;
    uint32_t i;

    /* 65-line file is refused, not truncated. */
    fresh();
    pos = 0U;
    for (i = 0U; i < 65U; i++)
    {
        pos += (size_t)snprintf(&buf[pos], sizeof(buf) - pos, "L%02u\r\n", (unsigned)i);
    }
    StubFs_PutFile("/big.txt", buf, (uint32_t)pos);
    run_edit("big.txt", "");
    EXPECT_OUT("edit: file has more than 64 lines; editor holds 64 lines x 100 chars");
    EXPECT_NO_OUT("loaded:");
    EXPECT_NO_OUT("edit> ");
    CHECK(StubFs_Size("/big.txt") == (uint32_t)pos);

    /* A line longer than 100 chars is refused. */
    pos = (size_t)snprintf(buf, sizeof(buf), "ok\r\n");
    memset(&buf[pos], 'x', 101U);
    pos += 101U;
    buf[pos++] = '\r';
    buf[pos++] = '\n';
    StubFs_PutFile("/long.txt", buf, (uint32_t)pos);
    run_edit("long.txt", "");
    EXPECT_OUT("edit: line 2 is longer than 100 chars; editor holds 64 lines x 100 chars");
    EXPECT_NO_OUT("loaded:");
    CHECK(StubFs_Size("/long.txt") == (uint32_t)pos);

    /* 64 lines exactly is accepted. */
    pos = 0U;
    for (i = 0U; i < 64U; i++)
    {
        pos += (size_t)snprintf(&buf[pos], sizeof(buf) - pos, "L%02u\r\n", (unsigned)i);
    }
    StubFs_PutFile("/ok64.txt", buf, (uint32_t)pos);
    run_edit("ok64.txt", "show\rquit\r");
    EXPECT_OUT("edit: 'ok64.txt' loaded: 64 line(s), 320 byte(s)");
    EXPECT_NO_OUT("more than 64");
    EXPECT_OUT("64: L63\r\n");

    /* 100 chars exactly is accepted and saved. */
    memset(buf, 'y', 100U);
    buf[100] = '\r';
    buf[101] = '\n';
    StubFs_PutFile("/x100.txt", buf, 102U);
    run_edit("x100.txt", "show\rsave\rquit\r");
    EXPECT_OUT("edit: 'x100.txt' loaded: 1 line(s), 102 byte(s)");
    EXPECT_OUT("edit: saved 1 line(s), 102 byte(s) to 'x100.txt'");
    EXPECT_NO_OUT("longer than");
    EXPECT_FILE_BYTES("x100.txt", buf, 102U);

    /* Buffer full: 64 appends accepted, 65th append and insert rejected. */
    fresh();
    pos = 0U;
    for (i = 0U; i < 64U; i++)
    {
        pos += (size_t)snprintf(&input[pos], sizeof(input) - pos, "append L%02u\r", (unsigned)i);
    }
    pos += (size_t)snprintf(&input[pos], sizeof(input) - pos,
                            "append extra\r"
                            "insert 1 y\r"
                            "show\r"
                            "save\r"
                            "quit\r");
    run_edit("full.txt", input);
    EXPECT_OUT_COUNT("edit: buffer full (64 lines); delete a line or save/quit", 2);
    EXPECT_OUT("edit: saved 64 line(s), 320 byte(s) to 'full.txt'");
    EXPECT_OUT(" 1: L00\r\n");
    EXPECT_OUT("64: L63\r\n");
    CHECK(StubFs_Size("/full.txt") == 320U);

    /* 100-char text accepted, 101-char text rejected. */
    fresh();
    pos = 0U;
    pos += (size_t)snprintf(&input[pos], sizeof(input) - pos, "append ");
    memset(&input[pos], 'a', 100U);
    pos += 100U;
    input[pos++] = '\r';
    pos += (size_t)snprintf(&input[pos], sizeof(input) - pos, "append ");
    memset(&input[pos], 'b', 101U);
    pos += 101U;
    input[pos++] = '\r';
    pos += (size_t)snprintf(&input[pos], sizeof(input) - pos, "save\rquit\r");
    run_edit("len.txt", input);
    EXPECT_OUT("edit: appended line 1 (100 char(s); unsaved)");
    EXPECT_OUT("edit: text too long (101 chars); max 100 chars per line");
    EXPECT_OUT("edit: saved 1 line(s), 102 byte(s) to 'len.txt'");
    CHECK(StubFs_Size("/len.txt") == 102U);

    /* Worst case that fits: 64 lines x 100 chars (+ CRLF) = 6528 bytes. */
    fresh();
    pos = 0U;
    for (i = 0U; i < 64U; i++)
    {
        memset(&buf[pos], (int)('A' + (i % 26U)), 100U);
        pos += 100U;
        buf[pos++] = '\r';
        buf[pos++] = '\n';
    }
    StubFs_PutFile("/max.txt", buf, (uint32_t)pos);
    run_edit("max.txt", "save\rquit\r");
    EXPECT_OUT("edit: 'max.txt' loaded: 64 line(s), 6528 byte(s)");
    EXPECT_OUT("edit: saved 64 line(s), 6528 byte(s) to 'max.txt'");
    EXPECT_NO_OUT("more than 64");
    EXPECT_NO_OUT("longer than");
    EXPECT_FILE_BYTES("max.txt", buf, pos);
}

static void test_edit_input_handling(void)
{
    fresh();
    /* Backspace deletes 'b', then 'c' is typed -> "ac". */
    run_edit("in.txt", "append ab\x7F" "c\rsave\rquit\r");
    EXPECT_OUT("edit: appended line 1 (2 char(s); unsaved)");
    EXPECT_FILE("in.txt", "ac\r\n");

    /* Ctrl+C cancels the current input line. */
    run_edit("c.txt", "append lost\x03" "append kept\rsave\rquit\r");
    EXPECT_OUT("^C\r\n");
    EXPECT_OUT("edit: appended line 1 (4 char(s); unsaved)");
    EXPECT_OUT_COUNT("appended line", 1);
    EXPECT_FILE("c.txt", "kept\r\n");

    /* Arrow key ESC [ A is swallowed, surrounding chars are kept. */
    run_edit("esc.txt", "append a\x1b[Ab\rsave\rquit\r");
    EXPECT_OUT("edit: appended line 1 (2 char(s); unsaved)");
    EXPECT_FILE("esc.txt", "ab\r\n");

    /* CRLF input: the LF after CR must not become an empty command. */
    run_edit("crlf.txt", "append x\r\nsave\r\nquit\r\n");
    EXPECT_OUT_COUNT("appended line", 1);
    EXPECT_NO_OUT("unknown command");
    EXPECT_OUT("edit*> save\r\n");
    EXPECT_OUT("edit: saved 1 line(s), 3 byte(s) to 'crlf.txt'");
    EXPECT_OUT("edit> quit\r\n");
    EXPECT_OUT("edit: quit\r\n");
    EXPECT_NO_OUT("discarded");
    EXPECT_FILE("crlf.txt", "x\r\n");

    /* Overlong input line is ignored, next command still works. */
    {
        char input[512];
        size_t pos = 0U;
        size_t i;
        for (i = 0U; i < 130U; i++)
        {
            input[pos++] = 'a';
        }
        pos += (size_t)snprintf(&input[pos], sizeof(input) - pos,
                                "\rappend ok\rsave\rquit\r");
        run_edit("ov.txt", input);
        EXPECT_OUT("edit: input too long (max 127 chars), ignored");
        EXPECT_OUT("edit: appended line 1 (2 char(s); unsaved)");
        EXPECT_FILE("ov.txt", "ok\r\n");
    }

    /* wq saves and quits; empty input lines and help are harmless. */
    run_edit("wq.txt", "\rhelp\rappend z\rwq\r");
    EXPECT_OUT("edit commands (line numbers are 1-based):");
    EXPECT_OUT("edit: saved 1 line(s), 3 byte(s) to 'wq.txt'");
    EXPECT_OUT("edit: saved and quit");
    EXPECT_NO_OUT("edit: quit, unsaved");
    EXPECT_FILE("wq.txt", "z\r\n");
}

static void test_edit_save_failure(void)
{
    /* f_open for save fails: original file untouched, buffer kept, quit discards. */
    fresh();
    StubFs_PutFile("/s.txt", "old\r\n", 5U);
    StubFs_FailOpen(FR_DISK_ERR, 1); /* 1st open = load (pass), 2nd = save (fail) */
    run_edit("s.txt", "append new\rsave\rquit\r");
    EXPECT_OUT("edit: save open 's.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("edit: buffer kept in RAM (2 line(s)); fix SD card/mount and retry 'save'");
    EXPECT_OUT("edit: quit, unsaved changes discarded; 's.txt' unchanged on disk");
    EXPECT_FILE("s.txt", "old\r\n");

    /* f_write fails once; buffer is kept, second save succeeds. */
    fresh();
    StubFs_PutFile("/s2.txt", "old\r\n", 5U);
    StubFs_FailWrite(FR_DISK_ERR, 0);
    run_edit("s2.txt", "append new\rsave\rsave\rquit\r");
    EXPECT_OUT("edit: save 's2.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("edit: buffer kept in RAM (2 line(s)); target may be partial, retry 'save'");
    EXPECT_OUT("edit: saved 2 line(s), 10 byte(s) to 's2.txt'");
    EXPECT_OUT("edit: quit\r\n");
    EXPECT_NO_OUT("discarded");
    EXPECT_FILE("s2.txt", "old\r\nnew\r\n");

    /* Disk full: first line fits, CRLF does not -> short write -> error, target partial. */
    fresh();
    StubFs_SetCapacity(3U);
    StubFs_PutFile("/s3.txt", "old\r\n", 5U);
    run_edit("s3.txt", "append new\rsave\rquit\r");
    EXPECT_OUT("edit: save 's3.txt' failed: res=7 (access denied or disk full)");
    EXPECT_OUT("edit: buffer kept in RAM (2 line(s)); target may be partial, retry 'save'");
    EXPECT_OUT("edit: quit, unsaved changes discarded");
    EXPECT_FILE("s3.txt", "old");

    /* f_sync failure is reported and keeps the buffer. */
    fresh();
    StubFs_PutFile("/s4.txt", "old\r\n", 5U);
    StubFs_FailSync(FR_DISK_ERR, 0);
    run_edit("s4.txt", "append new\rsave\rquit\r");
    EXPECT_OUT("edit: save 's4.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("edit: buffer kept in RAM (2 line(s))");
    EXPECT_OUT("edit: quit, unsaved changes discarded");

    /* f_close failure after a successful f_sync: still reported, buffer kept. */
    fresh();
    StubFs_PutFile("/s5.txt", "old\r\n", 5U);
    StubFs_FailClose(FR_DISK_ERR, 1); /* 1st close = load (pass), 2nd = save (fail) */
    run_edit("s5.txt", "append new\rsave\rquit\r");
    EXPECT_OUT("edit: save 's5.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("edit: buffer kept in RAM (2 line(s)); target may be partial, retry 'save'");
    EXPECT_OUT("edit: quit, unsaved changes discarded");

    /* wq failing to save stays in the editor; a later save succeeds. */
    fresh();
    StubFs_PutFile("/s6.txt", "old\r\n", 5U);
    StubFs_FailOpen(FR_DISK_ERR, 1); /* load open passes, first save open (wq) fails */
    run_edit("s6.txt", "append new\rwq\rsave\rquit\r");
    EXPECT_OUT("edit: save open 's6.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("edit: buffer kept in RAM (2 line(s)); fix SD card/mount and retry 'save'");
    EXPECT_OUT("edit: saved 2 line(s), 10 byte(s) to 's6.txt'");
    EXPECT_OUT("edit: quit\r\n");
    EXPECT_NO_OUT("edit: quit, unsaved");
    EXPECT_FILE("s6.txt", "old\r\nnew\r\n");
}

static void test_edit_load_failures(void)
{
    fresh();
    StubFs_PutFile("/r.txt", "abc", 3U);
    StubFs_FailStat(FR_DISK_ERR, 0);
    run_edit("r.txt", "");
    EXPECT_OUT("edit: stat 'r.txt' failed: res=1 (disk I/O error)");
    EXPECT_OUT("SD card/mount problem");
    EXPECT_NO_OUT("edit> ");

    StubFs_FailOpen(FR_DISK_ERR, 0);
    run_edit("r.txt", "");
    EXPECT_OUT("edit: open 'r.txt' failed: res=1 (disk I/O error)");
    EXPECT_NO_OUT("edit> ");

    StubFs_FailRead(FR_DISK_ERR, 0);
    run_edit("r.txt", "");
    EXPECT_OUT("edit: read 'r.txt' failed: res=1 (disk I/O error)");
    EXPECT_NO_OUT("edit> ");

    StubFs_FailClose(FR_DISK_ERR, 0);
    run_edit("r.txt", "");
    EXPECT_OUT("edit: close 'r.txt' failed: res=1 (disk I/O error)");
    EXPECT_NO_OUT("edit> ");
    EXPECT_FILE("r.txt", "abc");
}

static void test_edit_guards(void)
{
    char longpath[160];
    fresh();
    StubFs_AddDir("/d");
    run_edit("d", "");
    EXPECT_OUT("edit: 'd' is a directory");
    EXPECT_NO_OUT("edit> ");

    StubFs_PutFile("/bin.txt", "a\0b", 3U);
    run_edit("bin.txt", "");
    EXPECT_OUT("edit: 'bin.txt' contains binary/control bytes; not loaded (use 'cat')");
    EXPECT_NO_OUT("edit> ");

    StubFs_PutFile("/esc.txt", "a\x1b" "b", 3U);
    run_edit("esc.txt", "");
    EXPECT_OUT("edit: 'esc.txt' contains binary/control bytes; not loaded (use 'cat')");

    StubFs_PutFile("/del.txt", "a\x7F" "b", 3U);
    run_edit("del.txt", "");
    EXPECT_OUT("edit: 'del.txt' contains binary/control bytes; not loaded (use 'cat')");

    memset(longpath, 'p', sizeof(longpath) - 1U);
    longpath[sizeof(longpath) - 1U] = '\0';
    run_edit(longpath, "");
    EXPECT_OUT("edit: path too long (max 127 chars)");
    EXPECT_NO_OUT("edit> ");
}

static void test_edit_no_args_and_mount(void)
{
    fresh();
    RUN1(Board_ShellFs_CmdEdit, "edit");
    EXPECT_OUT("usage: edit <file>");
    RUN2(Board_ShellFs_CmdEdit, "edit", "");
    EXPECT_OUT("usage: edit <file>");

    StubFs_SetMounted(0);
    run_edit("a.txt", "");
    EXPECT_OUT("edit: SD volume 0: is not mounted");
    EXPECT_NO_FILE("/a.txt");
    StubFs_SetMounted(1);
    StubFs_SetReady(0);
    run_edit("a.txt", "");
    EXPECT_OUT("edit: SD card is not ready (removed?)");
}

int main(void)
{
    StubConsole_Init();
    printf("=== Board_ShellFs host tests ===\n");
    test_mount_guard();
    test_mkdir();
    test_touch();
    test_pwd_and_cwd();
    test_write();
    test_append();
    test_cat_text();
    test_cat_ctrl_and_errors();
    test_cat_limits();
    test_write_append_failures();
    test_edit_new_save();
    test_edit_modify();
    test_edit_discard();
    test_edit_aliases_errors();
    test_edit_load_variants();
    test_edit_capacity();
    test_edit_input_handling();
    test_edit_save_failure();
    test_edit_load_failures();
    test_edit_guards();
    test_edit_no_args_and_mount();
    printf("=== %d passed, %d failed ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
