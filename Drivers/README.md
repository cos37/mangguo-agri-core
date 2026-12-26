# Drivers 目录说明

- `CMSIS/`、`STM32F4xx_HAL_Driver/`：STM32CubeMX / STM32F4 HAL 生成的标准驱动，不手改。
- `Emm42/`：从团队共享驱动库复制的 Emm42 V5.0 CAN 驱动库（含库内 README）。
  详见 [Emm42/README.md](Emm42/README.md)。
- `HWT101/`：从团队共享驱动库复制的 HWT101 字节流解析库。
  详见 [HWT101/README.md](HWT101/README.md)。
- `LC307/`：优象/WHEELTEC LC307 光流模块解析与配置命令库。
  详见 [LC307/README.md](LC307/README.md) 和 [Docs/OpticalFlow_LC307.md](../Docs/OpticalFlow_LC307.md)。

这三个用户驱动库由 `Makefile.extra` 加入源文件和 include 路径。修改时注意工程内副本
与共享库保持一致。共享库目录：`D:\micor_process_prj\OpenLib\驱动`（其中已有
`Emm42/`、`HWT101/`、`LC307/` 三个副本）。

台架调试可在 LetterShell 里用 `motor` / `can` / `imu` / `flow` 命令（实现在
`BSP/Src/Board_ShellTest.c`、`BSP/Src/Board_ShellFlow.c`），例如 `motor init 1`、
`motor query 1`、`flow decode FE0A0100FEFF204EE703F5017E55`。

当前集成状态：
- CAN1 1Mbps 已由 `BSP/Src/Board_Can.c` 启动（新板引脚 PD0=RX、PD1=TX），HAL RX
  中断只入队，`App_CanRxTask` 解析；还没有注册具体电机 ID。
- HWT101 接在 **USART2（PA2/PA3，U14）**，115200 8N1；`Board_Imu` 任务绑定串口、解析并
  发布快照；Shell `imu status/live` 可看实时数据，`imu test/decode` 可离线验证。
- LC307 接在 **USART3（PD8 TX/PD9 RX，底板 CN10）**，19200 8N1；`Board_Flow` 任务自动
  监听/配置模块并发布快照。离线解析已验证；实机模块接线后待验证。
