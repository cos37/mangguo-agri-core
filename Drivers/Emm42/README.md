# Emm42 闭环步进电机驱动库

面向张大头 Emm42 V5.0 的 CAN 驱动库。手册版权归厂家所有，未随公开仓库分发；
请向厂家获取后放在 `docs/` 下本地查阅（见 [docs/README.md](docs/README.md)）。

```text
Emm42/
├─ inc/emm42_motor.h
├─ src/emm42_motor.c
├─ docs/README.md        # 手册放置说明（PDF 不随仓库分发）
└─ README.md
```

## 用法

库只负责协议和电机状态，CAN 外设的时钟、引脚、过滤器、NVIC 由工程初始化：

```c
CAN_FilterTypeDef filter = {0};   /* 按工程需要配置，FIFO0 */
/* HAL_CAN_ConfigFilter(&hcan1, &filter); */
/* HAL_CAN_Start(&hcan1); */
/* HAL_CAN_ActivateNotification(&hcan1, CAN_IT_RX_FIFO0_MSG_PENDING); */

emm42_motor_t motor;
emm42_motor_init(&motor, &hcan1, 1);       /* 地址 1，0 是广播 */

emm42_motor_set_enable(&motor, 1);
emm42_motor_set_speed(&motor, EMM42_DIR_CW, 300, 10, EMM42_SYNC_DISABLE);
emm42_motor_query_position(&motor);

/* ISR 里只入队，不做协议解析。 */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    emm42_motor_can_rx_isr(hcan);
}

/* 任务里解析。下面的钩子让 ISR 用任务通知唤醒这个任务。 */
static TaskHandle_t g_motor_rx_task;

static void motor_rx_notify(void *context)
{
    BaseType_t woken = pdFALSE;
    (void)context;
    vTaskNotifyGiveFromISR(g_motor_rx_task, &woken);
    portYIELD_FROM_ISR(woken);
}

void motor_rx_task(void *arg)
{
    (void)arg;
    emm42_motor_set_rx_notify(motor_rx_notify, NULL);
    for (;;)
    {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        emm42_motor_process_rx();
    }
}
```

没有 RTOS 时，在任务/主循环里反复调用 `emm42_motor_process_rx()`，或者不用通知钩子。

```c
/* 其它任务读状态时用快照，得到同一时刻的一致副本。 */
emm42_motor_snapshot_t snapshot;
emm42_motor_get_snapshot(&motor, &snapshot);
if (snapshot.pos_fresh != 0U)
{
    int32_t position = snapshot.real_position;
    (void)position;
}
```

- `emm42_motor_can_rx_isr()` 在 HAL CAN FIFO0 回调（中断上下文）调用，只把匹配电机的
  原始帧放进 `EMM42_RX_QUEUE_SIZE` 个槽位的静态队列；队列满时增加 `rx_drop_count`。
- `emm42_motor_process_rx()` 在任务上下文调用，解析协议并更新状态。
- 其它任务不要裸读结构体字段；用 `emm42_motor_get_snapshot()`（关中断拷贝）或读单个
  32 位字段。快照 getter 内部关中断，更新时间也被关中断保护。
- `emm42_motor_set_rx_notify()` 的钩子在 ISR 里调用，内部只能用 FromISR API。
- 发送走 **TX 队列**（`EMM42_TX_QUEUE_SIZE=32`），命令函数只入队并在入队后 **kick** 一次，
  不再阻塞等邮箱；`emm42_motor_tx_isr()` 由 `HAL_CAN_TxMailbox0/1/2CompleteCallback()`
  在 TX 邮箱空中断里调用，继续泵队列。队列为空时 ISR 直接返回，下一次入队会重新 kick，
  不会出现“队列空后 TX 中断到来就再也不发”的卡死；见 [Board_Can.c](../../BSP/Src/Board_Can.c)
  对 `CAN1_TX_IRQn` 和 `CAN_IT_TX_MAILBOX_EMPTY` 的使能。
- 同一个 CAN 总线上的命令请由一个任务串行发送，避免多包命令的包序号交错。
- 默认校验字节为 `0x6B`（`EMM42_CHECKSUM_BYTE`）；若电机菜单改过校验方式，需要同步改约定。
- 查询结果是异步的；长响应（多帧）不解析。
- 位置模式：`EMM42_POS_RELATIVE=0x00`，`EMM42_POS_ABSOLUTE=0x01`。
- 速度/加速度字段含义见手册；`acc=0` 为不使用曲线加减速。

## 已实现的手册指令

