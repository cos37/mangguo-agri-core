# Mangguo SerialShell — LetterShell 实时串口终端

给 Mangguo AgriCore（STM32F407VET6 + LetterShell 3.2.4）用的 Windows 小软件：**按一个键就立刻把该键发给 MCU**，不再等 Enter；完整使用 LetterShell 的 Tab 补全、Del/Backspace、左右移动、上下历史，同时把设备回显、ANSI 清屏/颜色安全地显示出来。

> 工作区：`D:\micor_process_prj\mangguo\CoreBoard\Mangguo`
> 本工具所有文件都在 `Tools/SerialShell/` 下，未修改工程其他文件。
> **开发阶段没有打开 COM8、没有操作任何真实串口硬件**；测试使用内置 Mock 与 pyserial `loop://` 回环。
> 交付后主智能体已在真实 COM8 上补测 Delete/Tab（见第 11 节）；完整 GUI 真机联调仍建议按第 6 节清单由用户过一遍。

![界面截图（Mock 演示模式）](docs/screenshot.png)

---

## 1. 方案与选型理由

**方案：Python 3 + Tkinter + pyserial 3.5（随软件附带，无需安装）。**

| 备选 | 结论 | 原因 |
| --- | --- | --- |
| **Python + Tkinter + pyserial** | **采用** | 本机已有 Python 3.7/3.9 + Tkinter 8.6 + pyserial 3.5；原生窗口对 Tab/Delete/方向键的拦截完全可控；pyserial 支持 COM 口、DTR/RTS、后台线程读写；pyserial 为纯 Python，已放入 `vendor/`，用户无需 pip 安装或联网。 |
| 单文件 HTML + Web Serial | 未采用 | 需要安全上下文（`file://` 不可用，需 localhost/HTTPS），浏览器权限与端口选择流程更繁琐；Ctrl+W 等浏览器快捷键冲突；无法保证离线双击即用。 |
| Windows 控制台 + msvcrt | 未采用 | Tab/方向键/Delete 捕获与 ANSI 渲染依赖 Windows Terminal，普通 cmd 体验差；没有滚动历史、鼠标选择复制、日志按钮等 GUI 能力。 |

**为什么这样能解决原串口助手的问题**

1. 终端控件捕获每个 `<KeyPress>` 并直接 `write` 到串口（后台 IO 线程排队，延迟 ≤ 一次读超时约 10 ms）；**不等待 Enter、不做本地行缓冲、不做本地回显**。屏幕上看到的字符全部来自设备回显，因此不会双字。
2. Tab/Delete/左右/上下都发送 LetterShell 源码真正识别为按键的字节序列（见第 4 节），而不是把 `\t`、`ESC[3~` 当普通数据；Tab 被 `return "break"` 吞掉，不会让 UI 焦点跳走。
3. 终端渲染器解析 CSI/SGR，清屏/光标定位/颜色/退格/回车/换行都正确显示，未知转义序列安全丢弃。

**运行依赖**

- Windows（在 Windows 10/11 上开发与测试）；
- Python 3（需要标准库 Tkinter；本机 **Python 3.9.13 完整验证通过**；Python 3.7.4 可导入 Tk/pyserial，但完整 smoke 在 3.7 上曾挂起，原因未定位，启动脚本优先 `py -3`）；
- pyserial 3.5：已随附在 `vendor/serial/`，**无需全局安装**；如果缺失也可按第 2 节命令装入 `vendor/`。

---

## 2. 立即启动

在资源管理器里双击：

```text
Tools\SerialShell\start_serial_shell.bat
```

或者命令行：

```bat
cd /d D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Tools\SerialShell
start_serial_shell.bat
```

默认界面：**端口 COM8、波特率 115200、8N1、DTR/RTS 关闭，未连接**。程序启动后**不会自动打开串口**，必须手动点“连接”。

### 其他启动方式

```bat
rem 演示模式：内置 Mock LetterShell，不访问任何串口，可安全试验所有按键与清屏
start_serial_shell.bat --mock

rem 自动冒烟测试后退出（隐含 --mock，不访问串口）
start_serial_shell.bat --smoke-test

rem 指定其他端口/波特率（仍不会自动连接）
start_serial_shell.bat --port COM17 --baud 115200

rem 直接运行（已安装 pyserial 时；本目录也自带 vendor）
py -3 serial_shell.py
```

