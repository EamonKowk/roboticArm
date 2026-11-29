#include "main.h"
UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */
static const uint16_t servo_pulse_us[] = {1500U, 1300U, 1500U, 1700U};
static volatile uint32_t stepper_completed_moves = 0U;
/* CLion watch: 0 = waiting, 1..4 = one motor, 5 = all four. */
static volatile uint32_t stepper_test_stage = 0U;
/* USER CODE END PV */

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);

/* USER CODE BEGIN 0 */
#define STEPPER_COUNT 4U

typedef struct {
  GPIO_TypeDef *port;
  uint16_t pin;
} OutputPin;

typedef struct {
  OutputPin step;
  OutputPin dir;
  OutputPin en;
} StepperPins;

/* Wiring order: STEP, DIR, EN. EN is active high on both D36A boards. */
static const StepperPins steppers[STEPPER_COUNT] = {
  {{GPIOC, GPIO_PIN_6}, {GPIOC, GPIO_PIN_7}, {GPIOD, GPIO_PIN_6}}, /* board 1, A */
  {{GPIOC, GPIO_PIN_8}, {GPIOC, GPIO_PIN_9}, {GPIOD, GPIO_PIN_7}}, /* board 1, B */
  {{GPIOF, GPIO_PIN_6}, {GPIOC, GPIO_PIN_0}, {GPIOE, GPIO_PIN_3}}, /* board 2, A */
  {{GPIOF, GPIO_PIN_7}, {GPIOC, GPIO_PIN_1}, {GPIOE, GPIO_PIN_2}}, /* board 2, B */
};

typedef struct {
  int16_t pulses;            /* Sign selects DIR. Zero leaves this axis idle. */
  uint16_t half_period_ms;   /* Time high and time low, at least 1 ms for a moving axis. */
} StepperCommand;

/* Columns are M1, M2, M3, M4. Each row is followed by its exact reverse. */
static const StepperCommand test_moves[][STEPPER_COUNT] = {
  {[0] = {200, 5U}},
  {[1] = {200, 5U}},
  {[2] = {200, 5U}},
  {[3] = {200, 5U}},
  {{200, 5U}, {-160, 6U}, {120, 8U}, {-100, 10U}},
};

static void WritePin(OutputPin pin, GPIO_PinState level)
{
  HAL_GPIO_WritePin(pin.port, pin.pin, level);
}

static void InitOutputLow(OutputPin pin)
{
  GPIO_InitTypeDef config = {0};
  config.Pin = pin.pin;
  config.Mode = GPIO_MODE_OUTPUT_PP;
  config.Pull = GPIO_NOPULL;
  config.Speed = GPIO_SPEED_FREQ_LOW;
  WritePin(pin, GPIO_PIN_RESET);
  HAL_GPIO_Init(pin.port, &config);
}

static void Stepper_Init(void)
{
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();

  for (uint32_t i = 0U; i < STEPPER_COUNT; ++i)
  {
    InitOutputLow(steppers[i].en);
    InitOutputLow(steppers[i].step);
    InitOutputLow(steppers[i].dir);
  }
}

static void Stepper_SetEnabled(const StepperCommand commands[], GPIO_PinState level)
{
  for (uint32_t i = 0U; i < STEPPER_COUNT; ++i)
  {
    if (commands[i].pulses != 0)
    {
      WritePin(steppers[i].en, level);
    }
  }
}

