# SerialShell 测试报告（2026-12-27）

> 结论：**49 项 Python 测试全部通过；Mock 启动 smoke 经 `start_serial_shell.bat` 返回 0。**
> 本轮**未打开 COM8，也未打开任何真实串口**；真实设备联调待主智能体释放 COM8 后按 README 第 6 节执行。

## 1. 环境

- 工作区：`D:\micor_process_prj\mangguo\CoreBoard\Mangguo`
- 系统：Windows（中文），桌面会话可用（Tk 屏幕 1707×1067）
- 主测 Python：**3.9.13 (64-bit)**，Tk 8.6，pyserial 3.5（`vendor/serial`，随软件附带）
- 备用 Python：3.7.4 (32-bit)，Tk 8.6；可导入 Tk 与 `vendor/serial`（`serial=3.5`），**完整 smoke 测试在本轮曾挂起（>90 s 未退出），原因未定位**；启动脚本优先选择 `py -3`（3.9），不要用 `python` 3.7 作为首选。
- 编译器/固件：本轮没有重编固件、没有烧录、没有碰 ST-Link/COM8；LetterShell 结论来自源码静态核对 + Mock 行为模拟。

## 2. 测试命令与原始结果

### 2.1 启动 smoke（Mock，经 `.bat`，不访问串口）

```bat
cd /d D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Tools\SerialShell
start_serial_shell.bat --smoke-test
```

`docs/smoke.log`（原始输出，exit code 0）：

```text
SMOKE PASS: mock auto-connected
SMOKE PASS: initial prompt rendered
SMOKE PASS: printable keys sent immediately
SMOKE PASS: Tab byte 0x09 sent
SMOKE PASS: Enter sent as CR only 0x0D
SMOKE PASS: Tab completion + command output rendered
SMOKE PASS: Backspace/Delete/Left/Up byte mapping
SMOKE PASS: ANSI clear screen (ESC[2J/H) rendered prompt
SMOKE PASS: no escape garbage on screen
SMOKE PASS: raw hex bytes sent
SMOKE PASS: raw bytes executed as command
SMOKE PASS: timestamped RX/TX log written
SMOKE RESULT: PASS
SMOKE LOG: # Mangguo SerialShell log | # started: 2026-12-27 18:29:27.815 | # mode: MOCK (no serial)
```

### 2.2 全部 Python 测试（经 `.bat`）

```bat
run_tests.bat
```

`docs/test_output.log` 末尾：

```text
Ran 49 tests in 8.906s

OK

SUMMARY: run=49 failures=0 errors=0 skipped=0
```

退出码：**0**。

| 测试文件 | 数量 | 覆盖内容 |
| --- | --- | --- |
| `tests/test_keymap_terminal.py` | 33 | 按键→字节（Tab/Backspace/Delete/方向键/Enter/Home/End/Ctrl 组合）、原始字节与粘贴解析、ANSI 终端（回显不重复、CR/LF/BS/TAB、`2J`/`H`/`K`/光标/颜色/OSC 吞掉、跨分片转义、UTF-8、滚动历史、清屏保留历史） |
| `tests/test_serial_loopback.py` | 5 | pyserial `loop://` 收发（`hello` 与 `ESC[3~\r\t\x7f\x00\xff` 原样回环）、DTR/RTS 控制事件、非法参数、未连接发送、端口只读枚举 |
| `tests/test_ui.py` | 11 | 真实 Tk `<KeyPress>` 事件 + Mock：实时发送、Tab 不跳焦点、Delete 行中删除、历史、Backspace、Ctrl+C 取消行、Ctrl+L 本地清屏、Home/End、复制/粘贴/全选、原始字节、日志、连接/断开/重连、真实模式不自动连接、CLI smoke |
| **合计** | **49** | 无失败/错误/跳过 |

## 3. 实际发送字节（按源码核对并由测试断言）