启动脚本会依次尝试 `py -3` 与 `python`，并自动把 `vendor\` 放进 `PYTHONPATH` 最前面。若提示找不到 Python，请安装 Python 3（勾选 Add to PATH）；若只是缺少 pyserial，可执行：

```bat
py -3 -m pip install --target Tools\SerialShell\vendor pyserial
```

> `.bat` 文件故意只用 ASCII 字符，避免中文 Windows 的 cmd 代码页（GBK）解析 UTF-8 批处理出错；界面与 README 仍为中文。

### 连接步骤（真实设备）

1. 确认串口号（本板远程 CMSIS-DAP 的 UART 为 **COM8**；CH340 路径为另一 COM 口）。点“刷新”可只读枚举当前串口。
2. 保持 115200 / 8N1（固件 USART1 为 115200 8N1、无硬件流控，见 `../../Core/Src/usart.c` 的 `MX_USART1_UART_Init`）。
3. DTR/RTS 默认都关闭；需要时在连接前勾选，或连接后实时切换（见第 4.3 节）。
4. 点“连接”。连接成功后状态胶囊变绿“已连接”；若设备提示符已经滚走，按一下 Enter 让 LetterShell 重新打印 `letter:/$`。
5. 直接打字即可。**不要同时用其他串口工具/烧录器打开同一个 COM 口**；若提示被占用，先关闭占用程序（或等主智能体释放 COM8）。

---

## 3. 使用说明

### 3.1 界面功能

| 区域 | 功能 |
| --- | --- |
| 顶栏 | 连接状态胶囊（未连接 / 已连接 / 演示模式）、当前端口/波特率/8N1 |
| 连接栏 | 端口下拉（可手输，默认 COM8）、刷新、波特率下拉（可手输，默认 115200）、8N1 固定、DTR/RTS 勾选、连接/断开 |
| 操作栏 | 清屏、复制、粘贴、开始/停止日志、发送原始字节…、快捷命令 `help` / `ekf status` / `imu status` / `flow status` / `can` / `heap` |
| 提示条 | 当前键盘是否聚焦、常用快捷键提示 |
| 终端区 | 110 列 × 32 行固定网格，超出自动换行；保留 5000 行滚动历史；鼠标左键拖动选择、滚轮/PageUp/PageDown 滚动；右键菜单含复制/粘贴/全选/清屏/原始字节/日志 |
| 状态栏 | 连接状态、输入区聚焦指示、操作提示（成功/警告/错误）、RX/TX 字节数、日志文件名 |

**快捷命令**均为固件已导出的只读/查询类命令（`BSP/Src/Board_Shell*.c`）：`help`、`ekf status`、`imu status`、`flow status`、`can`、`heap`。按钮发送 `命令 + CR`，点击后焦点自动回到终端。

### 3.2 键盘（客户端按键 → LetterShell）

| 按键 | 发送字节（hex） | 效果 | 备注 |
| --- | --- | --- | --- |
| 可打印字符 | UTF-8 编码（ASCII 即 1 字节） | 立即插入/回显 | 不等待 Enter；无本地回显 |
| **Tab** | `09` | 补全命令；空行列出全部命令；多候选列出并补公共前缀 | 已拦截，不会切换 UI 焦点 |
| **Backspace** | `7F` | 删除光标前一个字符 | LetterShell 同时接受 `08`；本客户端统一发 `7F` |
| **Delete** | `1B 5B 33 7E` | **删除光标处字符**（LetterShell 原生支持） | 光标在行尾时是无操作；行尾删除请用 Backspace |
| **Enter** | `0D`（仅 CR） | 执行当前行 | 不要发 `0D 0A`：CR 和 LF 各自触发一次 Enter，会打印两遍提示符 |
| **← / →** | `1B 5B 44` / `1B 5B 43` | 行内移动光标 | 原生支持；右移会回显经过的字符 |
| **↑ / ↓** | `1B 5B 41` / `1B 5B 42` | 历史命令（最多 5 条） | 原生支持；上=更旧，下=更新 |
| **Home / End** | 客户端发 90 次 `←` / `→` | 行首 / 行尾 | 原生无绑定，用方向键模拟；行缓冲上限 84，90 次足够且越界为无操作 |
| **Ctrl+C** | 有选区：复制；无选区：`Home + 90×Delete` | 复制选中文本；或清空当前输入行 | **LetterShell 不支持原生 Ctrl-C**；客户端不发 `03`，改用其支持的方向键+Delete 清行 |
| **Ctrl+U** | `Home + 90×Delete` | 清空当前输入行 | 同上（客户端模拟） |
| **Ctrl+V** | 剪贴板文本（`\r\n`/`\n` → `\r`） | 粘贴并立即发送 | 多行粘贴会逐行执行；不等待 Enter |
| **Ctrl+A** | 不发送 | 全选终端输出 | GUI 习惯；不向 MCU 发 Ctrl-A（LetterShell 不支持） |
| **Ctrl+L** | 不发送 | 清空本地显示与滚动历史 | 只影响本软件显示；MCU 当前输入行不变；设备 `clear` 命令另见下 |
| **Ctrl+Shift+C** | 不发送 | 强制复制选区 | 与 Ctrl+C 相比不看选区，始终复制 |
| **Escape** | 不发送 | 取消文本选区 | LetterShell 无独立 Esc 绑定；直接发 `1B` 会污染输入 |
| **PageUp / PageDown** | 不发送 | 本地滚动历史 | 不影响远程光标 |
| **Insert** | 不发送 | 无操作 | LetterShell 不支持 Insert |
| **F1** | 不发送 | 打开“按键与限制”帮助 | 其他 F 键不发送 |
| **Shift+Tab** | 不发送 | 无操作（焦点不跳走） | 不用于反向补全 |
| Ctrl+Backspace / Ctrl+H | `7F` | 退格 | 兼容终端习惯 |
| 其他 Ctrl/Alt 组合 | 不发送 | 忽略 | Alt 不会把字母误发给设备 |

组合键动作在 `keymap.py` 中集中定义；`tests/test_keymap_terminal.py` 与 `tests/test_ui.py` 用真实 Tk `<KeyPress>` 事件验证发送字节。

### 3.3 复制 / 粘贴 / 清屏 / 日志 / 原始字节

- **复制**：鼠标左键拖动选择输出文本（选择不要求终端有焦点），按 `Ctrl+C` 或点“复制”；`Ctrl+A` 全选；`Esc` 取消选区。
- **粘贴**：`Ctrl+V` 或点“粘贴”。剪贴板中的 `\r\n`、`\n` 统一转换为 `\r` 再发送，避免 CRLF 触发两次 Enter；粘贴内容立即写入串口，不等待 Enter。多行文本会逐行执行——请确认内容安全。
- **清屏**：
  - “清屏”按钮 / `Ctrl+L`：**仅本地**清空显示与滚动历史，不向 MCU 发送任何字节，也不改变 MCU 行缓冲。
  - 设备端 `clear` 命令：LetterShell 输出 `ESC[2J ESC[1H`；本客户端清空当前屏幕但**保留已经滚出屏幕的历史**，并显示新的提示符（与终端习惯一致）。
- **日志**：连接后点“开始日志”，文件写入 `Tools/SerialShell/logs/serial_YYYYMMDD_HHMMSS.log`（自动避免重名）。再次点击停止；断开/关闭窗口也会安全关闭文件。格式：
  ```text
  # Mangguo SerialShell log
  # started: 2026-12-27 18:29:27.815
  # mode: serial            （或 MOCK (no serial)）
  # port: COM8  format: 8N1  baud: 115200
  # format: [YYYY-MM-DD HH:MM:SS.mmm] RX|TX "escaped bytes"
  [2026-12-27 18:29:27.817] TX "help\r"
  [2026-12-27 18:29:27.818] RX "Command List:\r\n..."
  ```
  控制字符转义为 `\r`、`\n`、`\t`、`\x1b`、`\xNN`；中文按 UTF-8 解码保留。RX/TX 都记录、每行带毫秒时间戳。右键菜单“打开日志目录”可直接打开 `logs/`。
- **发送原始字节**：点“原始字节…”打开对话框，输入十六进制（支持空格、逗号、换行、连续偶数位、`0x`/`\x` 前缀），例如 `1B 5B 32 4A`；可快捷填入 `ESC[2J`、`ESC[H`、`Enter CR`、`Tab`、`Ctrl-C 原始 03`。发送完全绕过按键映射，适合调试设备协议或显式发送任意控制字节。
  > 注意：把 `ESC[2J` 当作 **LetterShell 输入**发送并不会“清屏”——它不是 LetterShell 的按键绑定，会被当成普通输入字符（`2`、`J`）插进当前行。清屏请用 `clear` 命令，或用本地清屏按钮。原始字节对话框用于“我明确知道设备期望什么字节”的场景。

---

## 4. LetterShell 按键兼容性核对（源码证据）

核对对象：本工程 `OpenLib/letter-shell`（`shell.h` 声明 `SHELL_VERSION "3.2.4"`），以及固件移植 `BSP/Src/Board_Shell.c`、`BSP/Src/Board_Console.c`、`Core/Src/usart.c`。

**编译配置事实（决定实际行为）**

- `Makefile.extra:76-79` 编译 `shell.c`、`shell_ext.c`、`shell_companion.c`、`shell_cmd_list.c`；没有传入 `SHELL_CFG_USER` 等覆盖宏（`Makefile.extra` 只有 `-DLV_CONF_INCLUDE_SIMPLE`），因此使用 `shell_cfg.h` 默认值。
- `shell_cfg.h:34`：`SHELL_USING_CMD_EXPORT` 默认 **1** → 使用 `SHELL_EXPORT_*` 段注册命令/按键；`shell_cmd_list.c:14` 的 `#if SHELL_USING_CMD_EXPORT != 1` 静态命令表**不参与编译**。这一点很关键：`shell_cmd_list.c:60` 把 `0x7F` 写成了 `shellDelete`，但实际生效的是 `shell.c:1673` 把 `0x7F` 绑定为 **`shellBackspace`**。
- `shell_cfg.h:80-102`：`SHELL_ENTER_LF=1`、`SHELL_ENTER_CR=1`、`SHELL_ENTER_CRLF=0` → CR、LF 各自独立触发 Enter；CRLF 会触发两次。
- `shell_cfg.h:121-126`：历史命令最多 5 条；`shell_cfg.h:177-184`：`SHELL_GET_TICK()` 默认 0 → **双击 Tab 显示帮助不可用**（`shell.c:1628` 的 `if (SHELL_GET_TICK())` 不成立），单击 Tab 补全仍正常。
- `Board_Shell.c:13-20`：`s_shell_buffer[512]`，`SHELL_HISTORY_MAX_NUMBER=5` → `shell.c:190` 的 `bufferSize = 512 / (5 + 1) = 85`，单行最多 **84** 个字符（`shell.c:824`：`length >= bufferSize - 1` 时拒绝）。

**实际生效的按键表（`shell.c` 的 `SHELL_EXPORT_KEY`）**

| 按键 | 键值/字节 | 源码位置 | 实际函数与语义 |
| --- | --- | --- | --- |
| Tab | `0x09000000` | `shell.c:1658` | `shellTab` (`shell.c:1564-1657`)：空行列出全部命令+提示符；唯一匹配补全整个命令名；多匹配列候选、回显提示符并补公共前缀；无匹配不变 |
| Backspace | `0x08000000`、`0x7F000000` | `shell.c:1670-1673` | 都绑定 `shellBackspace` → `shellDeleteByte(shell, 1)`（`shell.c:1666-1669`, `868-908`）：删光标前字符 |
| Delete | `0x1B5B337E`（`ESC [ 3 ~`） | `shell.c:1685-1686` | `shellDelete` → `shellDeleteByte(shell, -1)`（`shell.c:1681-1684`, `868-908`）：删除**光标处**字符；光标在行尾时直接返回（`shell.c:873-876`） |
| Enter | `0x0A000000`、`0x0D000000` | `shell.c:1699-1710` | 都绑定 `shellEnter` (`shell.c:1694-1698`)；`0x0D0A0000` 的 CRLF 分支未启用（`shell_cfg.h:101`） |
| ↑ / ↓ | `0x1B5B4100` / `0x1B5B4200` | `shell.c:1510`, `1522` | `shellUp`/`shellDown` → `shellHistory`（`shell.c:1356-1436`），最多 5 条历史 |
| ← / → | `0x1B5B4400` / `0x1B5B4300` | `shell.c:1538-1539`, `1555-1556` | `shellLeft`/`shellRight`：左右移动光标；左移写 `\b`，右移回显经过字符 |
| 其他 | — | `shell.c:1767-1844` | 未匹配任何按键的字节进入 `shellNormalInput`（`shell.c:1445-1449`）→ `shellInsertByte`（`shell.c:821-859`）当普通输入 |

**源码核对的具体结论**

1. **Delete 与方向键确实受支持**，不是“只能 Backspace/Tab”。`ESC[3~` 删除光标处字符；`←/→` 移动；`↑/↓` 取历史。我们在界面上真实发送这些序列，并在 Mock 测试中验证了“在行中删除后重新插入并执行 help”的完整语义。
2. **Backspace 用 `0x7F`**：现代终端惯例，且 `shell.c:1673` 明确绑定。`0x08` 也被接受（`shell.c:1671`），但本客户端不混用。
3. **Enter 只发 `0x0D`**：因为 `shell_cfg.h` 同时启用 CR 与 LF 且禁用 CRLF 组合；发 `0D 0A` 会执行两次 `shellEnter`（空行第二次也会打印 `\r\n` + 提示符），造成双提示符。`tests/test_ui.py::test_tab_completion_and_enter_cr_only` 断言发送流中不含 `\r\n`。
4. **Tab 双击帮助不可用**：固件未定义 `SHELL_GET_TICK`，`shellTab` 中双击帮助分支不会执行；只有单击补全。这是固件配置限制，不是客户端问题。
5. **Ctrl-C / Ctrl-L 原生不支持**：在 `shell.c` 中没有任何 `0x03`/`0x0C` 的 `SHELL_EXPORT_KEY`。`shellHandler` 未匹配时把字节交给普通输入；因此直接发送 `0x03`/`0x0C` 会被插入当前行并可能污染命令。客户端的处理：
   - `Ctrl+C`（无选区）与 `Ctrl+U`：发送 **`Home + 90×Delete`**，用 LetterShell 真正支持的 `←` 与 `Delete` 清空整行并回到提示符，**不发送 `0x03`**。该序列对行缓冲上限 84 是完备的；光标在任意位置都能先回行首再逐个删除。
   - `Ctrl+L`：只清本地显示，不发送 `0x0C`；MCU 行缓冲不受影响（再按 Enter/继续输入时设备仍按原行处理）。
   - 如果确实要发原始 `0x03`/`0x0C`，用“原始字节…”对话框可显式发送（后果由使用者确认，通常会进命令行）。
6. **Home/End 原生不支持**：没有对应 `SHELL_EXPORT_KEY`。若直接发常见的 `ESC[H`/`ESC[F`，Key 匹配失败后尾字符会被当普通输入；因此客户端用 90 次 `←`/`→` 模拟，覆盖 84 字符上限。仅当存在未预期的大量外部输入时 Unbounded，但行缓冲 84 上限使其确定。
7. **Esc、Insert、PageUp/PageDown、F 键**：无原生绑定；客户端不发送（Esc 仅取消选区，F1 打开帮助，PageUp/Down 本地滚动）。这样不会像通用串口助手那样把 `ESC[A` 解析残片当乱码/字符塞进行。
8. **TAB 不导致 UI 焦点跳走**：Tk 的 `<KeyPress>` 绑定对所有按键 `return "break"`，Tab/Shift+Tab 均被拦截；`tests/test_ui.py::test_realtime_keys_and_no_local_echo_duplication` 验证按 Tab 后焦点仍在终端控件。
9. **DTR/RTS**：固件 `USART1` 配置 `HwFlowCtl = UART_HWCONTROL_NONE`，`Board_Console.c` 也不操作 DTR/RTS；所以这两个引脚只影响 USB-UART 桥/外部电路，不参与 LetterShell 协议。客户端默认都关闭，连接后可通过勾选框实时设置；设置失败只提示不中断连接（`serial_link.py` 捕获）。真实硬件上 DTR/RTS 的电气效果（是否复位板子）**未在 COM8 上实测**。
10. **Enter 后设备回显行为**：LetterShell 在 `shellExec` 中写 `\r\n`，执行完命令后 `shellEnter` 再写 `\r\n` + 提示符；所以命令输出与下一个提示符之间通常有一空行，这是固件原生输出（Mock 也按此模拟）。

**固件命令清单（供 Tab 补全/快捷命令参考）**：`help users cmds vars keys clear sh`（`shell.c` 内置）以及 `sdinfo sdmount sdtest sdblk ls cd heap`、`ekf`、`flow`、`lcdtest logo`、`log cpu lograte`、`motor can imu bench`（`BSP/Src/Board_Shell*.c` 的 `SHELL_EXPORT_CMD`）。

---

## 5. 显示与 ANSI 支持

**只渲染设备输出，不本地回显**。`ansi_terminal.py` 独立于 Tk，可单测；Tk 端按行差异增量刷新，只替换变化的尾部行。

| 类别 | 支持情况 |
| --- | --- |
| 控制字符 | `CR`（回到列 0，覆盖写）、`LF`（换行并回到列 0；兼容只发 LF 的设备与 CRLF）、`BS`（光标左移；LetterShell 自身发送 `\b 空格 \b` 完成擦除）、`TAB`（跳到 8 列制表位）、`BEL`/其余 C0/DEL 丢弃 |
| 清屏/擦除 | `ESC[2J`（清当前屏，保留已滚出屏幕的历史）、`ESC[3J`（同时清历史）、`ESC[J 0/1`、`ESC[K 0/1/2`、`ESC[X` |
| 光标 | `ESC[H`/`ESC[f`、`ESC[A/B/C/D`、`ESC[E/F`、`ESC[G`、`ESC[d`、`ESC 7`/`ESC 8` 保存恢复 |
| 颜色 | SGR：`0` 重置、`1` 粗体、`22` 取消粗体、`30-37/90-97` 前景、`40-47/100-107` 背景、`39/49` 默认色、`38;5;n`/`48;5;n` 256 色、`38;2;r;g;b`/`48;2;r;g;b` 真彩色；未知 SGR 忽略 |
| 其他序列 | OSC（窗口标题）、DCS/SOS/PM/APC、`ESC[?25l/h`、`ESC[?1049h/l`、`ESC[6n` 等安全吞掉；不显示 ESC 字符 |
| 不支持的 | 滚动区域 DECSTBM、备用屏幕缓冲内容切换、字符宽度 wcwidth（CJK 按 1 列计算，显示不保证等宽对齐） |
| 历史 | 屏幕 110 列 × 32 行；滚出屏幕的行进入最多 5000 行滚动历史；行尾空格会被裁掉（提示符 `letter:/$ ` 显示为 `letter:/$`，但字节与复制内容不受影响） |
| 清屏区别 | 本地“清屏”/`Ctrl+L` 清屏幕+历史；设备 `clear`（`ESC[2J ESC[1H`）只清屏幕，保留历史 |

**已知渲染边界**：固定 110 列，窗口变窄时用水平滚动条；单行超过 110 字符由终端自动折到下一行；极长连续输出可能触发回滚，但不会丢转义解析状态（转义序列跨串口分片也能正确拼接，测试覆盖）。若设备输出纯二进制非 UTF-8 数据，非法字节会显示为 ``，不会崩溃；需要看原始字节请使用日志（十六进制转义）或原始字节工具。

---

## 6. 测试与验证状态

完整命令、原始输出与逐项映射见 [TEST_REPORT.md](TEST_REPORT.md)。测试脚本全部在 `tests/` 下。

### 已运行的验证（本机，2026-12-27）

| 验证 | 命令 | 结果 |
| --- | --- | --- |
| 启动 smoke（经 `.bat`，Mock，不开串口） | `start_serial_shell.bat --smoke-test` | **exit 0**；12 项 SMOKE PASS，见 `docs/smoke.log` |
| 全部 Python 测试（经 `.bat`） | `run_tests.bat` | **exit 0**；`Ran 49 tests ... OK`，`SUMMARY: run=49 failures=0 errors=0 skipped=0`，见 `docs/test_output.log` |
| 按键映射单测 | `test_keymap_terminal.py` | 33 项通过：字节、修饰键、Ctrl/Alt、Home/End、取消行序列、原始字节解析、ANSI 解析/清屏/颜色/历史/UTF-8 分片 |
| 真实 Tk 事件 + Mock UI | `test_ui.py` | 11 项通过：真实 `<KeyPress-Tab/Delete/BackSpace/Left/Up/Return>` 发送字节、无本地双回显、Delete 行中删除、历史、Ctrl+C 取消行、Ctrl+L 本地清屏、Home/End、复制/粘贴/全选、日志、原始字节、断开/重连、真实模式不自动连接、启动 smoke |
| pyserial `loop://` 回环 | `test_serial_loopback.py` | 5 项通过：`hello` 与 `ESC[3~\r\t\x7f\x00\xff` 原样回环、DTR/RTS 控制、非法参数、未连接发送、端口只读枚举 |
| 真实模式启动（不连接） | `test_ui.py::RealStartupTests` | 通过：默认 COM8/115200/8N1、DTR/RTS 关、未连接、无 `SerialLink` 实例、按键不缓存；带 `--no-port-scan`，不触碰 COM8 |

**测试环境**：Windows，Python 3.9.13（64-bit）+ Tk 8.6 + pyserial 3.5。Python 3.7.4 仅确认可导入 Tk 与 `vendor/serial`，**完整 smoke 在 3.7 上曾挂起未退出**（详见 TEST_REPORT），请优先使用 `py -3`（本机为 3.9）；`start_serial_shell.bat` 也是先尝试 `py -3`。测试只使用 `MockShellLink`、pyserial `loop://` 虚拟串口和（真实模式启动测试的）无串口枚举路径；**没有打开 COM8 或任何真实 COM 口**。

### 尚未验证（需要真实 COM8 时补测）

- **未做真实 COM8/真机 LetterShell 收发测试**：按任务约束，主智能体正在用 COM8 做 EKF/电机测试，本客户端**没有打开 COM8**。因此以下内容属于“按源码核对 + Mock 验证”，不是实机观测：
  - 实际 COM8 的 DTR/RTS 电气效果；
  - 真机 Tab 补全输出、Delete/方向键回显画面与 Mock 的逐字节一致性；
  - 真机 `clear`、`help`、`ekf status` 等实际输出排版；
  - USB 拔出/重插、驱动异常断开时的恢复行为（代码有错误事件与提示，仅 loopback/Mock 验证）。
- 真机验证清单（等 COM8 释放后，由用户/主智能体执行）：
  1. 打开 `start_serial_shell.bat`，确认 COM8/115200/8N1，先不要点连接，确认没有自动占用（阅读 `docs` 或观察主智能体测试不中断）；
  2. 点连接，按 Enter 看到 `letter:/$`；
  3. 输入 `ek` + Tab → 应补成 `ekf`；输入 ` status` + Enter → 应显示 EKF 状态；
  4. 输入 `helpx`，← 一次，Delete → 应删掉 `x`；Enter → 应执行 `help`；
  5. 输入 `heap`、`help` 回车后，按 ↑ 两次应出现 `heap`；←/→ 移动光标；
  6. 输入一串字符后 Ctrl+C → 应清空当前行、不出现 `Command not Found`；再输入 `heap` Enter 应正常；
  7. 执行 `clear` → 干净清屏并出现提示符；本地“清屏”按钮与 Ctrl+L 不改变 MCU 行缓冲；
  8. 勾选/取消 DTR/RTS 观察是否影响板子（若影响复位，保持关闭）；
  9. 开始日志，执行几条命令，停止后检查 `logs/serial_*.log` 时间戳与 RX/TX；
  10. 用鼠标选中输出 → Ctrl+C 复制 → 粘到记事本核对；Ctrl+V 粘贴 `heap` 应执行。
- 真机若发现与本 README 不一致，请以真机为准并反馈；按键映射集中在 `keymap.py`，可一处调整。

### 复现测试

```bat
cd /d D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Tools\SerialShell
run_tests.bat
start_serial_shell.bat --smoke-test
```

单独运行某个测试（`PYTHONPATH` 自动由批处理设置；直接 `py -3` 时需把本目录与 `vendor` 加入 `PYTHONPATH`）：

```bat
set PYTHONPATH=%CD%;%CD%\vendor
py -3 -m unittest tests.test_ui tests.test_keymap_terminal tests.test_serial_loopback -v
```

---

## 7. 已知限制与注意事项

1. **不要和主智能体的 COM8 测试同时打开 COM8**。本软件不自动连接；但一旦手动点“连接”，会与占用 COM8 的程序冲突。当前交付未使用 COM8。
2. **Ctrl+C 与“复制”共用**：有文本选区时 Ctrl+C 复制；想取消当前行，先按 Esc 取消选区（或直接点一下终端空白处）再 Ctrl+C。想强制复制可 Ctrl+Shift+C。这是 GUI 终端常见折中。
3. **Ctrl+C 取消行是客户端模拟**（`Home + 90×Delete`），不是原生 `0x03`；在 115200 下会发送约 630 字节并触发设备重绘，长行可能看到短暂刷写，属于正常现象；空行时也是安全无操作。
4. **Home/End 用 90 次方向键模拟**，在 115200 下约 270 字节；如果设备端有人为插入超过 84 字符的非法状态，可能不能完全到头。
5. **Tab 双击帮助不可用**（固件未定义 `SHELL_GET_TICK`）；单击 Tab 补全正常。
6. **Delete 在行尾无操作**；行尾删除请用 Backspace（与 LetterShell 源码一致）。
7. **没有原生 Ctrl-L / Ctrl-A / Ctrl-E / Insert / PageUp / PageDown / Esc**；客户端采用本地动作或忽略，避免发送导致输入行被污染。见第 4 节。
8. **Enter 只发 CR**。若未来固件改为只支持 LF 或启用 CRLF，请修改 `keymap.py` 的 `ENTER_BYTE` 或固件配置；当前 `SHELL_ENTER_CR=1` 支持 CR。
9. **固定 110×32 网格**：窗口拉大不会增加列数；很宽的输出靠水平滚动条；没有动态重排（resize 重排）功能。CJK 宽字符按 1 列计算，可能对齐不完美。字母命令不受影响。
10. **本地清屏不会清除 MCU 行缓冲**；设备 `clear` 才清屏。本地清屏后提示符消失是正常的，按 Enter 或继续输入后设备回显会出现。
11. **重新连接会清空当前显示**（`_connect` 里 `terminal.reset()`），便于新会话观察；日志文件不受影响（若之前已停止）。断开时保留显示。
12. **DTR/RTS**：默认关闭；连接后切换通过 IO 线程异步应用，成功/失败显示在提示栏。某些驱动不支持 DTR/RTS 时仅警告、不中断连接；真实复位/电平效果未在 COM8 验证。pyserial 打开端口时可能短暂按默认状态驱动 DTR/RTS，再立刻设为关闭；若你的板子接有自动复位电路，请先确认或改用不带自动复位的连接方式。
13. **pyserial 打开端口时**会清掉驱动层可能积压的旧输入吗？本实现不主动 `reset_input_buffer()`，因此连接时驱动缓冲中已有的设备输出会显示；如果设备提示符是连接前发的且驱动已丢弃，按 Enter 重新获取。若看到杂散旧字节，按 Enter/清屏即可。
14. **日志是转义文本而非原始二进制**：便于查看时间戳与 RX/TX，但若需要逐字节协议分析，可由日志中的 `\xNN` 还原或改用其他工具；转义规则见 3.3。UTF-8 多字节若恰好跨 RX 分片，日志里可能短暂出现 ``；终端渲染使用增量解码器不受影响。
15. **只在 Windows 上设计与测试**（Tkinter + pyserial + `os.startfile`）；其他系统未验证。需要桌面会话与 Tkinter（Windows 官方 Python 自带）。
16. **原始字节对话框**严格按十六进制解析；一次最多 4096 字节。它绕过按键语义，发送 `ESC[2J` 等不会自动成为 LetterShell 命令（见 3.3 注意）。
17. **没有代码签名**；首次运行 `.bat` 若被 SmartScreen 拦截，选择“仍要运行”即可（纯 Python 脚本，可直接查看源码）。
18. **未实现**：多标签/多端口同时连接、XMODEM/ZMODEM、发送文件、自动重连、时间戳显示在终端（日志有）、主题切换、自定义字体/字号的界面选项、命令历史本地持久化、快捷键自定义。按“先保证可用”原则，这些留作后续增强。
19. **刷新/枚举**：启动时调用 `comports()` 只读枚举（不打开端口）；如果连只读枚举也不想发生，可加 `--no-port-scan`。默认下拉会保留 `COM8` 即使当前未检测到（便于排障），但会用“未检测到该端口”提示。
20. **Python 版本**：完整测试/启动 smoke 在 **Python 3.9.13** 上通过；Python 3.7.4 仅确认 Tk 窗口与 `vendor/serial` 可导入，完整 `--smoke-test` 曾在 3.7 上挂起（>90 s 未退出，原因未定位）。启动脚本优先选 `py -3`；若机器上 `py -3` 不存在而只有 3.7，建议安装 Python 3.9+，或先用 `--mock` 观察是否是同一问题并反馈。不要用 32 位 3.7 作为首选运行环境。

---

## 8. 文件清单

| 路径 | 作用 |
| --- | --- |
| `start_serial_shell.bat` | 双击启动（真实串口/演示/冒烟）；自动定位 `py -3`/`python` 与 `vendor` |
| `run_tests.bat` | 运行全部 Python 测试 |
| `serial_shell.py` | 主程序：Tk UI、连接控制、日志、复制粘贴、原始字节、快捷键、Mock/冒烟 |
| `keymap.py` | 按键 → LetterShell 字节/本地动作映射（含 Home/End、Ctrl+C 取消行序列） |
| `ansi_terminal.py` | 无 Tk 依赖的 ANSI 终端缓冲区（CSI/SGR/OSC、滚动历史、渲染快照） |
| `serial_link.py` | pyserial 后台 IO 线程、DTR/RTS、事件队列、只读端口枚举 |
| `mock_shell.py` | 演示/测试用 Mock LetterShell 与 MockShellLink（不碰真实串口） |
| `tests/test_keymap_terminal.py` | 按键映射、原始字节解析、ANSI 终端单测 |
| `tests/test_ui.py` | 真实 Tk 事件 + Mock 集成、复制粘贴、日志、连接状态、真实模式不自动连接、CLI 冒烟 |
| `tests/test_serial_loopback.py` | pyserial `loop://` 回环、DTR/RTS、错误路径 |
| `tests/run_tests.py` | 测试发现与汇总（`run_tests.bat` 调用） |
| `vendor/serial/` | 随附 pyserial 3.5 纯 Python 源码（BSD 3-Clause，见 `vendor/THIRD_PARTY_NOTICES.md`） |
| `assets/app_icon.png` | 窗口图标 |
| `docs/screenshot.png` | Mock 模式界面截图（`help`、`ekf status`、Tab 补全 `imu`） |
| `docs/smoke.log` / `docs/test_output.log` | 本次启动 smoke 与测试原始输出 |
| `TEST_REPORT.md` | 测试记录、证据、字节映射与未验证项 |
| `logs/` | 运行时生成的日志目录（`.log` 已 gitignore） |

---

## 9. 常见问题

**Q：双击后窗口闪一下就没了 / 提示找不到 Python？**
A：看 `start_serial_shell.bat` 控制台提示。需要 Python 3 + Tkinter（Windows 官方 Python 自带）；本目录已带 pyserial。可在命令行运行 `start_serial_shell.bat` 查看完整错误。

**Q：连接 COM8 提示被占用？**
A：COM8 正被别的程序占用（例如主智能体的烧录/EKF 测试、另一个串口助手）。关闭占用程序后再连；本软件不会自动抢占。不要在两个程序里同时操作同一个串口。

**Q：为什么按 Tab 后没有弹出帮助，而是补全了？**
A：固件 `SHELL_GET_TICK()` 未定义，双击 Tab 帮助分支不会执行；这是 LetterShell 配置限制。单击 Tab 补全正常。可输入 `help` 查看命令。

**Q：按 Delete 没反应？**
A：Delete 只删除**光标处**字符；光标在行尾时无操作。用 Backspace 删行尾，或先按 ← 把光标移到要删的字符上。

**Q：按 Ctrl+C 没有出现 `^C`，而是把整行删了？**
A：LetterShell 不支持原生 Ctrl-C；我们本地用 Home+Delete×90 清空当前行，因此看到的是行内容被删掉而不是 `^C`。有选区时 Ctrl+C 仍然是复制。

**Q：输入的字出现了两遍？**
A：正常不会。客户端不做本地回显；两遍通常意味着设备本身既回显又被别的程序/回环重复发送。可先看 `docs/screenshot.png` 或 `--mock` 验证；若真机出现请记录日志反馈。

**Q：Ctrl+L 后提示符没了？**
A：Ctrl+L/清屏按钮只清本地显示，MCU 还停在原输入行；按 Enter 或继续输入，设备回显/提示符会重新出现。想连 MCU 屏幕一起清，用 `clear` 命令。

**Q：怎么只验证软件、不碰 COM8？**
A：`start_serial_shell.bat --mock` 或 `--smoke-test`；测试脚本只用 Mock 与 `loop://`。

---

## 10. 后续可做（按优先级）

1. 等 COM8 释放后按第 6 节清单做真机验证，记录结果与截图；必要时微调（如 DTR/RTS 默认值、快捷命令）。
2. 可选增强：终端字号调节、自动重连、日志“打开文件”按钮、把日志同时保存原始二进制 `.bin`、命令历史本地持久化、Win32 原生控制台兜底。
3. 若 LetterShell 未来开启 `SHELL_GET_TICK` 或修改 Enter/Ctrl 键绑定，更新 `keymap.py` 与 README 第 4 节即可。

---

*本工具仅位于 `Tools/SerialShell/`；未修改 `OpenLib/`、`BSP/`、`Core/`、`AGENTS.md`、`README.md` 等工程文件。核对的 LetterShell 源码行号以本工作区当前版本为准。*

---

## 11. 主智能体真机 COM8 补充验证（2026-12-27）

交付后由主智能体用本软件的 `SerialLink` 在真实 **COM8 / 115200 / 8N1**（远程 CMSIS-DAP UART，
EKF 正在运行）上补测：

| 操作 | 发送字节 | 实测结果 |
| --- | --- | --- |
| 空 Enter | `0D` | 返回 `letter:/$` 提示符，无报错 |
| `helpp` + ← + Delete + Enter | `helpp` `1B 5B 44` `1B 5B 33 7E` `0D` | 准确执行 `help`，返回完整 Command List（证明 Delete 真机生效） |
| `im` + Tab | `im` `09` | 设备回显补全为 `imu`（`im\b \b...imu`） |
| 补全后 Enter | `0D` | 执行 `imu`，输出 `imu test | decode | status | live | init` 用法 |

说明：这是用本软件的真实串口后端做的字节级验证，不是 Tk 窗口人工点击；`--mock`、
`--smoke-test` 与 `run_tests.bat`（49 项）均已通过。真机 GUI 的鼠标操作/日志按钮/复制粘贴
仍建议用户实际点一遍确认。
