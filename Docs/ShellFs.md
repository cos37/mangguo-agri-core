# Shell 文件操作与文本编辑器（Board_ShellFs.c）

> 2026-12-30 · 子智能体 `shell-fs-dev` 交付 · 供 root 复核/编译/上板
>
> 目标：在现有 LetterShell + FatFs 上增加 `mkdir`/`touch`/`cat`/`write`/`append`/`pwd`
> 和一个固定容量的行编辑器 `edit`；**不改** `Core/`、`Board_Config.h`、`Board_Motor.*`、
> `Board_Flow.*`、`Board_Can.*`、`Drivers/Emm42`，不烧录、不 commit。

## 1. 文件与构建

| 文件 | 说明 |
| --- | --- |
| [BSP/Src/Board_ShellFs.c](../BSP/Src/Board_ShellFs.c) | 新增命令实现 + `SHELL_EXPORT_CMD` 注册；编辑器缓冲/状态全部静态分配 |
| [BSP/Inc/Board_ShellFs.h](../BSP/Inc/Board_ShellFs.h) | 编辑器容量宏 + 命令处理函数声明（供主机测试直接调用） |
| [BSP/Src/Board_Shell.c](../BSP/Src/Board_Shell.c) | 仅把 `s_shell_buffer` 从 512 改成 1024（单行命令 84→169 字符），便于 `write`/`append` 带引号文本与 LFN 路径；其余命令未动 |
| [Makefile.extra](../Makefile.extra) | 仅加注释说明：`$(wildcard BSP/Src/*.c)` 已自动包含 `Board_ShellFs.c`，`-IBSP/Inc` 已含头文件；**没有重复列源文件**（重复会重复链接） |
| [Test/shell_fs/](../Test/shell_fs/) | 主机测试：真实 `Board_ShellFs.c` + 内存 FatFs stub + 脚本化 LetterShell 控制台；**305 项检查** |
| [BSP/README.md](../BSP/README.md) | 命令表、Semantics 摘要与文档入口 |

新增命令（`help` 可见）：

```text
mkdir   create a FatFs directory: mkdir <dir>
touch   create an empty file without touching existing content: touch <file>
cat     display a text file (bounded): cat <file> [max_bytes]
read    alias of cat: read <file> [max_bytes]
write   overwrite a text file (text + CRLF): write <file> [text...]
append  append a CRLF-terminated line: append <file> [text...]
pwd     show the FatFs current directory
edit    line editor: edit <file> (show/append/insert/set/del/save/quit)
```

路径行为跟 FatFs `FF_FS_RPATH=2`：相对路径从 `cd` 设置的当前目录解析，`0:/...` 与 `/...`
为绝对路径。`ffconf.h` 当前 `FF_USE_LFN=2`（栈上 255 字符 LFN 缓冲）、`FF_CODE_PAGE=437`，
ASCII 长文件名可用；`FF_FS_REENTRANT=1` 的 FreeRTOS 互斥量由 `ffsystem_freertos.c` 提供，
Shell 命令与 `log` 任务通过 FatFs 锁串行化。

### 1.1 Shell 输入限制

- `s_shell_buffer[1024]` 被 LetterShell 按 `SHELL_HISTORY_MAX_NUMBER + 1 = 6` 均分，
  单行命令约 **169 字符**（含命令与参数）。
- `SHELL_PARAMETER_MAX_NUMBER=8`：命令名 + 最多 7 个参数。`write`/`append` 的多个词建议
  整体加双引号：`write a.txt "hello world"`；超过 7 个参数的尾部会被 LetterShell 忽略。
- `write`/`append` 的文本拼接缓冲 191 字符；超过会报错并建议用 `edit`。
- 编辑器内部是直接读 `shell->read` 的原始行输入，不受 LetterShell 169 字符命令上限限制：
  每行文本最多 100 字节，单次交互输入最多 127 字节（`set 64 ` + 100 字符 = 107，够用）。

## 2. 命令语义

### 2.1 `mkdir <dir>`

- `f_mkdir(path)`。成功：`mkdir: '<dir>' created`。
- 已存在：`mkdir: create '<dir>' failed: res=8 (already exists)`；父目录缺失：`res=5 (path not found)`；
  非法名：`res=6 (invalid path name)`；磁盘满/只读等按 `FRESULT` 名称显示。
- 不递归创建父目录。

### 2.2 `touch <file>`

