# SerialShell 测试报告（2026-12-27，含键盘输入捕获修复）

> **结论（第二轮，2026-12-27）：**
> - 用户反馈“运行 shell 时键盘输入不被捕捉/不响应”，已定位并修复；根因是 **Windows Tk 把 NumLock 映射为
>   Mod1(0x8)，旧 `keymap.py` 把 0x8 当 Alt，导致 NumLock 开启时每个真实按键都被当成 Alt 组合吞掉**；
>   另有“点击复制/禁用控件后焦点离开 Text、`<KeyPress>` 只绑在 Text 上”的次因。
> - 修复后 **59 项 Python 测试全部通过（原 49 项 + 新增 10 项键盘回归）**；`--smoke-test` 12 项 SMOKE PASS。
> - 修复后**真实 COM8 曾空闲**，做了短时只读 smoke：`\r` → `letter:/$ `，`help\r` → `Command List:`；
>   真实 GUI 事件 `state=8` 的 `help`+Enter、`hel`+Tab+Enter 均返回 Command List；测试后端口已关闭。
> - **未杀占用进程、未强制占用、未烧录固件、未改 BSP/固件/`Board_Control`/`Board_Motor`**；本次只改
>   `Tools/SerialShell/` 的 `keymap.py`、`serial_shell.py`、`tests/` 与文档。
> - 真机物理键盘 + 中文输入法组合仍建议用户按第 8 节清单实际过一遍（自动化已覆盖核心路径）。

## 1. 环境

- 工作区：`D:\micor_process_prj\mangguo\CoreBoard\Mangguo`
- 系统：Windows（中文），桌面会话可用；**NumLock 初始为开启**（与用户现场一致，测试后保持开启）
- 主测 Python：**3.9.13 (64-bit)**，Tk **8.6.12**，pyserial 3.5（`vendor/serial`，随软件附带）
- 备用 Python：3.7.4 (32-bit)，Tk 8.6；仅确认可导入 Tk 与 `vendor/serial`，**完整 smoke 曾在 3.7 上挂起**；
  启动脚本优先 `py -3`（3.9）。
- 键盘注入：真实 `SendInput` / 真实鼠标点击（Win32），用于复现与验证；确定性回归用 Tk
  `event_generate("<KeyPress>", keysym=..., state=8)`（`state=8` 即 Windows Tk 的 NumLock/Mod1 位）。
- 固件/串口：本轮**没有重编/烧录固件**；真实 COM8 只在确认空闲后做短时只读 smoke（第 6 节）。

## 2. 根因（具体到文件/函数）

### 2.1 主因：NumLock 状态位 0x8 被当成 Alt（`keymap.py`）

- Windows 版 Tk 的修饰键映射（Tk 源码 `win/tkWinKey.c` 的 `XGetModifierMapping`）是：
  `Mod1 = VK_NUMLOCK`、`Mod2 = VK_MENU(Alt)`、`Mod3 = VK_SCROLL`；`win/tkWinX.c` 的 `GetState()`
  据此生成 `event.state`。即 **Windows Tk 的 `Mod1Mask(0x8)` 是 NumLock，不是 Alt**。
- 本机 Tk 8.6.12 用真实 `SendInput` 实测（只读探针，`event.state`）：

  | 修饰状态 | plain `a` | Shift+a | Ctrl+a |
  | --- | --- | --- | --- |
  | **NumLock 开**（用户现场） | `state=8` | `state=9` | `state=12` |
  | NumLock 关 | `state=0` | `state=1` | `state=4` |

  （把 NumLock 切换关闭后 `plain a` 的 state 由 8 变 0，再次打开又变回 8，确认 0x8 来自 NumLock。）
- 旧 `keymap.py`：`ALT_MASK = 0x0008 | 0x20000`；`map_key()` 在映射任何键之前先执行
  `alt = bool(state & ALT_MASK)`，为真直接 `return _ignore("Alt 组合键未映射（不发送）")`。
  因此 NumLock 开启时**每个真实按键**都被吞掉，串口收不到任何字节；状态栏短暂显示该提示。
- **旧测试为何没发现**：`event_generate("<KeyPress-a>")` 不带 `-state` 时 `state=0`（相当于 NumLock 关），
  所以 49 项全过；修复前用 `event_generate(..., state=8)` 可稳定复现“无字节发送 + Alt 提示”。
