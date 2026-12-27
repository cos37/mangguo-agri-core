# Mangguo SerialShell — LetterShell 实时串口终端

给 Mangguo AgriCore（STM32F407VET6 + LetterShell 3.2.4）用的 Windows 小软件：**按一个键就立刻把该键发给 MCU**，不再等 Enter；完整使用 LetterShell 的 Tab 补全、Del/Backspace、左右移动、上下历史，同时把设备回显、ANSI 清屏/颜色安全地显示出来。

> 工作区：`D:\micor_process_prj\mangguo\CoreBoard\Mangguo`
> 本工具所有文件都在 `Tools/SerialShell/` 下，未修改工程其他文件（BSP/固件/`Board_Control`/`Board_Motor` 均未动）。
> 开发阶段测试使用内置 Mock 与 pyserial `loop://` 回环；交付后在真实 COM8 上补测过 Delete/Tab（第 11 节），
> **2026-12-27 修复“不捕捉键盘输入”后**又做了焦点/NumLock 回归与真实 COM8 的 `help`/Tab 验证（第 11.1 节）。
> 软件仍不会自动打开串口，也不会烧录固件。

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

### 3.2.1 焦点、NumLock 与中文输入法（2026-12-27 键盘修复）

- **NumLock 开/关都可以**：旧版把 Windows Tk 的 NumLock 状态位（`state` 的 `0x8`）误当成 Alt，NumLock 开启时每个真实按键都会被吞掉（状态栏提示“Alt 组合键未映射（不发送）”）。现已改为 Windows 上只把 `0x20000` 当 Alt。详见第 11.1 节与 `keymap.py` 文件头。
- **焦点**：启动后约 80 ms 自动把焦点放到终端；点击主窗口任意非输入区域（按钮/标签/滚动条/禁用控件）都会把焦点带回终端；焦点停在 root/按钮上时窗口级 `<KeyPress>` 兜底仍会捕获并发送；窗口重新激活时若焦点丢失也会恢复。终端显示区始终是 `disabled`，只显示设备回显和选择文本，绝不会被本地键入字符污染。
- **端口/波特率下拉框例外**：它们可编辑（可手输 COM 号），在可编辑状态下点击后焦点留在输入框里，此时键入用于编辑端口，不会发给 MCU；按 Enter 或点回终端后恢复直通。连接后下拉框变灰，点击它会自动回焦终端。
- **中文输入法**：输入法处于**中文模式**时，按键会先被输入法组合（状态栏提示“输入法正在组合输入…”），请按 Shift 切到英文输入法后再输 LetterShell 命令；IME 提交后的字符（含中文）仍按 UTF-8 发送。粘贴/“原始字节”对话框不受输入法影响。
- **对话框**：F1 帮助和“原始字节…”是独立 Toplevel，键盘不会误发给 MCU；关闭后焦点自动回终端。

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

### 已运行的验证（本机，2026-12-27；含键盘修复回归）