- 先 `f_stat`：
  - 不存在 → `f_open(FA_CREATE_NEW | FA_WRITE)` + `f_close`，输出 `touch: '<file>' created (0 byte(s))`；
  - 已是文件 → 输出 `touch: '<file>' already exists (N byte(s)); unchanged`，**不清空**；
  - 是目录 → `touch: '<file>' is a directory`；
  - 父目录缺失 → `res=5 (path not found)`。
- 不会隐式补 `.txt`：`touch note` 建 `note`，`touch note.txt` 建 `note.txt`；需要 `.txt` 请直接写全名。
- FatFs 无 RTC（`FF_FS_NORTC=1`），`touch` 不更新修改时间。

### 2.3 `cat <file> [max]` / `read <file> [max]`

- 先 `f_stat` 拿大小并拒绝目录；空文件输出 `cat: '<file>' is empty (0 byte(s))`。
- 单次最多显示 `max` 字节：默认 **2048**，硬上限 **8192**；`max` 支持十进制/`0x` 十六进制，
  0/非法/负数报 `cat: invalid max '<arg>' (expected 1..8192)`。
- 输出按 `f_read` 64 字节分块，经 128 字节输出缓冲直接走 `shell->write`（USART1 DMA 路径），
  不是逐字节 `shellPrint`。
- 换行归一化：`\r\n`、`\n`、`\r` 都只输出一次 `\r\n`，并处理跨块 CRLF；文件末尾无换行时补一个 `\r\n`。
- `\t` 原样输出；其它 `<0x20` 与 `0x7F` 输出为 `.`；`>=0x80` 原样透传（UTF-8 内容可显示，取决于终端字体）。
- 超限时先显示前 `shown` 字节，再打印：
  `cat: '<file>' is N byte(s); shown M (limit L; use 'cat <file> <max>', cap 8192)`。
- 读到一半出错会保留已显示内容并打印 `cat: read '<file>' failed: res=...`；`f_close` 失败也会单独报错。
- `read` 是 `cat` 的别名（同一处理函数）。

### 2.4 `write <file> [text...]`（覆盖）

- 语义：**覆盖/创建**。有文本时写入 `text + CRLF`；无文本（`write f`）把文件截断为 0 字节。
- `text` 为 `argv[2..]` 用单个空格拼接；带空格的多词整体加双引号（`write a.txt "a  b"` 会保留
  引号内空格；引号外多个参数之间只拼一个空格）。文本不做转义处理，`%`、`\n` 都按字面字节写入。
- 打开前 `f_stat`：目录报 `is a directory`，父目录缺失报 `res=5`；不存在则创建。
- 流程：`f_open(FA_CREATE_ALWAYS | FA_WRITE)` → `f_write` → `f_sync` → `f_close`。
- 成功输出：`write: '<file>' created|overwritten, N byte(s) (text + CRLF)`（空文本为 `truncated|created, empty (0 byte(s))`）。
- 失败会提示 `write: store '<file>' failed: res=...` 且 `write: '<file>' may be partial/truncated now`：
  因为 `FA_CREATE_ALWAYS` 先截断，磁盘满/卡错误时目标可能是部分内容。此命令本身是显式覆盖，符合预期。

### 2.5 `append <file> [text...]`（追加）

- 语义：**追加一行** `text + CRLF`；不存在则创建（`FA_OPEN_APPEND`，输出 `created`）。
- 若原文件已有内容且最后一个字节不是 `\r` 或 `\n`，先补一个 `\r\n` 再写新行，避免新行粘到旧行；
  原文件以 `\r`/`\n` 结尾则不补。无文本（`append f`）追加一个空行（`\r\n`）。
- 用 `f_lseek(size-1)` + `f_read` 看末尾字节，再 `f_lseek(size)` 写；所以需要 `FA_READ | FA_WRITE`。
  `size` 取 `FA_OPEN_APPEND` 打开后的 `f_tell`（不是之前 `f_stat` 的值），避免 stat 与 open 之间
  文件被 `log` 等任务追加时覆盖已有内容。
- 成功输出：`append: '<file>' appended|created, +N byte(s), now M byte(s)`。
- 失败：`append: store '<file>' failed: res=...` + `append: '<file>' may be partial; original K byte(s) are not overwritten`。
  追加模式下原 `K` 字节不会被覆盖；失败可能留下半个分隔符/半个新行。

### 2.6 `pwd`

