#include "main.h"
/* USER CODE BEGIN Includes */
#include "grip_control.h"
#include <stdio.h>
/* USER CODE END Includes */

UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */
static Grip grip;
/* USER CODE END PV */

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);

/* USER CODE BEGIN 0 */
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

static void pwm_init(void)
{
    /* PA6 输出 TIM3_CH1。HSI 16 MHz，计数 1 µs，周期 20 ms。 */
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
        HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)n, 25u) != HAL_OK)
        Error_Handler();
}
/* USER CODE END 0 */

int main(void)
{
  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */

  HAL_Init();

  /* USER CODE BEGIN Init */
  idle_outputs();  /* 四轴禁用，PA6 先保持低电平。 */
  /* USER CODE END Init */

  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  /* USER CODE END SysInit */

  MX_GPIO_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  pwm_init();
  grip_init(&grip);
  apply(&grip, STATUS);
  /* USER CODE END 2 */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
    uint32_t now = HAL_GetTick();
    apply(&grip, grip_tick(&grip, now));
    uint32_t sr = USART1->SR;
    if (sr & (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) {
        (void)USART1->DR;  /* 已读 SR，读 DR 清错误。 */
        grip_input(&grip, 'X', now);
        apply(&grip, RX_FAULT);
    } else if (sr & USART_SR_RXNE) {
        char c = (char)USART1->DR;
        apply(&grip, grip_input(&grip, c, now));
    }
  }
  /* USER CODE END 3 */
}

/* 系统时钟直接使用 16 MHz 的 HSI，AHB、APB1 和 APB2 均不分频。 */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USART1 连接板载 CH340，串口格式为 115200、8N1。 */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */
  /* USER CODE END USART1_Init 0 */
  /* USER CODE BEGIN USART1_Init 1 */
  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */
  /* 串口跳线未接时 RX 保持空闲高电平。 */
  MODIFY_REG(GPIOA->PUPDR, GPIO_PUPDR_PUPD10, GPIO_PUPDR_PUPD10_0);
  /* USER CODE END USART1_Init 2 */

}

static void MX_GPIO_Init(void)
{
  /* USER CODE BEGIN MX_GPIO_Init_1 */
  /* USER CODE END MX_GPIO_Init_1 */

  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
/* USER CODE END 4 */

void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  pins_low(GPIOA, GPIO_PIN_6);
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