- 复现证据（修复前，本机）：
  - `map_key("a", "a", 8)` → `KeyAction(kind='ignore', notice='Alt 组合键未映射（不发送）')`；
  - 真实 `SerialShellApp`（Mock）+ `SendInput` 输入 `h e l p`：`link.sent == []`，状态栏为该 Alt 提示；
  - Ready 窗口 `focus_get()` 已是终端 Text，`KeyPress` 也已到达 `_on_key`——说明不是“没收到键”，而是映射吞掉。

### 2.2 次因：焦点离开 Text 后按键丢失（`serial_shell.py`）

- 旧代码 `<KeyPress>` 只绑在 `self.text`（旧第 422 行；现第 435 行）；`self.text` 为
  `tk.Text(..., state="disabled")`。
- 实测（修复前，真实鼠标点击 + `focus_get()`）：
  - 启动后焦点**确实在** Text 上；disabled Text 只要焦点在它上面也能收到 KeyPress；
  - 点击“复制”（**无选区**时 `_copy_selection` 提前 return，不调用 `_focus_terminal`）→ 焦点留在
    “复制”按钮上；
  - 点击禁用控件（Mock 模式下的端口/波特率下拉框、连接后变灰的下拉框等）→ 焦点丢到 root(`.`)或 `None`；
  - 以上状态后再按键，`<KeyPress>` 不再触发 `_on_key`，表现为“点了窗口某处后键盘没反应”。
- 旧 `_focus_terminal()` 只有 `focus_set()`；没有窗口映射后延迟聚焦、没有窗口级 `<KeyPress>` 兜底、
  没有点击回焦、没有 `<FocusIn>` 丢焦恢复。

### 2.3 中文输入法相关（一并加固）

- 真实按键（IME 从中文切英文瞬间）实测出现 keysym 与 char 不一致：
  `keysym='F1'` 但 `char='p'`、`keysym='8'`/`char='h'`、`keysym='5'`/`char='e'`；
  旧 `map_key` 先判断 keysym，会把 `p` 误当 F1 打开帮助而**不发送**。
- 中文输入法处于中文模式时，每个未提交按键先产生 `keysym='??'`、`char=''` 的“神秘键”
  （Tk 源码 `win/tkWinX.c` 的 WM_CHAR/IME 注释；对应 VK_PROCESSKEY）；旧版静默忽略，
  用户会觉得“打字没反应”，实际是输入法正在组合。提交后的 WM_CHAR 会带真实 char。

## 3. 修复内容

### 3.1 `keymap.py`

- Windows 上 `ALT_MASK = 0x20000`（**0x8 不再算 Alt**）；X11 仍 `MOD1_MASK | 0x20000`。
  新增 `LOCK_MASK/MOD1_MASK/MOD2_MASK/MOD3_MASK` 常量与文件头实测记录（`keymap.py:19-32, 70-80`）。
- `map_key()`（`keymap.py:97`）：
  - **可打印 `char` 优先于 keysym 功能键判断**（`keymap.py:151`）：`char` 才是用户实际输入的字符；
    真正 F1/Tab/Return/BackSpace/Escape/Delete/方向键/Home/End 的 char 为空或不可打印，不受影响；
    修复 `keysym='F1'/char='p'` 等 IME 错配。
  - `keysym='??'` 且无 char 时返回 `IGNORE` 并提示“输入法正在组合输入（请按 Shift 切到英文输入法再输入命令）”
    （`keymap.py:160`）；带真实 char 的提交字符仍按 UTF-8 发送。
- **所有发送字节保持不变**：可打印字符 UTF-8、Tab=`09`、Backspace=`7F`、Delete=`1B 5B 33 7E`、
  ←/→=`1B 5B 44/43`、↑/↓=`1B 5B 41/42`、Enter 仅 `0D`、Home/End=90 次方向键、Ctrl+C 无选区=Home+90×Delete。
- 备注：Windows 上 Alt 组合通常走 WM_SYSKEYDOWN/菜单，不进入普通 `<KeyPress>`；若进入则带 `0x20000`，仍被吞掉。

### 3.2 `serial_shell.py`