- `f_getcwd` 后输出 `pwd: 0:/...`（当前目录为根时是 `pwd: 0:/`）。失败按 `FRESULT` 报错。

### 2.7 输出与错误格式

- 所有本模块输出走 `Fs_Printf`（320 字节栈缓冲 + `shell->write`），避免 LetterShell `shellPrint`
  128 字节缓冲在长 LFN 路径下截断/带出 NUL。
- 错误统一：`<cmd>: <action> '<path>' failed: res=<n> (<FRESULT 名称>)`。`FRESULT` 映射见表
  （`FR_OK`、`FR_DISK_ERR`、`FR_NOT_READY`、`FR_NO_FILE`、`FR_NO_PATH`、`FR_INVALID_NAME`、
  `FR_DENIED`、`FR_EXIST`、`FR_WRITE_PROTECTED`、`FR_NOT_ENABLED`、`FR_NO_FILESYSTEM`、
  `FR_TIMEOUT` 等）。
- 遇到 `FR_DISK_ERR`/`FR_NOT_READY`/`FR_NOT_ENABLED`/`FR_INVALID_DRIVE`/`FR_NO_FILESYSTEM`/
  `FR_TIMEOUT` 会额外提示：`SD card/mount problem; check the card and run 'sdmount'`。

## 3. 文本编辑器 `edit <file>`

### 3.1 进入与会话

```text
edit <file>
```

- 先检查路径长度（≤127 字符）→ SD 挂载/就绪 → `f_stat`：
  - 现有文件：读入 RAM 并显示 `edit: '<file>' loaded: N line(s), M byte(s)`；
  - 不存在：`edit: new file '<file>' (buffer empty; created on 'save')`，**此时不创建文件**；
  - 目录 / 缺父目录 / 读错误：报错并直接回到 shell，不进入编辑循环。
- 进入后打印两行提示（命令表 + `help` 提示），提示符：
  - `edit> `：无未保存修改；
  - `edit*> `：有未保存修改。
- `save` 才写 FatFs；`quit`/`cancel` 未保存则丢弃并明确打印
  `edit: quit, unsaved changes discarded; '<file>' unchanged on disk`。已有文件在编辑期间只读入 RAM，不会被改写。

### 3.2 固定容量（不 malloc）

| 项 | 值 |
| --- | --- |
| 最大行数 | **64** |
| 每行最大字节数 | **100**（不含 CR/LF；按字节计，UTF-8 中文约 33 字/行） |
| 静态缓冲 | `s_edit_lines[64][101]` = 6464 B，模块 `.bss` 合计 **6788 B**（含路径/输入/IO 缓冲） |
| 打开时检查 | 超过 64 行、任一行 >100 字节、含 NUL/ESC 等控制字节（除 `\t`/CR/LF 外的 `<0x20`）或 `0x7F` → **拒绝加载**，原文件不动 |
| 输入行上限 | 127 字节/次（超长整行忽略并提示 `input too long (max 127 chars), ignored`） |

> 拒绝而不是截断是为了避免“打开大文件→改一行→save”把原文件截断。超容量文件请用 `cat` 查看，
> 或 `write` 覆盖重建；`cat` 也限制在 8192 字节内。

### 3.3 编辑器命令

行号均为 **1-based**；文本按字面保存，**不去引号**、不处理转义；命令名与参数之间只跳过一个分隔空格，
所以 `set 3   text` 的文本是 `"  text"`（保留前导空格）。多余尾随空格会保留。

| 命令 | 别名 | 作用 |
| --- | --- | --- |
| `show` | `list`、`ls` | 带行号显示全部行（空缓冲显示 `(empty buffer)`；有未保存修改时头部带 `[modified]`） |
| `append <text>` | `add`、`a` | 末尾追加一行；无文本=空行；满 64 行或文本 >100 字节报错 |
| `insert <n> <text>` | `i` | 在第 n 行前插入；`n = 当前行数+1` 等价追加；n 越界/满/超长报错 |
| `set <n> <text>` | `replace`、`r` | 替换第 n 行；无文本=清空该行；n 越界/超长报错 |
| `del <n>` | `delete`、`d` | 删除第 n 行；n 越界报错；可删到 0 行 |
| `save` | `s` | 把当前缓冲按 `line + CRLF` 写回文件（见 3.4） |
| `quit` | `exit`、`q`、`cancel` | 退出；有未保存修改时丢弃并提示 |
| `wq` | `savequit` | 先 `save`；成功才退出；失败则留在编辑器 |
| `help` | `?` | 打印命令帮助 |
| `Ctrl+C` | — | 取消当前输入行（打印 `^C`），**不退出**编辑器；退出请用 `quit`/`cancel` |
| 退格 `0x08`/`0x7F` | — | 删除输入行最后一个字符并回显 `\b \b` |
| ↑/↓/←/→（ESC 序列） | — | 被吞掉，不插入文本（编辑器不做命令历史/光标移动） |
| Tab | — | 输入时忽略；已有文件里的 Tab 会保留并可 `show`/`save` |