| 按键 | 客户端发送（hex） | 测试断言位置 | LetterShell 源码依据 |
| --- | --- | --- | --- |
| 可打印字符 `e`、`k`、空格、`!` | `65`、`6B`、`20`、`21`（UTF-8） | `test_realtime_keys_and_no_local_echo_duplication`、`test_printable_immediate` | `shellNormalInput` (`shell.c:1445-1449`)；未匹配字节进入 `shellInsertByte` (`shell.c:821-859`) |
| Tab | `09` | `test_tab`、`test_realtime_...`、`test_tab_completion_and_enter_cr_only` | `SHELL_EXPORT_KEY(..., 0x09000000, shellTab)` (`shell.c:1658`)，`shellTab` (`shell.c:1564-1657`) |
| Backspace | `7F` | `test_backspace_accepts_07f`、`test_realtime_...` | `0x7F000000 -> shellBackspace` (`shell.c:1672-1673`)；`0x08` 也绑定同一函数 (`shell.c:1670-1671`) |
| Delete | `1B 5B 33 7E` | `test_delete_is_esc_3_tilde`、`test_delete_semantics_and_history` | `SHELL_EXPORT_KEY(..., 0x1B5B337E, shellDelete)` (`shell.c:1685-1686`)；`shellDeleteByte(-1)` 删除光标处 (`shell.c:868-908`) |
| ← / → | `1B 5B 44` / `1B 5B 43` | `test_arrows`、`test_realtime_...` | `shell.c:1538-1539`, `1555-1556` |
| ↑ / ↓ | `1B 5B 41` / `1B 5B 42` | `test_arrows`、`test_delete_semantics_and_history` | `shell.c:1510`, `1522`；历史 5 条 (`shell_cfg.h:121-126`) |
| Enter | `0D`（仅 CR） | `test_enter_is_cr_only`、`test_tab_completion_and_enter_cr_only`、UI 事件测试 | CR/LF 各自绑定 `shellEnter` (`shell.c:1699-1710`)；`SHELL_ENTER_CR=1` / `LF=1` / `CRLF=0` (`shell_cfg.h:80-102`)。测试断言发送流不含 `\r\n` |
| Home / End | `1B 5B 44`×90 / `1B 5B 43`×90 | `test_home_end_are_repeated_arrows`、`test_home_and_end_emulated_with_arrows` | 无原生绑定；行缓冲 512/(5+1)=85 → 最多 84 字符 (`Board_Shell.c:13-20`, `shell.c:190`, `824`) |
| Ctrl+C（无选区） | `Home + Delete×90`（`1B 5B 44`×90 + `1B 5B 33 7E`×90；共 630 字节） | `test_cancel_line_workaround`、`test_ctrl_c_cancel_line_and_ctrl_l_local_clear` | 无 `0x03` 绑定；`shellHandler` 未匹配则进普通输入 (`shell.c:1803-1837`)；客户端不发 `03` |
| Ctrl+U | 同上 630 字节 | `test_cancel_line_workaround` | 无原生绑定 |
| Ctrl+L | 不发送（仅本地清屏） | `test_ctrl_c_...`（`sent` 中无 `0x0C`） | 无 `0x0C` 绑定；`shell.c:126-129` 仅 `clear` 命令输出 `ESC[2J ESC[1H` |
| Ctrl+V | 剪贴板字节（`\r\n`/`\n` → `\r`） | `test_copy_paste_and_select_all`、`test_normalize_paste_cr_only` | 换行规范化避免 CRLF 双 Enter |
| Ctrl+A / Ctrl+Shift+C | 不发送 | `test_ctrl_and_alt_local_actions`、`test_copy_paste_and_select_all` | 无原生绑定 |
| PageUp/PageDown / Esc / Insert / F1 | 不发送（本地动作） | `test_page_scroll_and_special`、`test_copy_paste_and_select_all` | 无原生绑定；避免 `ESC[H` 等残片被当普通输入 |
| Alt+任意、未知 Ctrl | 不发送 | `test_modifier_keys_do_not_send`、`test_ctrl_and_alt_local_actions` | 避免误发 |
| 原始字节 `68 65 61 70 0D` | 原样 `heap\r` | `test_raw_hex_logging_and_clear`、CLI smoke | 绕过按键映射 |

**关键源码核对结论**：Delete 与方向键在 LetterShell 中**原生支持**；Backspace 实际生效的是 `0x7F -> shellBackspace`（`shell_cmd_list.c:60` 的 `0x7F -> shellDelete` 在 `SHELL_USING_CMD_EXPORT=1` 下不参与编译）；Enter 只发 CR 否则双触发；Ctrl-C/Ctrl-L/Home/End 原生不支持，客户端用支持的方向键/Delete 做安全替代且不发送会污染输入行的控制字节。详见 README 第 4 节。

## 4. UI 行为与显示验证

