#include "main.h"
#include "grip_control.h"
#include <stdio.h>

static UART_HandleTypeDef serial;

/* 与四轴固件使用同一引脚表。所有 EN、STEP、DIR 保持低电平。 */
static void pins_low(GPIO_TypeDef *port, uint16_t mask)
{
    GPIO_InitTypeDef pin = {
        .Pin = mask, .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL, .Speed = GPIO_SPEED_FREQ_LOW
    };
    HAL_GPIO_WritePin(port, mask, GPIO_PIN_RESET);
    HAL_GPIO_Init(port, &pin);
}

static void idle_outputs(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    pins_low(GPIOA, GPIO_PIN_6);
    pins_low(GPIOD, GPIO_PIN_6 | GPIO_PIN_7);
    pins_low(GPIOE, GPIO_PIN_2 | GPIO_PIN_3);
    pins_low(GPIOC, GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9);
    pins_low(GPIOF, GPIO_PIN_6 | GPIO_PIN_7);
}

void Error_Handler(void)
{
    __disable_irq();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    pins_low(GPIOA, GPIO_PIN_6);
    while (1) {}
}

static void pwm_init(void)
{
    /* 复位后的 HSI 16 MHz。与主程序一样，TIM3 通道 1 驱动 PA6。 */
    if (HAL_RCC_GetPCLK1Freq() != 16000000u || (RCC->CFGR & RCC_CFGR_PPRE1))
        Error_Handler();
    __HAL_RCC_TIM3_CLK_ENABLE();
    TIM3->PSC = 15u;
    TIM3->ARR = 19999u;
    TIM3->CCR1 = 0u;
    TIM3->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE;
    TIM3->CR1 = TIM_CR1_ARPE;
    TIM3->EGR = TIM_EGR_UG;
    TIM3->CCER = TIM_CCER_CC1E;
    TIM3->CR1 |= TIM_CR1_CEN;
    GPIO_InitTypeDef pin = {
        .Pin = GPIO_PIN_6, .Mode = GPIO_MODE_AF_PP,
        .Pull = GPIO_PULLDOWN, .Speed = GPIO_SPEED_FREQ_LOW,
        .Alternate = GPIO_AF2_TIM3
    };
    HAL_GPIO_Init(GPIOA, &pin);
}

static void uart_init(void)
{
    serial.Instance = USART1;
    serial.Init.BaudRate = 115200;
    serial.Init.WordLength = UART_WORDLENGTH_8B;
    serial.Init.StopBits = UART_STOPBITS_1;
    serial.Init.Parity = UART_PARITY_NONE;
    serial.Init.Mode = UART_MODE_TX_RX;
    serial.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    serial.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&serial) != HAL_OK) Error_Handler();
    /* 排针断开时，RX 仍保持空闲高电平。 */
    MODIFY_REG(GPIOA->PUPDR, GPIO_PUPDR_PUPD10, GPIO_PUPDR_PUPD10_0);
}

static void apply(const Grip *g, Reply reply)
{
    if (reply == SILENT) return;
    /* CCR1 预装载，最迟下一帧生效，避免产生半个脉冲。 */
    TIM3->CCR1 = g->enabled ? g->us : 0u;
    static const char *const notes[] = {
        [STATUS] = "", [STOPPED] = " STOP", [TIMEOUT] = " IDLE",
        [LIMIT] = " LIMIT", [TOO_FAST] = " WAIT", [NEED_ARM] = " SEND_ARM",
        [BAD_COMMAND] = " INVALID", [RX_FAULT] = " UART_ERROR"
    };
    char msg[100];
    int n;
    if (reply == MARK_OPEN || reply == MARK_GRASP) {
        n = snprintf(msg, sizeof msg, "GRIP %s=%u\r\n",
                     reply == MARK_OPEN ? "OPEN" : "GRASP", (unsigned)g->us);
    } else {
        n = snprintf(msg, sizeof msg, "GRIP %s us=%u open=%u grasp=%u%s\r\n",
                     g->enabled ? "ON" : "OFF", (unsigned)g->us,
                     (unsigned)g->open_us, (unsigned)g->grasp_us, notes[reply]);
    }
    if (n <= 0 || (unsigned)n >= sizeof msg ||
        HAL_UART_Transmit(&serial, (uint8_t *)msg, (uint16_t)n, 25u) != HAL_OK)
        Error_Handler();
}

int main(void)
{
    HAL_Init();
    idle_outputs();
    pwm_init();
    uart_init();
    Grip g;
    grip_init(&g);
    apply(&g, STATUS);
    for (;;) {
        uint32_t now = HAL_GetTick();
        apply(&g, grip_tick(&g, now));
        uint32_t sr = USART1->SR;
        if (sr & (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) {
            (void)USART1->DR;  /* 已读 SR，读 DR 清错误。 */
            grip_input(&g, 'X', now);
            apply(&g, RX_FAULT);
        } else if (sr & USART_SR_RXNE) {
            char c = (char)USART1->DR;
            apply(&g, grip_input(&g, c, now));
        }
    }
}