| 验证 | 命令 | 结果 |
| --- | --- | --- |
| 启动 smoke（经 `.bat`，Mock，不开串口） | `start_serial_shell.bat --smoke-test` | **exit 0**；12 项 SMOKE PASS，见 `docs/smoke.log` |
| 全部 Python 测试（经 `.bat`） | `run_tests.bat` | **exit 0**；`Ran 59 tests ... OK`，`SUMMARY: run=59 failures=0 errors=0 skipped=0`，见 `docs/test_output.log` |
| 按键映射单测 | `test_keymap_terminal.py` | **35 项**通过：字节、修饰键、Ctrl/Alt、Home/End、取消行序列、原始字节解析、ANSI 解析/清屏/颜色/历史/UTF-8 分片；**新增 NumLock（state=8）下全部按键/功能键/Ctrl 组合仍发送、IME 提交字符优先于异常 keysym、`??` 组合键提示** |
| 真实 Tk 事件 + Mock UI | `test_ui.py` | **19 项**通过：真实 `<KeyPress-Tab/Delete/BackSpace/Left/Up/Return>` 发送字节、无本地双回显、Delete 行中删除、历史、Ctrl+C 取消行、Ctrl+L 本地清屏、Home/End、复制/粘贴/全选、日志、原始字节、断开/重连、真实模式不自动连接、启动 smoke；**新增键盘捕获回归 8 项**：state=8 真实按键→字节、Ctrl 组合、按钮/root 焦点兜底、点击回焦、可编辑端口下拉不劫持、原始字节对话框隔离、窗口 FocusIn/Map 聚焦、真实模式映射后聚焦（不碰 COM8） |
| pyserial `loop://` 回环 | `test_serial_loopback.py` | 5 项通过：`hello` 与 `ESC[3~\r\t\x7f\x00\xff` 原样回环、DTR/RTS 控制、非法参数、未连接发送、端口只读枚举 |
| 真实模式启动（不连接） | `test_ui.py::RealStartupTests` | 通过：默认 COM8/115200/8N1、DTR/RTS 关、未连接、无 `SerialLink` 实例、按键不缓存；带 `--no-port-scan`，不触碰 COM8 |
| 真实键鼠注入（Mock 链路，手动） | 见 TEST_REPORT 第 5 节 | 修复后 NumLock 开、真实 `SendInput`+鼠标点击：`help`、Tab/BackSpace/Delete/方向键/Home/End、Ctrl+C、点击“复制”/禁用控件后输入、root 兜底均发送正确字节（外部窗口抢前台/串键的说明见 TEST_REPORT；Enter 以确定性回归与 COM8 smoke 为准） |
| 真实 COM8 只读 smoke（手动） | `SerialLink` / 真实 GUI 事件 | 修复后 COM8/115200：`\r`→`letter:/$ `；`help\r`→`Command List:`（1775 B）；GUI 中 state=8 的 `help`+Enter、`hel`+Tab+Enter 均得到 Command List；测试后端口已关闭 |

**测试环境**：Windows，Python 3.9.13（64-bit）+ Tk 8.6.12 + pyserial 3.5。Python 3.7.4 仅确认可导入 Tk 与 `vendor/serial`，**完整 smoke 在 3.7 上曾挂起未退出**（详见 TEST_REPORT），请优先使用 `py -3`（本机为 3.9）；`start_serial_shell.bat` 也是先尝试 `py -3`。**自动化测试只使用** `MockShellLink`、pyserial `loop://` 虚拟串口与真实模式的无串口启动路径，不打开 COM8；真实 COM8 验证是单独的短时只读 smoke（发送 `help`/`hel` 后立即关闭），**没有杀占用进程、没有强制占用、没有烧录固件、没有改 BSP/固件**。

### 仍需用户人工确认的部分

- 真实物理键盘在您的桌面会话下的最终观感（自动化注入已覆盖核心路径；物理键盘 + 中文输入法组合行为建议实际按一遍）。
- 中文输入法处于**中文模式**时的组合/候选窗口行为（这是输入法本身行为；命令输入时按 Shift 切英文，见 3.2.1 节）。
- 真机 `clear`、`ekf status` 等实际输出排版；DTR/RTS 电气效果；USB 热拔插/驱动异常断开恢复（仅 loopback/Mock 验证）。
- 真机验证清单（COM8 空闲时）：
  1. **关闭旧的 SerialShell 窗口/进程**，重新双击 `start_serial_shell.bat`（旧进程不会热更新）；
  2. 确认状态栏为“输入已聚焦”；直接输 `help` 回车 → 应出现 Command List（NumLock 开/关都应正常）；
  3. 输入 `ek` + Tab → 补成 `ekf`；` status` + Enter → 显示 EKF 状态；
  4. 输入 `helpx`，← 一次，Delete → 删 `x`；Enter → 执行 `help`；
  5. 点击“复制”（即使没有选区）、状态栏、禁用控件、端口下拉（连接后变灰）后再打字 → 仍应直通；
  6. 打开“原始字节…”输入 `0D` 回车发送；在输入框里打字不应发给 MCU；Esc 关闭后焦点回终端；
  7. 输入一串字符后 Ctrl+C → 清空当前行；执行 `clear` → 干净清屏；日志、复制/粘贴按 3.3 节核对。
