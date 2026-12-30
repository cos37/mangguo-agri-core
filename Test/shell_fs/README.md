# Test/shell_fs — Board_ShellFs 主机测试

针对 `BSP/Src/Board_ShellFs.c`（`mkdir`/`touch`/`cat`/`read`/`write`/`append`/`pwd`/`edit`）
的主机侧功能测试。**不需要 SD 卡、STM32、HAL 或真实 FatFs**：测试编译的是真实的
`BSP/Src/Board_ShellFs.c`，配一个内存版 FatFs stub 和脚本化 LetterShell 控制台。

```sh
mingw32-make -C Test/shell_fs run
```

或手动：

```sh
cd Test/shell_fs
gcc -std=c99 -O2 -Wall -Wextra -Werror -Istubs -I. -I../../BSP/Inc \
    ../../BSP/Src/Board_ShellFs.c stub_fs.c stub_platform.c test_shell_fs.c \
    -o test_shell_fs.exe && ./test_shell_fs.exe
```

当前结果：**305 passed, 0 failed**（2026-12-30）。

## 文件

| 文件 | 说明 |
| --- | --- |
| `stubs/ff.h` | 真实 `OpenLib/FatFs/source/ff.h` 的最小子集；`FRESULT` 数值、`FA_*`/`AM_DIR` 与 R0.16 一致 |
| `stubs/shell.h` | 最小 `Shell`（仅 `read`/`write` 函数指针）与 `SHELL_EXPORT_CMD` 空注册宏 |
| `stub_fs.h` / `stub_fs.c` | 内存“FAT”：cwd/相对路径、LFN ASCII、`.`/`..`、open/create/append/truncate、seek/read/write/sync/close、stat/mkdir/chdir/getcwd；短写模拟磁盘满；一次性错误注入 |
| `stub_console.h` / `stub_platform.c` | `shell->read` 从脚本字符串逐字节喂入；`shell->write` 捕获到内存；提供 `Board_Shell_Get`/`Board_Storage_IsMounted`/`Board_Sd_IsReady` |
| `test_shell_fs.c` | 测试用例与断言；直接调用 `Board_ShellFs_Cmd*`，`edit` 用脚本化输入驱动 |

## 覆盖范围

- 未挂载 / 卡未就绪：8 个命令都提前报错，不创建文件；
- `mkdir`（相对/绝对/重名/缺父目录/父路径为文件）、`touch`（新建/保留已有/目录/缺父目录/LFN）、`pwd` 与 cwd 相对路径；
- `write`（创建/覆盖/空文本截断/多词/前导空格/目录/缺父目录）、`append`（不换行补 CRLF/已有换行/空文件/CR 结尾/空行/新建/目录）；
- `cat`/`read`（CRLF/LF/CR/无尾换行/空文件/控制字节/默认 2048/指定长度/硬上限 8192/非法 max/各类错误注入）；
- `write`/`append`/`mkdir` 的 open/read/write/sync 错误与磁盘满短写；
- `edit`：新建、加载、`show/append/insert/set/del/save/quit/wq/cancel/help` 与别名；
  别名/范围/解析错误、前导空格保留、`set n` 清行、空缓冲 save；
- 加载换行（CRLF/LF/CR/混合）、空行、0 字节文件、Tab、子目录相对路径；
- 容量：>64 行拒绝、>100 字节行拒绝、64 行/100 字节边界、**64×100 全满 6528 B 往返一致**、满缓冲 append/insert、超长文本；
- 输入处理：退格、Ctrl+C、ESC 方向键、CRLF、超长输入行、空行；
- 保存失败：open / write / sync / close 错误、磁盘满部分写、wq 失败后重试；缓冲保留与 quit 丢弃；
- 加载失败：stat/open/read/close 错误、目录、NUL/ESC/DEL 二进制、超长路径、无参数；
- 文件内容断言直接读取 stub 文件表，验证“保存后字节完全一致”。

## 它不能替代什么

`stub_fs.c` 只模拟 `Board_ShellFs.c` 依赖的 FatFs API 语义，不是真实 FAT 实现：

- 不验证 SDIO DMA、真实扇区/簇分配、FAT 表损坏、写保护、拔卡时序；
- LFN 只验证 ASCII 长名；`FF_CODE_PAGE=437` 的非 ASCII 文件名行为未覆盖；
- 未覆盖真实 `f_open` 对目录/只读文件的 `FR_DENIED` 细节（`Board_ShellFs.c` 在 open 前用 `f_stat` 先拦截目录）；
- 未验证串口回显/终端兼容性、`log` 任务并发、shell 任务栈余量（栈用 `-fstack-usage` 静态抽测，见 [Docs/ShellFs.md](../../Docs/ShellFs.md) 第 5 节）。

实机上板测试清单见 [Docs/ShellFs.md](../../Docs/ShellFs.md) 第 7 节。