| 功能 | API | 功能码 | 手册 |
| --- | --- | --- | --- |
| 使能/释放 | `emm42_motor_set_enable` | F3 AB | 6.3.1 |
| 速度模式 | `emm42_motor_set_speed` | F6 | 6.3.1 |
| 位置模式 | `emm42_motor_set_position` | FD | 6.3.1 |
| 立即停止 | `emm42_motor_stop` | FE 98 | 6.3.1 |
| 多机同步触发 | `emm42_motor_sync_trigger` | FF 66（广播） | 6.3.1 / 6.5 |
| 设置单圈零点 | `emm42_motor_set_zero_point` | 93 88 | 6.3.2 |
| 触发回零 | `emm42_motor_trigger_homing` | 9A | 6.3.2 |
| 退出回零 | `emm42_motor_stop_homing` | 9C 48 | 6.3.2 |
| 读取回零状态 | `emm42_motor_query_homing_status` | 3B | 6.3.2 |
| 编码器校准 | `emm42_motor_encoder_calibrate` | 06 45 | 6.3.3 |
| 当前位置清零 | `emm42_motor_clear_position` | 0A 6D | 6.3.3 |
| 解除堵转保护 | `emm42_motor_release_stall_protection` | 0E 52 | 6.3.3 |
| 读版本 | `emm42_motor_query_version` | 1F | 6.3.4 |
| 读总线电压 | `emm42_motor_query_voltage` | 24 | 6.3.4 |
| 读相电流 | `emm42_motor_query_current` | 27 | 6.3.4 |
| 读编码器 | `emm42_motor_query_encoder` | 31 | 6.3.4 |
| 读输入脉冲 | `emm42_motor_query_input_pulses` | 32 | 6.3.4 |
| 读目标位置 | `emm42_motor_query_target_position` | 33 | 6.3.4 |
| 读实时目标位置 | `emm42_motor_query_target_realtime` | 34 | 6.3.4 |
| 读实时转速 | `emm42_motor_query_speed` | 35 | 6.3.4 |
| 读实时位置 | `emm42_motor_query_position` | 36 | 6.3.4 |
| 读位置误差 | `emm42_motor_query_position_error` | 37 | 6.3.4 |
| 读状态标志 | `emm42_motor_query_status` | 3A | 6.3.4 |
| 原始命令 | `emm42_motor_send_raw` | 自定义 | 6.2/6.3 |

`emm42_motor_send_raw()` 可以发送表中未封装的命令（命令缓冲区包含功能码和最后
一字节校验、不含地址）；多包拆包和 CAN 扩展 ID 由库处理。手册里的长配置读取
（0x21/0x42/0x43 等）响应超过 8 字节，目前不解析。

## 对旧驱动代码的修正

旧代码存档在 `OpenLib/驱动/_legacy/42Emm`：

- 旧 `can.c` 直接包含 CubeMX 的 `MX_CANx_Init`/MSP/IRQ 定义，放进本工程会和
  `Core/Src/can.c` 重复符号；新库把 CAN 初始化留给工程，库只做协议和收发。
- 旧 CAN 发送队列需要外部任务持续调用 `CAN_TxProcessQueue`，且没有自动启动发送；
  新实现直接申请 HAL 发送邮箱，5ms 超时，不再依赖调度任务。
- 旧队列 `memcpy(..., 8)` 不看 DLC，短数据会越界读；已删除队列。
- 旧接收回调没有长度检查；新解析器检查每个响应的字节数。
- 旧接收回调在 CAN 中断里直接解析协议；新库的 ISR 只把原始帧放进固定容量队列，
  解析放到任务里的 `emm42_motor_process_rx()`，并可用 ISR→任务通知钩子唤醒任务。
- 旧 `is_enabled` 从 F3 应答的 `pData[3]` 解析，偏移错误；新代码用 0x3A 状态查询。
- 旧定义把 `MOTOR_POS_ABS=0x00`/`MOTOR_POS_REL=0x01` 写反了；手册是
  `00=相对`、`01=绝对`，已改正。
- 旧 `ResetPosition` 发送 `4A C5`，不是手册的“当前位置清零”；已改为 `0A 6D`。
- 旧 `Emm57_Motor_ControlPosition` 使用 0xFB，不在 Emm42 V5.0 Rev1.3 手册中，
  不再放进本库；需要兼容旧 Emm57 时查阅 `_legacy`。
- 新增停止、同步、回零、校准、清位置、解除堵转、状态/电压/电流/脉冲读取等命令。

旧接口迁移关系：`Emm42_Motor_Init`→`emm42_motor_init`；
`ControlSpeed`/`ControlSpeedSy`→`emm42_motor_set_speed(..., sync)`；
`ControlPosition`/`ControlPositionSy`→`emm42_motor_set_position(..., sync)`；
`SyEnable`→`emm42_motor_sync_trigger`；`ResetPosition`→`emm42_motor_clear_position`。