- **不本地回显**：发送 `e`、`k` 后，Mock 仅回显一次；终端最后一行以 `letter:/$ ek` 结尾且 `ek` 只出现一次（`test_realtime_keys_and_no_local_echo_duplication`）。
- **实时转发**：未按 Enter 时 `link.sent == [b"e", b"k"]`，且尚未出现 `ekf: task=`。
- **Tab**：`ek` + Tab 后 Mock 行缓冲为 `ekf`，终端回显 `letter:/$ ekf`；焦点仍在 Text（`root.focus_get() is app.text`）。
- **Delete 语义**：输入 `hekp`，←×2，Delete → 行缓冲 `hep`；再输入 `l` → `help`；→，Enter → 出现 `Command List:`。
- **历史**：执行 `heap`、`help` 后，↑ 得 `help`，再 ↑ 得 `heap`，Enter 输出 `FreeRTOS heap free=`。
- **Ctrl-C 取消行**：输入 `garbage` 后 Ctrl+C，最后一包为 630 字节取消序列；行缓冲清空；随后 `heap` 正常执行；终端无 `Command not Found`。
- **Ctrl-L**：只清 `Text`，Mock 行缓冲仍为 `he`；继续输入 `lp` + Enter 正常执行 `help`；发送流无 `0x0C`。
- **ANSI 清屏**：Mock 执行 `clear` 后，屏幕仅显示提示符，`screen_lines()` 不含 `\x1b`/`[2J`；历史保留行为见单测 `test_scrollback_and_clear_screen_preserves_history`。
- **复制/粘贴/全选**：选中 `FreeRTOS` → Ctrl+C → 剪贴板为 `FreeRTOS`；Esc 取消选区且不发送；剪贴板 `heap\r\n` → Ctrl+V 发送 `heap\r` 并执行；Ctrl+A 全选不发送。
- **日志**：`logs/serial_*.log` 含头部、毫秒时间戳、`] TX "help\r"`、`] RX "..."`，RX 输出中保留 `Command List:`；由 `test_raw_hex_logging_and_clear` 与 smoke 断言。
- **真实模式启动**：默认 COM8/115200、DTR/RTS 关、`connected=False`、`link is None`、不创建 `SerialLink`、快捷/原始/粘贴按钮 disabled、按键不缓存且无发送；未打开 COM8（`test_real_mode_defaults_and_no_auto_connect`、`test_disconnected_keys_are_not_buffered_or_sent`）。
- **界面截图**：`docs/screenshot.png`（Mock 模式，含 `help`、`ekf status`、Tab 补全 `imu`；由实际 Tk 窗口抓取，1180×820）。本轮模型无法读图，截图由主智能体/用户目视确认。

## 5. 未验证项（如实声明）

1. **真实 COM8 / 真机 LetterShell**：完全未测（用户/主智能体正在用 COM8，任务明确禁止打开）。测试中的“设备”是 `MockShell`（按 `shell.c` 关键路径实现）与 pyserial `loop://`，不能替代真机时序/驱动/电平验证。
2. **DTR/RTS 真实电气效果**：仅验证 loopback 下设置与事件；固件不使用 DTR/RTS 流控（USART1 `HwFlowCtl=NONE`），真机是否复位/影响桥接芯片未测。
3. **真机 `clear`/`help`/`ekf status` 排版**：由 Mock 模拟，未对照实机输出；`ekf status` 的 Mock 数值为示意数据（界面/日志均标注 `[DEMO] mock data`）。
4. **USB 热拔插/驱动异常**：代码有错误事件、状态恢复与提示，仅通过错误路径逻辑审查；未做真实拔插测试。
5. **CJK/宽字符对齐、超长输出性能**：仅单测小规模；未做 100% 带宽长时压力测试。固定 110 列，无动态 resize 重排。
6. **Python 3.7 完整运行**：Tk 基础启动与 `vendor/serial` 导入成功，但完整 `--smoke-test` 在 3.7 上曾挂起未退出（3.9 正常）；启动脚本优先 `py -3`。如机器只有 3.7，建议安装 3.9 或反馈该现象。
7. **非 COM8 的其他串口/CH340 路径**：未测试（只读枚举与 loopback 除外）。
8. **未做**：代码签名、安装包、多实例互斥/占用检测（依赖系统串口打开失败提示）、自动重连。

## 6. 复现与证据文件

```bat
cd /d D:\micor_process_prj\mangguo\CoreBoard\Mangguo\Tools\SerialShell
run_tests.bat
start_serial_shell.bat --smoke-test
```

- `docs/smoke.log`：本次 `.bat --smoke-test` 原始输出（exit 0）。
- `docs/test_output.log`：本次 `run_tests.bat` 原始输出（49 项，exit 0）。
- `docs/screenshot.png`：Mock 界面截图。
- 网页/图片查看器打开即可；日志目录 `logs/` 下的运行日志已 gitignore。

---

## 6. 主智能体真机 COM8 补充验证（2026-12-27，交付后）

开发阶段未使用 COM8；交付后主智能体用本软件 `SerialLink` 在真实 COM8/115200/8N1 上补测：

- `\r` → 返回 `letter:/$`；
- `helpp` + `ESC[D` + `ESC[3~` + `\r` → 正确执行 `help`，返回 Command List；
- `im` + `09` → 设备回显补全为 `imu`；`\r` → 输出 `imu` 用法；
- 未发送运动命令；测试后关闭串口。

这验证真实 COM8 后端、Delete 与 Tab 实际生效；Tk GUI 的鼠标/日志/复制粘贴仍建议用户实际点一遍。
