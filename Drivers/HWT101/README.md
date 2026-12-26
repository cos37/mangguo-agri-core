# HWT101 单轴陀螺仪解析库

维特智能 HWT101 串口数据解析库。旧代码存档在 `OpenLib/驱动/_legacy/hwt101`。

```text
HWT101/
├─ inc/hwt101.h
├─ src/hwt101.c
└─ README.md
```

## 协议

HWT101 使用 11 字节固定帧：`0x55 | type | data[8] | sum`。`sum` 是前 10 字节的
累加和。当前库解析：

- `type=0x53` 角度包：`yaw` 在帧内 `[6..7]`，换算 `raw * 180 / 32768`，单位度。
- `type=0x52` 角速度包：`Wz` 在帧内 `[6..7]`，换算 `raw * 2000 / 32768`，单位度/秒。

## 用法

库不占用 HAL_UART 回调，也不依赖 FreeRTOS。应用把串口收到的字节喂给它即可；
但解析本身应放在任务里：UART 中断只做字节/小块数据入队，任务取出后再调用解析。

```c
hwt101_t imu;
hwt101_init(&imu);

/* 任务里：把 UART 队列/StreamBuffer 里的数据喂给解析器 */
hwt101_parse_byte(&imu, received_byte);

/* 或者一次喂一整块 DMA/队列数据： */
hwt101_parse_bytes(&imu, buf, len);

/* 读取：yaw 单位度，omega 单位弧度/秒 */
float yaw = hwt101_get_yaw_deg(&imu);
float omega = hwt101_get_omega_rad_s(&imu);

if (imu.yaw_fresh)
{
    imu.yaw_fresh = 0U;
}
```

不要在 UART 中断里直接调用 `hwt101_parse_byte()`/`hwt101_parse_bytes()`；中断里只
保存字节或小块，解析和数据处理放任务。如果已经拿到一整块 DMA 数据，可以在任务里
调用 `hwt101_parse_bytes(&imu, buf, len)`。
接口支持多个实例：每个串口/陀螺仪一个 `hwt101_t`，不要把同一个实例丢给两个中断。
若一个任务解析、另一个任务读取，读方要用互斥量并在锁内整块拷贝 `hwt101_t`；不要裸读
正在被解析任务改写的结构。解析任务自己读 yaw/omega 时直接读 getter 即可。

## 旧代码问题和改动

- 旧代码硬编码 `huart1` 和 `USART_EnableUARTx_RXIT_CB`，在其它工程无法直接复用；
  新库只解析字节流，串口绑定交给应用。
- 旧代码自己定义全局 `HAL_UART_ErrorCallback`，会和其它串口驱动冲突；新库不再
  注册任何 HAL 回调。
- 旧 `get_yaw_float()` 返回度，而 `get_omega_float()` 返回弧度/秒，单位不一致；
  新接口分别叫 `hwt101_get_yaw_deg`、`hwt101_get_omega_dps`、`hwt101_get_omega_rad_s`。
- 旧解析器的状态和缓冲区是全局变量，只能接一个实例；新库改为结构体实例。
- 增加帧计数、yaw/omega 帧计数和校验失败计数，便于现场排查。
- 支持连续收到 `0x55` 时重新对齐帧头；其他维特帧类型会正常消耗但忽略。

注意：Mangguo 工程里 HWT101 已由 `BSP/Src/Board_Imu.c` 绑定到 **USART2（PA2/PA3，U14）**，
115200 8N1；USART2 RX 中断只把字节送 StreamBuffer，`imu` 任务解析并发布
`Board_Imu_Snapshot_t`（yaw/omega/帧计数/最后帧时间）。Shell `imu status/live` 可看实时数据，
`imu test/decode` 仍可离线验证解析器。