范围/用法错误示例：`edit: set line must be 1..N`、`edit: insert line must be 1..N+1`、
`edit: del line must be 1..N`、`edit: usage: set <n> <text>`、`edit: unknown command 'x' (try 'help')`。

### 3.4 加载与保存细节

**加载**（`Edit_Load`）：`f_open(FA_READ)` → 64 字节分块 `f_read` → `f_close`。
- 换行：`CRLF`、`LF`、`CR` 都识别为一个换行；跨块 CRLF 已处理；末尾换行不产生额外空行
  （`"a\r\n"` → 1 行；`"\r\n"` → 1 个空行；空文件 → 0 行；`"a\r\nb"` → 2 行）。
- 加载只把文件读入 RAM，不改磁盘；保存时统一写 CRLF，所以带 LF/CR 的旧文件保存后会被归一化成 CRLF。

**保存**（`Edit_Save`）：`f_open(path, FA_CREATE_ALWAYS | FA_WRITE)` → 每行 `f_write(line)` + `f_write("\r\n")`
→ `f_sync` → `f_close`，每步检查 `FRESULT` 与 `bw == len`（FatFs 磁盘满时可能 `FR_OK` 但 `bw < len`，统一报 `FR_DENIED`）。
- 成功：`edit: saved N line(s), M byte(s) to '<file>'`，清除未保存标记（提示符回到 `edit> `）。
- 失败：打印 `edit: save ... failed` + `edit: buffer kept in RAM (N line(s)); ...`，**缓冲保留**，
  可修复 SD/释放空间后重试 `save`，或 `quit` 放弃。
  - `f_open` 失败：原文件未动。
  - `f_write`/`f_sync`/`f_close` 失败：因 `FA_CREATE_ALWAYS` 已截断，目标文件可能已部分/全部写入新内容，
    提示里会写 `target may be partial, retry 'save'`。
- 非原子保存：没有临时文件/rename 回滚；保存过程中掉电/拔卡可能留下部分内容。需要保留旧版本时，
  先 `cat`/`cp`（本模块未实现 cp，可用 `cat` 人工记录或卡外备份）。
- 空缓冲 `save`：创建一个 0 字节文件（新文件场景）。

### 3.5 交互细节

- 编辑器读行直接调用 `shell->read`（`Board_Console_Read`，StreamBuffer + `portMAX_DELAY`），
  不经过 LetterShell 行编辑；输入回显、退格、Ctrl+C、ESC 序列由本模块处理。
- 提交 `edit <file>` 的 Enter 若是 CRLF，进入编辑器后会吞掉紧随 CR 的 LF（`s_edit_skip_lf=1`），
  避免刚进入就多一个空提示符；编辑器内 CRLF 同样只算一次回车。
- 退出 `quit` 后若有 CRLF 的尾 LF 留在输入流，LetterShell 会按一次空回车处理（多打印一个提示符）；
  **这是 LetterShell 同时把 CR/LF 当回车的原有行为**，SerialShell 只发 CR 不受影响。
- 编辑器阻塞在 shell 任务里；期间 `canrx`/`ekf`/`ctrl`/`log` 等其他任务照常运行。
  `save` 会走 FatFs 互斥量，可能与 `log` 任务短暂互斥；除 `f_*` 自身的有界超时外，本模块不额外延时/死等。
- 只支持单个编辑器会话（单 shell 任务；状态为模块静态变量）；进入 `edit` 后不能嵌套执行其他 shell 命令。

## 4. 未挂载 / 卡异常行为

- 所有命令入口先检查 `Board_Storage_IsMounted()` 与 `Board_Sd_IsReady()`：
  - 未挂载：`<cmd>: SD volume 0: is not mounted; insert a card and run 'sdmount'`；
  - 已挂载但卡未就绪：`<cmd>: SD card is not ready (removed?); re-insert and run 'sdmount'`。
  这两种情况**不会调用任何 `f_*`**，因此不会进入 SDIO 1s 超时/重试循环。