- 窗口级兜底（`_setup_root`，`serial_shell.py:220-223`）：
  - `root.bind("<KeyPress>", self._on_window_key, add="+")`：焦点在 root/按钮/标签/滚动条/禁用控件上时
    仍捕获并发送（`serial_shell.py:878`）；端口/波特率可编辑时与对话框不拦截（`_event_is_for_input`）。
  - `root.bind("<Button-1>", self._on_window_click, add="+")`：点击主窗口任意非输入区域后把焦点带回终端
    （`serial_shell.py:844`）；可编辑端口/波特率下拉框除外。
  - `root.bind("<Map>", ...)` + 80 ms 延迟初始聚焦（`_schedule_initial_focus/_initial_focus`，
    `serial_shell.py:794-816`）；`root.bind("<FocusIn>", ...)` 窗口激活时若焦点为 root/None 则恢复终端
    （`serial_shell.py:824-842`）。
  - `_tune_focus_traversal()`（`serial_shell.py:888`）：主窗口按钮/勾选框/下拉框/滚动条 `takefocus=0`，
    避免 Tab 焦点遍历离开终端。
- `self.text` 保持 `disabled`（只显示设备回显/选择文本，**绝不本地插入**）；`<KeyPress>` 自身绑定仍保留
  （`serial_shell.py:435`）。关闭窗口时取消聚焦定时器（`_on_close`）。
- “原始字节…”与 F1 帮助是独立 `Toplevel`，root 级绑定不会作用于对话框；对话框关闭后 `_focus_terminal()` 恢复。

## 4. 自动化测试命令与结果

### 4.1 全部 Python 测试（经 `.bat`）

```bat
cd /d D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Tools\SerialShell
run_tests.bat
```

`docs/test_output.log`（exit code 0）：

```text
Ran 59 tests in 16.202s

OK

SUMMARY: run=59 failures=0 errors=0 skipped=0
```

| 测试文件 | 数量 | 覆盖内容 |
| --- | --- | --- |
| `tests/test_keymap_terminal.py` | **35**（原 33 + 新 2） | 原有按键/原始字节/ANSI 单测；**新增** `test_numlock_mod1_state_does_not_swallow_keys_on_windows`（state=8 下字符/功能键/Home/End/Ctrl 组合仍按原字节发送、Alt 0x20000 仍吞掉）、`test_ime_commit_char_beats_odd_keysym`（`F1`/`p`、`8`/`h`、`5`/`e`、`??` 提示与中文提交） |
| `tests/test_ui.py` | **19**（原 11 + 新 8） | 原有真实 Tk 事件/Mock/复制粘贴/日志/连接/真实模式/CLI 冒烟；**新增** `KeyboardCaptureRegressionTests` 7 项 + `RealStartupTests.test_focus_after_map_in_real_mode_without_opening_port` |
| `tests/test_serial_loopback.py` | **5** | pyserial `loop://` 回环、DTR/RTS、非法参数、未连接发送、端口只读枚举 |
| **合计** | **59** | 无失败/错误/跳过 |

新增 UI 回归（`tests/test_ui.py::KeyboardCaptureRegressionTests`，全部使用真实 `state=8` 的 Tk KeyPress 事件）：

1. `test_startup_focus_is_terminal_and_text_stays_disabled`：启动延迟聚焦后焦点在 Text，Text 仍 disabled；
2. `test_real_key_events_with_numlock_on_are_sent`：`help`→`h,e,l,p`；Tab/BackSpace/Delete/Left/Right/Up/Down/Home/End/Return 字节正确；无 Alt 提示、无 CRLF、焦点仍在 Text；
3. `test_ctrl_combinations_with_numlock_on`：Ctrl+C 取消行、Ctrl+A 全选不发送、Ctrl+V 粘贴 CRLF→CR、Ctrl+L 本地清屏不发 0x0C；
4. `test_window_key_fallback_when_focus_on_button_or_root`：焦点在按钮/root 时按键仍发送并回焦；点击按钮/标签/终端框后焦点回终端；
5. `test_editable_port_combobox_is_not_hijacked`：端口下拉可编辑时按键不发给 MCU、焦点不被抢；
6. `test_raw_dialog_input_not_sent_and_focus_restored`：对话框 Entry 输入不进串口，Esc 关闭后焦点回终端且键盘恢复；
7. `test_window_activation_and_map_restore_focus`：FocusIn 在按钮上不打扰、在 root 时回终端；Map 后延迟聚焦。
8. `RealStartupTests.test_focus_after_map_in_real_mode_without_opening_port`：真实模式映射后聚焦，且仍未连接/未创建 `SerialLink`（不触碰 COM8）。

### 4.2 启动 smoke（经 `.bat`，Mock，不访问串口）

```bat
start_serial_shell.bat --smoke-test
```

`docs/smoke.log`（exit code 0）：