- 真机若发现与本 README 不一致，请以真机为准并反馈；按键映射集中在 `keymap.py`，焦点/绑定逻辑集中在 `serial_shell.py` 的“focus”节。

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

1. **不要和主智能体的 COM8 测试同时打开 COM8**。本软件不自动连接；但一旦手动点“连接”，会与占用 COM8 的程序冲突。若打开失败，先关闭占用程序（本软件不会杀进程/抢占）；2026-12-27 的真机 smoke 是在确认 COM8 空闲后短时只读执行并立即关闭的。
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
21. **键盘焦点 / NumLock / 输入法**：NumLock 开/关均已支持；点击主窗口非输入区域会把焦点带回终端，但**可编辑的端口/波特率下拉框**在编辑状态下会接收键入（不发给 MCU），按 Enter 或点回终端恢复直通。中文输入法中文模式下按键先在输入法内组合（状态栏有提示），按 Shift 切英文；IME 提交后的字符按 UTF-8 发送。详见 3.2.1 与 11.1。

---

## 8. 文件清单

| 路径 | 作用 |
| --- | --- |
| `start_serial_shell.bat` | 双击启动（真实串口/演示/冒烟）；自动定位 `py -3`/`python` 与 `vendor` |
| `run_tests.bat` | 运行全部 Python 测试 |
| `serial_shell.py` | 主程序：Tk UI、连接控制、日志、复制粘贴、原始字节、快捷键、Mock/冒烟；窗口级按键兜底、点击回焦、延迟/激活聚焦（见“focus”节） |
| `keymap.py` | 按键 → LetterShell 字节/本地动作映射（含 Home/End、Ctrl+C 取消行序列）；Windows NumLock(Mod1=0x8) 不再误判为 Alt，输入法提交字符优先 |
| `ansi_terminal.py` | 无 Tk 依赖的 ANSI 终端缓冲区（CSI/SGR/OSC、滚动历史、渲染快照） |
| `serial_link.py` | pyserial 后台 IO 线程、DTR/RTS、事件队列、只读端口枚举 |
| `mock_shell.py` | 演示/测试用 Mock LetterShell 与 MockShellLink（不碰真实串口） |
| `tests/test_keymap_terminal.py` | 按键映射（含 NumLock state=8、IME 异常 keysym）、原始字节解析、ANSI 终端单测（35 项） |
| `tests/test_ui.py` | 真实 Tk 事件 + Mock 集成、复制粘贴、日志、连接状态、真实模式不自动连接、CLI 冒烟、**键盘捕获回归 8 项**（19 项） |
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

**Q：旧版打字完全没反应 / 状态栏提示“Alt 组合键未映射（不发送）”？**
A：这是 2026-12-27 已修复的 bug。Windows Tk 在 NumLock 开启时给每个真实按键的 state 带 `0x8`（Mod1 槽位 = NumLock），旧版把这个位误当成 Alt，于是每个键都被吞掉。现在 Windows 上只把 `0x20000` 当 Alt，NumLock 开/关都能正常输入。**必须关闭旧窗口/旧 `python serial_shell.py` 进程后重新运行 `start_serial_shell.bat` 才会生效**（Python 脚本不会热更新）；无需改 NumLock、键盘布局或驱动，也无需改固件。若看到“输入法正在组合输入…”提示，说明处于中文输入法模式，按 Shift 切英文即可。