- 运行中卡被拔出：`f_*` 可能返回 `FR_DISK_ERR`/`FR_NOT_READY`/`FR_TIMEOUT`；命令打印 `res=N (原因)` + SD 提示；
  `Board_Sd` 的传输超时为 1s，`FR_TIMEOUT`（FatFs 卷锁 1000ms）也有界。`save` 失败时编辑缓冲保留，
  重新插卡 + `sdmount` 后可重试 `save`。
- 卡重新挂载：`sdmount` 会 `Unmount` 再 `Mount`；`Board_Storage_IsMounted()` 仅在 `f_mount` 成功后置 1。

## 5. 资源占用与代码约束

- **无 malloc**：编辑器/IO/输出全部静态数组；无 `f_printf`/`f_gets`（`FF_USE_STRFUNC=0`）。
- 模块静态 `.bss`：`s_edit_lines` 6464 B + 路径 128 + 输入 128 + IO 64 + 计数/标志 ≈ **6788 B**；
  `Board_Shell.c` 的输入缓冲 +512 B（512→1024）。
- 代码体积（`arm-none-eabi-size build/Board_ShellFs.o`）：**text 10,698 / data 0 / bss 6,788**。
- 栈：shell 任务 2048 字 = 8192 B；`-fstack-usage` 抽测（`-O2`）：
  - `Board_ShellFs_CmdEdit` 904 B、`Edit_Save` 608 B + FatFs `f_open` 608 B → 最深约 **2.1 KB**；
  - `Board_ShellFs_CmdCat` 1048 B + `f_stat` 584 B ≈ 1.6 KB；
  - `CmdWrite` 1064 B、`CmdAppend` 1080 B、`CmdTouch` 856 B（含 `FIL`/`FILINFO` 局部变量）；
  - `f_open` 的 608 B 已包含 `FF_USE_LFN=2` 的 512 B LFN 栈缓冲；`Fs_Printf` 340 B。
  加上 LetterShell 调用链仍有 >5 KB 余量。
- 命令全部用 `SHELL_EXPORT_CMD(... SHELL_TYPE_CMD_MAIN ... SHELL_CMD_DISABLE_RETURN)`；不打印 `Return:`。
- 链接后 `nm` 可见 `shellCommandmkdir` 等 8 个命令符号（`mkdir/touch/cat/read/write/append/pwd/edit`）；
  `_shell_command_start/_end` 段由链接脚本保留。

## 6. 离线/静态验证

### 6.1 主机测试（`Test/shell_fs/`）

```sh
mingw32-make -C Test/shell_fs run
# 或直接：
cd Test/shell_fs
gcc -std=c99 -O2 -Wall -Wextra -Werror -Istubs -I. -I../../BSP/Inc \
    ../../BSP/Src/Board_ShellFs.c stub_fs.c stub_platform.c test_shell_fs.c \
    -o test_shell_fs.exe && ./test_shell_fs.exe
```

- 编译的是**真实的 `BSP/Src/Board_ShellFs.c`**（`-Wall -Wextra -Werror` 零告警），配内存 FatFs stub
  （路径/cwd/LFN、open/create/append/truncate、短写模拟磁盘满、一次性错误注入）和脚本化
  LetterShell 读/写回调。