```text
12 × SMOKE PASS（mock auto-connected、initial prompt、printable/Tab/Enter、补全回显、
Backspace/Delete/Left/Up、ANSI 清屏、raw hex、日志）
SMOKE RESULT: PASS
```

### 4.3 修复前复现与修复后对比

| 检查 | 修复前 | 修复后 |
| --- | --- | --- |
| `map_key("h", "h", state=8)` | `IGNORE`（Alt 提示） | `SEND b"h"` |
| `text.event_generate("<KeyPress>", keysym="h", state=8)` | 无字节、提示 Alt | 发送 `b"h"` |
| 启动后焦点 | Text（正常） | Text（并加延迟/激活恢复） |
| 点击“复制”（无选区） | 焦点留在按钮 | 焦点回到终端 |
| 点击禁用控件 | 焦点丢到 root/None | 焦点回到终端（或按键兜底） |
| 真实 `SendInput` 输入 `help`（NumLock 开） | `sent == []` | `sent == [h,e,l,p]` |
| 真实 Tab/Backspace/Delete/方向键/Home/End | 全部被吞 | 正确字节（见第 5 节） |

## 5. 真实键鼠验证（Mock 链路，避免占用 COM8）

条件：NumLock 开（state=8）；真实 `SendInput` 字母/功能键 + 真实鼠标点击；为验证 ASCII 命令输入，仅对
本测试窗口临时 `ImmAssociateContext(hwnd, NULL)` 解除 IME 关联（等价于用户切到英文输入法）；Mock 链路，
不打开任何 COM 口。修复后实测通过的关键项：

- 启动后 `focus_get()` 为终端 Text；真实输入 `help` → `link.sent == [b'h', b'e', b'l', b'p']`；
- 真实 Tab / BackSpace / Delete / ← / → / ↑ / ↓ / Home / End → 对应字节
  （`09`、`7F`、`1B5B337E`、`1B5B44`、`1B5B43`、`1B5B41`、`1B5B42`、90×`1B5B44`、90×`1B5B43`）；
- 真实 Ctrl+C（无选区）→ Home + 90×Delete 取消行序列，`link.shell.buffer == []`；
- 真实点击“复制”（无选区）/ 端口下拉（禁用）/ 波特率下拉（禁用）/ 清屏 / DTR → `focus_get()` 回到 Text；
  随后真实按 `h`/`z` 被发送（个别运行混入外部噪声字符，见下）；
- 焦点在 root（`event_generate` state=8）→ 窗口级兜底发送 `x` 并回焦；
- “原始字节…”对话框：Entry 内输入只进 Entry，不发送；Esc 关闭后焦点回终端，后续真实按键被发送（个别运行混入外部 Backspace）；
- 真实 Enter：在一次运行中观察到 `0D` 被发送（同时混入外部空格）；另一次因前台被 DSH 浏览器抢走未送达。
  Enter=CR 的权威验证来自确定性 UI 回归与第 6.2 节真实 COM8 的 `help`+Enter（成功执行）。

**环境噪声说明（如实记录）**：在本自动化会话中，DSH 的浏览器窗口偶尔抢走 Windows 前台，且可能有外部键盘
输入；这会导致真实 `SendInput` 的个别步骤（如 Enter 瞬间窗口失焦、串入多余 ` ` / `a` / Backspace）不稳定。
因此**真实键鼠结果仅作辅助证据**，权威回归是使用 `event_generate(..., state=8)` 的确定性测试
（`state=8` 精确复现 Windows Tk + NumLock 的真实事件）以及第 6 节的真实 COM8 字节级 smoke。

## 6. 真实 COM8 只读 smoke（修复后）

执行前只读枚举到 `COM8`（USB 串行设备）；尝试打开成功后短时使用，随后关闭。**没有杀占用进程、没有强制占用、
没有烧录固件**；只发送 `\r`、`help`、`hel` 等只读命令。

### 6.1 字节级（`SerialLink`，COM8 / 115200 / 8N1）

| 操作 | 发送 | 实测 |
| --- | --- | --- |
| 空 Enter | `0D` | `b'\r\nletter:/$ '` |
| `help` + Enter | `68 65 6C 70 0D` | 1775 字节，含 `Command List:`（`heap`、`cd`、`ls`、`sdblk`、`sdtest`…） |

### 6.2 真实 GUI 事件 + 真实固件（Tk `event_generate(..., state=8)` → `SerialLink` → COM8）

