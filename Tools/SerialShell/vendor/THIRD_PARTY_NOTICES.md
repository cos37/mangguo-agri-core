# 第三方组件

## pyserial 3.5（随软件附带，位于 `vendor/serial/`）

- 项目主页：https://github.com/pyserial/pyserial
- 版本：3.5（纯 Python 部分，含 `serial/tools/list_ports` 与 `serial/urlhandler`）
- 许可：BSD 3-Clause（Copyright (c) 2001-2020 Chris Liechti <cliechti@gmx.net>）
- 用途：本软件只需 pyserial 即可运行；把它放在 `vendor/` 下是为了让用户**无需全局安装或联网**。
  启动脚本把 `vendor` 放到 `PYTHONPATH` 最前面，因此优先使用附带版本，不污染系统 Python。
- 若需更新：`py -3 -m pip install --target Tools\SerialShell\vendor --upgrade pyserial`

BSD 3-Clause 许可要点：允许在保留版权声明与许可声明的前提下自由使用、修改和再分发；
不提供任何担保。完整许可文本见 pyserial 源码仓库的 `LICENSE.txt`。
