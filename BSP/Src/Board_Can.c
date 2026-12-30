// CAN1/CAN2 双总线集成：1Mbps 位时序由 CubeMX 生成的 Core/Src/can.c 完成
// （CAN1/CAN2 都必须是 Prescaler=3, BS1=10TQ, BS2=3TQ）。
// 这里只配置过滤器、启动总线并转发 HAL RX/TX 回调：
//   - CAN1 使用 filter bank 0，CAN2 使用 bank 14（CAN2SB=14）；
//   - 两条总线都是 FIFO0 pass-all，中断优先级 6，与 canrx 任务配合；
//   - Emm42 驱动按帧携带的 hcan 区分总线，RX 回调把 hcan 一起交给驱动的 ISR。
#include "Board_Can.h"
#include "main.h"
#include "can.h"
#include "emm42_motor.h"

#define BOARD_CAN1_FILTER_BANK 0U
#define BOARD_CAN2_FILTER_BANK 14U
#define BOARD_CAN_SLAVE_START_BANK 14U

static volatile uint8_t s_can_started[2];
// 启动失败定位：-1 未尝试，-2 过滤器配置失败，-3 HAL_CAN_Start 失败，-4 通知使能失败。
static volatile int8_t s_can_start_rc[2] = {-1, -1};

static int Board_Can_StartBus(uint8_t bus, uint8_t filter_bank)
{
    CAN_HandleTypeDef *hcan;
    IRQn_Type rx_irq;
    IRQn_Type tx_irq;
    CAN_FilterTypeDef filter = {0};
    uint32_t idx;

    if (bus == 1U)
    {
        hcan = &hcan1;
        rx_irq = CAN1_RX0_IRQn;
        tx_irq = CAN1_TX_IRQn;
        idx = 0U;
    }
    else if (bus == 2U)
    {
        hcan = &hcan2;
        rx_irq = CAN2_RX0_IRQn;
        tx_irq = CAN2_TX_IRQn;
        idx = 1U;
    }
    else
    {
        return -1;
    }

    if (s_can_started[idx] != 0U)
    {
        return 0;
    }
    // CAN2 的过滤器寄存器挂在 CAN1 上，且 CAN1 时钟由 CAN1 启动路径先打开；
    // 因此要求先启动 CAN1，再启动 CAN2。
    if ((bus == 2U) && (s_can_started[0] == 0U))
    {
        return -1;
    }

    // .ioc 里也打开了 CAN1_RX0；这里再设置一次，防止以后重新生成丢失。
    // TX 邮箱空中断走独立的 CANx_TX_IRQn；Emm42 驱动的 TX 队列靠它继续排空。
    HAL_NVIC_SetPriority(rx_irq, 6, 0);
    HAL_NVIC_EnableIRQ(rx_irq);
    HAL_NVIC_SetPriority(tx_irq, 6, 0);
    HAL_NVIC_EnableIRQ(tx_irq);

    filter.FilterBank = filter_bank;
    filter.FilterMode = CAN_FILTERMODE_IDMASK;
    filter.FilterScale = CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh = 0x0000;
    filter.FilterIdLow = 0x0000;
    filter.FilterMaskIdHigh = 0x0000;
    filter.FilterMaskIdLow = 0x0000;
    filter.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    filter.FilterActivation = ENABLE;
    filter.SlaveStartFilterBank = BOARD_CAN_SLAVE_START_BANK;

    if (HAL_CAN_ConfigFilter(hcan, &filter) != HAL_OK)
    {
        s_can_start_rc[idx] = -2;
        HAL_NVIC_DisableIRQ(rx_irq);
        HAL_NVIC_DisableIRQ(tx_irq);
        return -2;
    }
    if (HAL_CAN_Start(hcan) != HAL_OK)
    {
        s_can_start_rc[idx] = -3;
        HAL_NVIC_DisableIRQ(rx_irq);
        HAL_NVIC_DisableIRQ(tx_irq);
        return -3;
    }
    if (HAL_CAN_ActivateNotification(hcan,
                                     CAN_IT_RX_FIFO0_MSG_PENDING |
                                     CAN_IT_TX_MAILBOX_EMPTY) != HAL_OK)
    {
        s_can_start_rc[idx] = -4;
        HAL_NVIC_DisableIRQ(rx_irq);
        HAL_NVIC_DisableIRQ(tx_irq);
        return -4;
    }

    s_can_started[idx] = 1U;
    s_can_start_rc[idx] = 0;
    return 0;
}

int Board_Can1_Start(void)
{
    return Board_Can_StartBus(1U, BOARD_CAN1_FILTER_BANK);
}

int Board_Can2_Start(void)
{
    return Board_Can_StartBus(2U, BOARD_CAN2_FILTER_BANK);
}

uint8_t Board_Can1_IsStarted(void)
{
    return s_can_started[0];
}

uint8_t Board_Can2_IsStarted(void)
{
    return s_can_started[1];
}

uint8_t Board_Can_IsStarted(uint8_t bus)
{
    if (bus == 1U)
    {
        return s_can_started[0];
    }
    if (bus == 2U)
    {
        return s_can_started[1];
    }
    return 0U;
}

int Board_Can_StartResult(uint8_t bus)
{
    if (bus == 1U)
    {
        return (int)s_can_start_rc[0];
    }
    if (bus == 2U)
    {
        return (int)s_can_start_rc[1];
    }
    return -1;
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

// CAN2 的 RX0/TX 中断向量由 BSP 提供（Core 的 stm32f4xx_it.c 只生成了 CAN1_RX0）。
void CAN2_RX0_IRQHandler(void)
{
    HAL_CAN_IRQHandler(&hcan2);
}

void CAN2_TX_IRQHandler(void)
{
    HAL_CAN_IRQHandler(&hcan2);
}