- `help` + Enter（`state=8`）→ 终端渲染出 `Command List:`；
- `hel` + Tab + Enter（`state=8`）→ 再次渲染 `Command List:`（Tab 补全为 `help` 并执行）；
- 随后 `COM8_CLOSED`（端口已释放）。

说明：该 smoke 验证了“真实 `state=8` 的 Tk 按键事件 → 修复后的 `map_key` → `_send_bytes` → 真实串口 →
LetterShell 回显/执行”的完整路径；**不是**物理键盘人工操作，也没有运行运动/烧录命令。

### 6.3 交付后主智能体早先的真机 COM8 验证（仍有效）

- `helpp` + ← + Delete + Enter → 准确执行 `help`（Delete 真机生效）；
- `im` + Tab → 设备回显补全为 `imu`，Enter 输出 `imu` 用法；
- 说明：该轮是 `SerialLink` 字节级验证；本轮修复未改变这些按键字节。

## 7. 实际发送字节（按源码核对并由测试断言）

| 按键 | 客户端发送（hex） | 测试断言位置 | LetterShell 源码依据 |
| --- | --- | --- | --- |
| 可打印字符 `e`、`k`、空格、`!` | `65`、`6B`、`20`、`21`（UTF-8） | `test_printable_immediate`、`test_real_key_events_with_numlock_on_are_sent` | `shellNormalInput` (`shell.c:1445-1449`)；未匹配字节进入 `shellInsertByte` (`shell.c:821-859`) |
| Tab | `09` | `test_tab`、UI 回归 | `SHELL_EXPORT_KEY(..., 0x09000000, shellTab)` (`shell.c:1658`) |
| Backspace | `7F`（`08` 也可） | `test_backspace_accepts_07f`、UI 回归 | `0x7F000000 -> shellBackspace` (`shell.c:1672-1673`)；`0x08` 同一函数 (`1670-1671`) |
| Delete | `1B 5B 33 7E` | `test_delete_is_esc_3_tilde`、UI 回归 | `SHELL_EXPORT_KEY(..., 0x1B5B337E, shellDelete)` (`shell.c:1685-1686`) |
| ← / → | `1B 5B 44` / `1B 5B 43` | `test_arrows`、UI 回归 | `shell.c:1538-1539`, `1555-1556` |
| ↑ / ↓ | `1B 5B 41` / `1B 5B 42` | `test_arrows`、UI 回归 | `shell.c:1510`, `1522` |
| Enter | `0D`（仅 CR） | `test_enter_is_cr_only`、UI 回归 | CR/LF 各自绑定 `shellEnter` (`shell.c:1699-1710`)；`SHELL_ENTER_CR=1/LF=1/CRLF=0` |
| Home / End | ←×90 / →×90 | `test_home_end_are_repeated_arrows`、UI 回归 | 无原生绑定；行缓冲上限 84 (`Board_Shell.c:13-20`, `shell.c:190`, `824`) |
| Ctrl+C（无选区） | Home + Delete×90（630 B） | `test_cancel_line_workaround`、UI 回归 | 无 `0x03` 绑定；客户端不发 `03` |
| Ctrl+U | 同上 630 B | `test_cancel_line_workaround` | 无原生绑定 |
| Ctrl+L | 不发送（仅本地清屏） | UI 回归 | 无 `0x0C` 绑定 |
| Ctrl+V | 剪贴板字节（`\r\n`/`\n`→`\r`） | UI 回归、`test_normalize_paste_cr_only` | 换行规范化 |
| Ctrl+A / Ctrl+Shift+C | 不发送（本地动作） | UI 回归、`test_ctrl_and_alt_local_actions` | 无原生绑定 |
| PageUp/PageDown / Esc / Insert / F1 | 不发送（本地动作） | `test_page_scroll_and_special` | 无原生绑定 |
| Alt+任意、未知 Ctrl | 不发送 | `test_modifier_keys_do_not_send`、`test_ctrl_and_alt_local_actions` | 避免误发 |
| 原始字节 `68 65 61 70 0D` | 原样 `heap\r` | `test_raw_hex_logging_and_clear`、CLI smoke | 绕过按键映射 |

**关键结论**：Delete 与方向键 LetterShell 原生支持；Backspace 生效绑定是 `0x7F -> shellBackspace`；
Enter 只发 CR；Ctrl-C/Ctrl-L/Home/End 原生不支持，客户端用方向键/Delete 安全替代。

## 8. UI 行为与显示验证