**Q：点了“复制”、状态栏或禁用的下拉框之后打字没反应？**
A：旧版 `<KeyPress>` 只绑在终端 Text 上；点击“复制”（无选区）会把焦点留在按钮上，点击禁用控件会把焦点丢到 root/None，后续按键就丢了。现已加窗口级按键兜底、点击非输入区域自动回焦、启动延迟聚焦、窗口重新激活丢焦恢复。端口/波特率下拉框在可编辑时是例外（此时在编辑 COM 号，不发给 MCU）；连接后它们变灰，点击会自动回焦终端。若仍异常，点一下终端显示区即可。

**Q：修复后需要重启/重装吗？**
A：只需重启窗口：关闭旧窗口后重新双击 `start_serial_shell.bat`。`keymap.py`/`serial_shell.py` 是纯 Python 脚本，每次启动从磁盘加载，无需 pip 安装、无需重新编译或烧录固件（本次未改 BSP/固件）。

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
`--smoke-test` 与 `run_tests.bat`（当时 49 项）均已通过。真机 GUI 的鼠标操作/日志按钮/复制粘贴
仍建议用户实际点一遍确认。

---

### 11.1 2026-12-27 键盘输入捕获修复（用户反馈“不捕捉/不响应键盘输入”）

### 根因（具体到代码）

1. **主因：`keymap.py` 把 Windows Tk 的 NumLock 状态位 `0x8` 当成了 Alt。**
   - Windows 版 Tk 的修饰键映射（`win/tkWinKey.c` 的 `XGetModifierMapping`）是
     `Mod1=VK_NUMLOCK`、`Mod2=VK_MENU`、`Mod3=VK_SCROLL`；`win/tkWinX.c` 的 `GetState`
     据此生成 `event.state`。本机 Tk 8.6.12 用真实 `SendInput` 实测：
     - NumLock **开**：plain `a` → `state=8`，Shift+a → `9`，Ctrl+a → `12`；
     - NumLock **关**：plain `a` → `state=0`，Shift+a → `1`，Ctrl+a → `4`。
   - 旧 `keymap.ALT_MASK = 0x0008 | 0x20000`；`map_key()` 在映射任何键之前先判断
     `alt = state & ALT_MASK`，因此 NumLock 开启时**每个真实按键**都返回
     `IGNORE("Alt 组合键未映射（不发送）")`，串口收不到任何字节。状态栏会短暂显示该提示。
   - 旧测试用 `event_generate("<KeyPress-a>")`（state 默认为 0），所以 49 项全过却没有覆盖真实
     state；修复前用 `event_generate(..., state=8)` 即可稳定复现“无字节发送 + Alt 提示”。
2. **次因：`<KeyPress>` 只绑在 `self.text`（`serial_shell.py` 旧第 422 行），焦点被点击带走后按键丢失。**
   - 启动时焦点其实已在 Text 上（真实 `focus_get()` 验证），disabled Text 本身也能收到 KeyPress
     （只要焦点在它上面）；但真实点击“复制”（无选区）后焦点会留在按钮上，点击禁用控件
     （连接后变灰的端口/波特率下拉框、刷新等）会把焦点丢到 root/None；旧版没有窗口级兜底，
     后续按键不再触发 `_on_key`。`_focus_terminal()` 只在少数命令后调用，且只有 `focus_set()`，
     没有窗口映射后延迟聚焦/激活恢复。
3. **中文输入法相关（加固）**：Tk 在 IME 提交/切换瞬间可能给出错误 keysym 而 char 正确
   （实测 `keysym='F1'` 但 `char='p'`、`'8'`/`'h'`、`'5'`/`'e'`）；旧 `map_key` 先判断 keysym，
   会把 `p` 误当 F1 打开帮助。提示：中文模式未提交的按键只产生 `keysym='??'`、`char=''` 的
   组合键，旧版静默忽略。

### 修复内容

