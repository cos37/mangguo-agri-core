# Drivers 目录说明

- `CMSIS/`、`STM32F4xx_HAL_Driver/`：STM32CubeMX / STM32F4 HAL 生成的标准驱动，不手改。
- `Emm42/`：从团队共享驱动库复制的 Emm42 V5.0 CAN 驱动库（含库内 README）。
  详见 [Emm42/README.md](Emm42/README.md)。
- `HWT101/`：从团队共享驱动库复制的 HWT101 字节流解析库。
  详见 [HWT101/README.md](HWT101/README.md)。

这两个用户驱动库由 `Makefile.extra` 加入源文件和 include 路径。修改时注意工程内副本
与共享库保持一致。

台架调试可在 LetterShell 里用 `motor` / `can` / `imu` 命令（实现在
`BSP/Src/Board_ShellTest.c`），例如 `motor init 1`、`motor query 1`。

当前集成状态：
- CAN1 1Mbps 已由 `BSP/Src/Board_Can.c` 启动（新板引脚 PD0=RX、PD1=TX），HAL RX
  中断只入队，`App_CanRxTask` 解析；还没有注册具体电机 ID。
- HWT101 接在 USART2（PA2/PA3），解析库尚未绑定串口接收任务（USART1 已给 LetterShell）。