- 结果：**305 passed, 0 failed**。覆盖：
  - 未挂载/卡未就绪时 8 个命令全部早退、不建文件；
  - `mkdir` 相对/绝对/重名/缺父目录/父路径为文件；`touch` 新建/保留已有/目录/缺父目录/LFN；
  - `pwd`/`cd` 后的相对路径读写、`../`、绝对路径；`pwd` 错误；
  - `write` 创建/覆盖/空文本截断/多词拼接/前导空格/引号外空格/LFN/目录/缺父目录；
  - `append` 无尾换行补 CRLF、已有换行不补、空文件、CR 结尾、空行、新建、目录；
  - `cat` CRLF/LF/CR/无尾换行、空文件、控制字节→`.`、CRLF 只输出一次、`read` 别名；
  - `cat` 默认 2048/指定 100/`99999` 截到 8192/非法 max、stat/read/close/open 错误注入；
  - `write` open 失败、磁盘满部分写；`append` 磁盘满（原字节保留）、读末字节失败、open 失败；`mkdir` 失败提示；
  - `edit` 新建→append/show/save/quit；已有文件 insert/add/set/del/show/save；
  - `edit` 未保存 quit/cancel（已有文件不变、新文件不创建）、保存后 quit 不告警、空缓冲 save 建 0 字节文件；
  - 别名 `a/i/replace/d/?/q`、`wq`、help、未知命令、范围/解析错误、`set n` 清行、前导空格保留；
  - 加载 4 种换行、`"\r\n"` 空行、0 字节文件、Tab、子目录相对路径；
  - 容量：65 行拒绝、101 字符行拒绝、64 行/100 字符恰好通过、**64×100 全满 6528 B 往返一致**；
    64 次 append 后第 65 次 append/insert 报满；100 字符 append 通过、101 字符拒绝；
  - 输入：退格、Ctrl+C、ESC 序列、CRLF、超长输入行忽略、空行、wq、help；
  - 保存失败：open 失败（原文件不动、缓冲保留）、write 失败后重试成功、磁盘满部分写、sync 失败、close 失败、
    wq 失败留在编辑器后可重试；
  - 加载失败：stat/open/read/close 错误注入、目录、NUL/ESC/DEL 二进制拒绝、路径 >127 拒绝、无参数用法。
- 测试用 stub 只模拟 FatFs API 语义，**不能**替代真实 SDIO/FatFs 验证（见第 7 节）。

### 6.2 固件构建（2026-12-30 22:22:46，工作区含 root 同时在改的电机/光流）

- `mingw32-make -j8` 成功，**无 warning / error**（日志已检查 `warning|error` 无匹配）。
- `arm-none-eabi-size build/Mangguo.elf`：**text 139420 / data 41100 / bss 62344**。
  （该数字包含 root 并行改动的 `Board_Motor`/`Board_Config`/`App` 等；本模块单独贡献
  text 10,698 / bss 6,788，`Board_Shell.c` 缓冲 +512 B。）
- `nm`：`shellCommandmkdir/touch/cat/read/write/append/pwd/edit` 及 `Board_ShellFs_Cmd*` 均在
  `build/Mangguo.elf` 中；`Board_ShellFs.o` 已进入链接。
- 链接映射：`.data` 0x84 + `.bss` 0xed84 → `_ebss=0x2000ee24`，`_estack=0x20020000`；
  `._user_heap_stack` 预留 0x604（`_Min_Heap_Size=0x200` + `_Min_Stack_Size=0x400`）到 0x2000f428，
  之后到 `_estack` 仍有 **约 67 KB** 主 SRAM 可用（`_end=0x2000ee28`）；CCMRAM 仍为 40 KB FreeRTOS heap。
- 静态约束检查：`Board_ShellFs.c` 无 `malloc/calloc/realloc/free`、无浮点 `printf`、
  无 `HAL_`/`FreeRTOS` 任务/中断调用；只在 shell 任务上下文调用 FatFs。

## 7. 尚未实机验证 / 给 root 的上板测试建议

未烧录、未实车（按任务约束）。以下需要在真实 SDIO + FatFs 上确认：

1. **回归**：上电 `help` 应列出 8 个新命令；原有 `sdinfo/sdmount/sdtest/ls/cd/log/heap` 正常；
   `sdmount` 成功后 `pwd` 为 `0:/`。
2. **文件操作**：
   ```text
   mkdir notes
   mkdir notes
   cd notes
   pwd
   touch a.txt
   touch a.txt
   write a.txt "hello world"
   cat a.txt
   append a.txt "second line"
   cat a.txt
   write a.txt
   cat a.txt
   ls 0:/notes
   ```
   预期：重复 mkdir 报 `res=8`；`touch a.txt` 第二次显示 `already exists (N byte(s)); unchanged`；
   `cat` 输出 CRLF；`append` 自动换行；`write a.txt` 后 `cat` 报 empty。
3. **编辑器**（接上一步，当前 cwd 应为 `0:/notes`；若不确定先 `pwd`/`cd 0:/notes`）：
   ```text
   edit todo.txt              # 新文件
   append first line
   append second line
   show
   set 2 second line (edited)
   insert 1 zero
   del 3
   show
   save
   quit
   cat todo.txt
   ls 0:/notes
   ```
   预期：`edit> ` / `edit*> ` 提示正确；`save` 后 `cat` 与 `show` 一致；`ls 0:/notes` 显示 LFN 长名
   `todo.txt`（现有 `ls` 打印 `info.fname`，不是 8.3 短名）。
   再测：`edit todo.txt` → `append lost` → `quit` 不保存 → `cat` 内容不变；
   `wq` 保存并退出；退格、Ctrl+C 取消当前行、方向键不插入乱码。
