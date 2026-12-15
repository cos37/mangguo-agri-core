# Drivers 目录说明

- `CMSIS/`、`STM32F4xx_HAL_Driver/`：STM32CubeMX / STM32F4 HAL 生成的标准驱动，不手改。
- `Emm42/`：从共享库 `D:\micor_process_prj\OpenLib\驱动\Emm42` 复制的 Emm42 V5.0
  CAN 驱动库（含库内 README 和手册）。详见 [Emm42/README.md](Emm42/README.md)。
- `HWT101/`：从共享库 `D:\micor_process_prj\OpenLib\驱动\HWT101` 复制的 HWT101
  字节流解析库。详见 [HWT101/README.md](HWT101/README.md)。

这两个用户驱动库由 `Makefile.extra` 加入源文件和 include 路径。修改时注意工程内副本
与共享库保持一致。

台架调试可在 LetterShell 里用 `motor` / `can` / `imu` 命令（实现在
`BSP/Src/Board_ShellTest.c`），例如 `motor init 1`、`motor query 1`。

当前集成状态：
- CAN1 1Mbps 已由 `BSP/Src/Board_Can.c` 启动，HAL RX 中断只入队，`App_CanRxTask`
  解析；还没有注册具体电机 ID。
- HWT101 暂未绑定串口：USART1 已给 LetterShell，待确认接 USART2 还是 USART3。
