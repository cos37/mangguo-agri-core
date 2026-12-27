// CAN1 总线集成：外设初始化和 1Mbps 位时序由 CubeMX 生成的 Core/Src/can.c
// 完成；这里只配置过滤器、启动总线并转发 HAL RX 回调。
#include "Board_Can.h"
#include "main.h"
#include "can.h"
#include "emm42_motor.h"

static volatile uint8_t s_can1_started = 0;

int Board_Can1_Start(void)
{
    CAN_FilterTypeDef filter = {0};

    if (s_can1_started != 0U)
    {
        return 0;
    }

    // .ioc 里也打开了 CAN1_RX0；这里再设置一次，防止以后重新生成丢失。
    HAL_NVIC_SetPriority(CAN1_RX0_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(CAN1_RX0_IRQn);
    // TX 邮箱空中断走独立的 CAN1_TX_IRQn；Emm42 驱动的 TX 队列靠它继续排空。
    HAL_NVIC_SetPriority(CAN1_TX_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(CAN1_TX_IRQn);

    filter.FilterBank = 0;
    filter.FilterMode = CAN_FILTERMODE_IDMASK;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh = 0x0000;
    filter.FilterIdLow = 0x0000;
    filter.FilterMaskIdHigh = 0x0000;
    filter.FilterMaskIdLow = 0x0000;
    filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    filter.FilterActivation = ENABLE;
    filter.SlaveStartFilterBank = 14;

    if (HAL_CAN_ConfigFilter(&hcan1, &filter) != HAL_OK)
    {
        return -1;
    }
    if (HAL_CAN_Start(&hcan1) != HAL_OK)
    {
        return -1;
    }
    if (HAL_CAN_ActivateNotification(&hcan1,
                                     CAN_IT_RX_FIFO0_MSG_PENDING |
                                     CAN_IT_TX_MAILBOX_EMPTY) != HAL_OK)
    {
        return -1;
    }

    s_can1_started = 1;
    return 0;
}

uint8_t Board_Can1_IsStarted(void)
{
    return s_can1_started;
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    emm42_motor_can_rx_isr(hcan);
}

// 任意一个 TX 邮箱发完就通知 Emm42 继续从 TX 队列取帧；
// 队列为空时驱动内部直接返回，下一次 enqueue 会重新 kick。
void HAL_CAN_TxMailbox0CompleteCallback(CAN_HandleTypeDef *hcan)
{
    (void)hcan;
    emm42_motor_tx_isr();
}

void HAL_CAN_TxMailbox1CompleteCallback(CAN_HandleTypeDef *hcan)
{
    (void)hcan;
    emm42_motor_tx_isr();
}

void HAL_CAN_TxMailbox2CompleteCallback(CAN_HandleTypeDef *hcan)
{
    (void)hcan;
    emm42_motor_tx_isr();
}

// CAN1_TX_IRQn 向量：HAL 的 TX 邮箱空中断统一走 HAL_CAN_IRQHandler。
void CAN1_TX_IRQHandler(void)
{
    HAL_CAN_IRQHandler(&hcan1);
}