4. **容量/异常保护**：
   - 若有日志文件：`edit LOG0001.BIN`（真实日志是二进制，通常含 NUL/控制字节）→ 应报
     `contains binary/control bytes; not loaded`，原日志不变；`cat LOG0001.BIN` 只显示 2048 字节并把控制字节显示为 `.`。
   - 构造 >64 行/单行 >100 字符的文件较麻烦；可临时用 PC 拷入文本文件再 `edit` 验证拒绝。
   - 64×100 全满文件：可通过串口发 64 次 `append` + `save` 验证；确认保存 6528 B 且 `cat` 可读回。
5. **SD 缺失/热插拔**：
   - 不插卡上电，依次 `mkdir x`、`touch a.txt`、`cat a.txt`、`write a.txt hi`、`append a.txt x`、`edit a.txt`、`pwd`
     → 均应打印 `not mounted ... sdmount`，不能死机或长时间卡住；之后插卡 `sdmount` 重试。
   - 进入 `edit` 后拔卡：`show`/`append` 仍可（纯 RAM）；`save` 应报 `res=...`、保留缓冲；
     重新插卡 `sdmount` 后重试 `save`。注意真实 FatFs 在卡拔出后可能需要重新挂载才恢复。
   - 挂载后拔出再随便运行一条 FS 命令：不应死机；应在 ≤ 数秒内返回错误（`Board_Sd` 1s 超时）。
6. **长文件名/空格/中文**：
   - `touch "My Long Note.txt"`、`write "My Long Note.txt" hi`、`cat "My Long Note.txt"`、`edit "My Long Note.txt"`。
   - 中文**文件名**受 `FF_CODE_PAGE=437` 限制，不可靠；**中文内容**按字节读写，显示取决于终端/字体
     （SerialShell 可显示 UTF-8 时 `cat` 保留字节；`edit` 每行 100 字节 ≈ 33 个汉字）。
7. **交互/终端**：SerialShell 发 CR；若用 PuTTY 等发 CRLF，确认 `edit` 内无多余空行（本模块吞掉 CR 后 LF），
   退出 `edit` 后可能多一个空提示符（LetterShell 原有行为）。
8. **并发**：`log` 任务运行时执行 `write`/`save`（FatFs 互斥量）；确认无死锁/长时间阻塞；
   `shell` 任务 prio 3、`log` prio 1，`save` 期间其他任务不受影响。
9. **回归检查**：`log dump`、`sdtest`、`lograte 100 5` 仍正常；`cpu 1000` 无异常。
10. 若确认后要更新 `AGENTS.md` 顶部进度/构建数字，由 root 统一写入（本子任务按要求未改 AGENTS）。

## 8. 已知限制

- 没有 `rm`/`rmdir`/`rename`/`cp`/`mv`；没有文件搜索/通配符。
- 编辑器行宽按**字节**计；UTF-8 中文约 33 字/行；显示依赖终端宽度与字体。
- 编辑器不做语法高亮、多文件、撤销/重做、光标移动；只做行级追加/插入/替换/删除。
- 编辑器打开时拒绝控制字节（ESC 等）以防止 `show` 把转义序列发给终端；因此不能编辑二进制/日志文件。
- `save` 非原子（见 3.4）；磁盘满/拔卡时目标可能部分写入。
- FatFs 无 RTC；文件时间由 `FF_NORTC_*` 固定值决定。
- `cat` 输出控制在 8 KB 内；更大文件请分段（`cat f 8192` 只能从头读，暂不支持偏移）。
- LetterShell 参数上限 8（命令名+7 参数）；`write`/`append` 超 7 个词请加引号或改用 `edit`。
- 单 shell 会话；`edit` 期间不能执行其他 shell 命令；Ctrl+C 只取消当前输入行，不退出编辑器。
- 板级串口 RX 只有 **256 B StreamBuffer**（`Board_Console.c`，本次未改）：在 `edit` 里一次性粘贴
  超过约 256 B 的脚本时，来不及被 shell 任务取走的字节可能被 ISR 丢弃；建议逐行输入或分段短粘贴
  （`show` 64 行约 6.5 KB 输出在 115200 下约 0.6 s，属正常）。