static void Stepper_Move(const StepperCommand commands[], int32_t direction_sign)
{
  struct {
    uint32_t last_edge_ms;
    uint16_t pulses_left;
    GPIO_PinState level;
  } axes[STEPPER_COUNT] = {0};
  uint32_t moving = 0U;

  for (uint32_t i = 0U; i < STEPPER_COUNT; ++i)
  {
    int32_t steps = commands[i].pulses * direction_sign;
    if (steps == 0)
    {
      continue;
    }
    WritePin(steppers[i].dir, steps > 0 ? GPIO_PIN_SET : GPIO_PIN_RESET);
    axes[i].pulses_left = (uint16_t)(steps > 0 ? steps : -steps);
    ++moving;
  }
  if (moving == 0U)
  {
    return;
  }

  HAL_Delay(5U);  /* DIR setup before the first rising edge. */
  uint32_t start_ms = HAL_GetTick();
  for (uint32_t i = 0U; i < STEPPER_COUNT; ++i)
  {
    if (axes[i].pulses_left != 0U)
    {
      axes[i].last_edge_ms = start_ms;
      axes[i].level = GPIO_PIN_SET;
      WritePin(steppers[i].step, GPIO_PIN_SET);
    }
  }

  /* SysTick wakes the CPU every millisecond. Each axis has its own pulse train. */
  while (moving != 0U)
  {
    __WFI();
    uint32_t now = HAL_GetTick();
    for (uint32_t i = 0U; i < STEPPER_COUNT; ++i)
    {
      if (axes[i].pulses_left == 0U || now - axes[i].last_edge_ms < commands[i].half_period_ms)
      {
        continue;
      }
      axes[i].last_edge_ms = now;
      axes[i].level = (axes[i].level == GPIO_PIN_SET) ? GPIO_PIN_RESET : GPIO_PIN_SET;
      WritePin(steppers[i].step, axes[i].level);
      if (axes[i].level == GPIO_PIN_RESET)
      {
        /* Finish on a falling edge so the final pulse has its full high time. */
        if (--axes[i].pulses_left == 0U)
        {
          --moving;
        }
      }
    }
  }
  ++stepper_completed_moves;
}

static void Stepper_RoundTrip(const StepperCommand commands[])
{
  Stepper_SetEnabled(commands, GPIO_PIN_SET);
  HAL_Delay(10U);  /* D36A wake-up. */
  Stepper_Move(commands, 1);
  HAL_Delay(1000U);
  Stepper_Move(commands, -1);
  HAL_Delay(500U);  /* Let the rotor settle before releasing holding torque. */
  Stepper_SetEnabled(commands, GPIO_PIN_RESET);
  HAL_Delay(500U);
}

static void Servo_PWM_Start(void)
{
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_TIM3_CLK_ENABLE();

  uint32_t timer_hz = HAL_RCC_GetPCLK1Freq();
  if ((RCC->CFGR & RCC_CFGR_PPRE1) != 0U)
  {
    timer_hz *= 2U;
  }

  /* Count in microseconds. One PWM frame is 20 ms. */
  TIM3->PSC = timer_hz / 1000000U - 1U;
  TIM3->ARR = 20000U - 1U;
  TIM3->CCR1 = servo_pulse_us[0];
  TIM3->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE;
  TIM3->CR1 = TIM_CR1_ARPE;
  TIM3->EGR = TIM_EGR_UG;
  TIM3->SR = 0U;

  GPIO_InitTypeDef pin = {0};
  pin.Pin = GPIO_PIN_6;
  pin.Mode = GPIO_MODE_AF_PP;
  pin.Pull = GPIO_NOPULL;
  pin.Speed = GPIO_SPEED_FREQ_LOW;
  pin.Alternate = GPIO_AF2_TIM3;
  HAL_GPIO_Init(GPIOA, &pin);

  TIM3->CCER = TIM_CCER_CC1E;
  HAL_NVIC_SetPriority(TIM3_IRQn, 2U, 0U);
  HAL_NVIC_EnableIRQ(TIM3_IRQn);
  TIM3->DIER = TIM_DIER_UIE;
  TIM3->CR1 |= TIM_CR1_CEN;
}

/* TIM3 generates one update per 20 ms frame, even during stepper delays. */
void TIM3_IRQHandler(void)
{
  static uint32_t frames = 0U;
  static uint32_t position = 0U;

  TIM3->SR = ~TIM_SR_UIF;
  if (++frames == 50U)
  {
    frames = 0U;
    position = (position + 1U) % (sizeof(servo_pulse_us) / sizeof(servo_pulse_us[0]));
    TIM3->CCR1 = servo_pulse_us[position];
  }
}
/* USER CODE END 0 */

int main(void)
{
  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  Stepper_Init();
  Servo_PWM_Start();
  HAL_Delay(1000U);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    for (uint32_t stage = 0U; stage < sizeof(test_moves) / sizeof(test_moves[0]); ++stage)
    {
      stepper_test_stage = stage + 1U;
      Stepper_RoundTrip(test_moves[stage]);
    }
    stepper_test_stage = 0U;
    HAL_Delay(2000U);
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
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

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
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

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