- `keymap.py`：Windows 上 `ALT_MASK = 0x20000`（`0x8` 不再算 Alt），X11 仍保留 `Mod1=0x8`；
  新增 `MOD1_MASK/MOD2_MASK/MOD3_MASK` 注释与文件头实测记录；**可打印 `char` 优先于 keysym**
  （保留真正 F1/功能键，因为它们的 char 为空/不可打印）；`keysym='??'` 且无 char 时返回
  `IGNORE` 并提示“输入法正在组合输入（请按 Shift 切到英文输入法再输入命令）”。
  所有发送字节（Tab=09、Backspace=7F、Delete=ESC[3~、方向键、Enter=CR、Home/End、取消行）
  保持不变。
- `serial_shell.py`：
  - 窗口级 `<KeyPress>` 兜底：焦点在 root/按钮/标签/滚动条/禁用控件上仍捕获并发送，随后把焦点
    还给终端；端口/波特率可编辑时与 Toplevel 对话框不拦截。
  - 窗口级 `<Button-1>`：点击主窗口非输入区域后把焦点带回终端（修复“复制”无选区、禁用控件丢焦）。
  - `<Map>` + 80 ms 延迟初始聚焦；`<FocusIn>` 激活时若焦点为 root/None 则恢复终端焦点。
  - 主窗口按钮/勾选框/下拉框/滚动条 `takefocus=0`，避免 Tab 焦点遍历离开终端。
  - Text 保持 `disabled`：只显示设备回显/选择文本，绝不本地插入；“原始字节”对话框/F1 帮助
    为独立 Toplevel，键盘不会误发给 MCU。
  - `_on_close` 取消聚焦定时器。
- 测试：新增 **10 项**（`test_keymap_terminal.py` 2、`test_ui.py` 8），自动化 **49 → 59 项全过**；
  `tests/test_ui.py::KeyboardCaptureRegressionTests` 用真实 `state=8` 的 Tk KeyPress 事件、
  按钮/root 焦点场景、点击回焦、可编辑端口下拉豁免、原始字节对话框隔离、FocusIn/Map 聚焦覆盖。

### 验证结果

- 自动化：`run_tests.bat` → `Ran 59 tests in 16.2s` / `OK` / `SUMMARY: run=59 failures=0 errors=0 skipped=0`；
  `start_serial_shell.bat --smoke-test` → 12 项 SMOKE PASS，exit 0。
- 真实键鼠（Mock 链路，避免占用 COM8）：NumLock 开、真实 `SendInput` + 鼠标点击（仅对本测试窗口
  临时解除 IME 关联，等价于切到英文输入法）：`help` → `[h,e,l,p]`；Tab/BackSpace/Delete/←/→/↑/↓/
  Home/End 字节正确；Ctrl+C → 取消行序列；真实点击“复制”（无选区）/禁用下拉/清屏/DTR 后
  焦点回终端且按键恢复；原始字节对话框输入只进 Entry，Esc 后恢复；root 兜底生效。真实 Enter 的
  权威验证是 `state=8` 的确定性 UI 回归与真实 COM8 的 `help`+Enter（第 6 节），原因见 TEST_REPORT 第 5 节。
- 真实 COM8（确认空闲后，短时只读）：`\r` → `letter:/$ `；`help\r` → `Command List:`（1775 B）；
  真实 GUI 事件 `state=8` 下 `help`+Enter、`hel`+Tab+Enter 均返回 Command List；随后关闭端口。
  未杀占用进程、未强制占用、未烧录固件、未改 BSP/固件/`Board_Control`/`Board_Motor`。
- 说明：真实键鼠自动化期间遇到外部窗口（DSH 浏览器）抢前台导致个别注入按键丢失/串键，
  属于测试环境干扰；确定性回归测试用 `event_generate(..., state=8)`，不受前台干扰。
- **如何生效**：关闭旧窗口/旧 `python serial_shell.py` 进程，重新双击 `start_serial_shell.bat`；
  无需改 NumLock、无需改键盘布局/驱动、无需重新安装或烧录。