- **不本地回显**：发送 `e`、`k` 后 Mock 仅回显一次；`test_realtime_keys_and_no_local_echo_duplication` 断言无重复。
- **实时转发**：未按 Enter 时 `link.sent == [b"e", b"k"]`，尚未出现 `ekf: task=`。
- **Tab**：`ek` + Tab → `ekf`；焦点仍在 Text。
- **Delete 语义**：`hekp`，←×2，Delete → `hep`；再 `l` → `help`。
- **历史**：执行 `heap`、`help` 后 ↑ 得 `help`，再 ↑ 得 `heap`。
- **Ctrl-C 取消行**：`garbage` 后 Ctrl+C，最后一包为 630 字节取消序列；行缓冲清空；随后 `heap` 正常。
- **Ctrl-L**：只清 `Text`，Mock 行缓冲仍保留；继续输入正常。
- **ANSI 清屏**：Mock `clear` 后屏幕仅提示符，不含 `\x1b`/`[2J`；历史保留见单测。
- **复制/粘贴/全选**：选区复制、Esc 取消、`heap\r\n` 粘贴为 `heap\r`、Ctrl+A 全选不发送。
- **日志**：`logs/serial_*.log` 含头部、毫秒时间戳、`TX "help\r"`、`RX "..."`。
- **真实模式启动**：默认 COM8/115200/8N1、DTR/RTS 关、`connected=False`、`link is None`、无 `SerialLink`、按键不缓存；
  `test_focus_after_map_in_real_mode_without_opening_port` 验证映射后聚焦且仍不触碰 COM8。
- **界面截图**：`docs/screenshot.png`（历史 Mock 截图，界面外观未变）。

## 9. 未验证项与如实声明

1. **物理键盘人工操作**：本轮自动化用真实 `SendInput` + 鼠标点击（Mock 链路）与 `event_generate(state=8)` 覆盖；
   仍未由用户亲自在物理键盘上完整走查（且自动化会话中 DSH 浏览器会抢前台、可能有外部按键干扰）。
   请按 README 第 6 节清单实际操作一遍。
2. **中文输入法中文模式**：中文模式下按键先由输入法组合（状态栏有提示），未提交按键不会发送；这是输入法行为。
   命令输入建议按 Shift 切英文。IME 提交后的中文/字符按 UTF-8 发送已由单测覆盖；中文候选窗口观感未做人工验证。
3. **DTR/RTS 电气效果**：仅 loopback 下设置与事件；真实是否复位/影响桥接未测。
4. **USB 热拔插/驱动异常**：代码有错误事件与提示，仅逻辑/错误路径审查。
5. **CJK 宽字符对齐、超长输出性能**：仅小规模单测；固定 110 列，无动态 resize 重排。
6. **Python 3.7 完整 smoke**：曾挂起未定位；建议使用 Python 3.9（`py -3`）。
7. **非 COM8 的其他串口/CH340**：未测试（只读枚举与 loopback 除外）。
8. **未做**：代码签名、安装包、多实例互斥/占用检测、自动重连。

## 10. 复现与证据文件

```bat
cd /d D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Tools\SerialShell
run_tests.bat
start_serial_shell.bat --smoke-test
```

- `docs/test_output.log`：`run_tests.bat` 原始输出（59 项，exit 0）。
- `docs/smoke.log`：`start_serial_shell.bat --smoke-test` 原始输出（12 项 PASS，exit 0）。
- `docs/screenshot.png`：Mock 界面截图（历史，界面未变）。
- `logs/`：运行时日志（`.log` 已 gitignore）。
- 根因实测/修复细节见 README 第 3.2.1、第 11.1 节。

---

## 11. 第一轮交付记录（2026-12-27 早先，49 项测试；供追溯）

第一轮交付时：49 项测试全过（keymap 33、UI 11、loopback 5），`--smoke-test` 12 项 PASS；
主智能体用 `SerialLink` 在真实 COM8 验证 Delete（`helpp`←Delete→`help`）与 Tab（`im`→`imu`）。
当时测试全部用 `event_generate` 默认 `state=0` 或直接调用 `map_key(..., state=0)`，**没有覆盖 Windows Tk
在 NumLock 开启时给真实按键附加的 `state=0x8`**，因此未发现本轮修复的吞键问题；本轮保留原有 49 项并新增 10 项回归，
共 59 项。第一轮的逐项字节映射、Mock/loopback 说明仍见上文各节。
