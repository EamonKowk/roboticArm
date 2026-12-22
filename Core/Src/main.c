#include "main.h"
/* USER CODE BEGIN Includes */
#include "axis_id.h"
#include <stdio.h>
/* USER CODE END Includes */

UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */
static AxisState axis;
static bool pins_ready;
/* USER CODE END PV */

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);

/* USER CODE BEGIN 0 */
/* 第 7 版扩展板的两个简牛座已反焊。按 PCB 固定焊盘编号，
 * 3、5、7 对应 ST1、DIR1、EN1，4、6、8 对应 ST2、DIR2、EN2。
 * D36A 的 EN 高有效，STEP 计上升沿。 */
typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
} Pin;

typedef struct {
    Pin step, dir, en;
} Channel;

static const Channel pins[AXES] = {
    {{GPIOC, GPIO_PIN_8}, {GPIOC, GPIO_PIN_9}, {GPIOD, GPIO_PIN_7}}, /* M1 CN1 A */
    {{GPIOC, GPIO_PIN_6}, {GPIOC, GPIO_PIN_7}, {GPIOD, GPIO_PIN_6}}, /* M2 CN1 B */
    {{GPIOF, GPIO_PIN_7}, {GPIOC, GPIO_PIN_1}, {GPIOE, GPIO_PIN_2}}, /* M3 CN3 A */
    {{GPIOF, GPIO_PIN_6}, {GPIOC, GPIO_PIN_0}, {GPIOE, GPIO_PIN_3}}, /* M4 CN3 B */
};

/* 上电和查询时都报告固件中的映射，方便控制台识别旧固件。 */
static const char pin_map[] = "AXISMAP CN1=SWAP_CHANNELS CN3=SWAP_CHANNELS\r\n";

static void write_pin(Pin p, bool high)
{
    HAL_GPIO_WritePin(p.port, p.pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void output_low(Pin p)
{
    GPIO_InitTypeDef cfg = {
        .Pin = p.pin, .Mode = GPIO_MODE_OUTPUT_PP,
        .Pull = GPIO_NOPULL, .Speed = GPIO_SPEED_FREQ_LOW
    };
    write_pin(p, false);
    HAL_GPIO_Init(p.port, &cfg);
}

static void axis_pins_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    for (unsigned i = 0; i < AXES; ++i) output_low(pins[i].en);
    for (unsigned i = 0; i < AXES; ++i) {
        output_low(pins[i].step);
        output_low(pins[i].dir);
    }
    output_low((Pin){GPIOA, GPIO_PIN_6}); /* H1 不启动舵机 PWM。 */
    pins_ready = true;
}

static void steps_low(void)
{
    for (unsigned i = 0; i < AXES; ++i) write_pin(pins[i].step, false);
}

/* 只在边沿或状态改变时写引脚。切换选择不释放先前已使能的轴。 */
static void sync_outputs(AxisEvent event)
{
    static bool was_high;
    if (was_high && !axis.high) steps_low();
    if (event == AX_ARMED || event == AX_FREE) {
        for (unsigned i = 0; i < AXES; ++i)
            write_pin(pins[i].en, (axis.enabled & (1u << i)) != 0);
    }
    if (event == AX_MOVE) write_pin(pins[axis.sel - 1].dir, axis.direction > 0);
    if (!was_high && axis.high) write_pin(pins[axis.sel - 1].step, true);
    was_high = axis.high;
}

static void report(AxisEvent event)
{
    static const char *const label[] = {
        [AX_STATUS] = "STATUS", [AX_SELECT] = "SELECT", [AX_ARMED] = "ARMED",
        [AX_MOVE] = "MOVE", [AX_DONE] = "DONE", [AX_STOP] = "STOP",
        [AX_FREE] = "FREE", [AX_IDLE] = "IDLE", [AX_WAIT] = "WAIT",
        [AX_RANGE] = "RANGE", [AX_LOCKED] = "LOCKED", [AX_BUSY] = "BUSY",
        [AX_INVALID] = "INVALID", [AX_FAULT] = "FAULT"
    };
    if (event == AX_NONE) return;
    if (event == AX_STATUS &&
        HAL_UART_Transmit(&huart1, (uint8_t *)pin_map, sizeof pin_map - 1U, 25u) != HAL_OK)
        Error_Handler();
    char msg[104];
    unsigned en = axis.enabled;
    int n = snprintf(msg, sizeof msg,
        "AXIS1 %s sel=%u arm=%u en=%u%u%u%u pos=%d,%d,%d,%d left=%u\r\n",
        label[event], (unsigned)axis.sel, (unsigned)axis.armed,
        en & 1u, (en >> 1) & 1u, (en >> 2) & 1u, (en >> 3) & 1u,
        axis.pos[0], axis.pos[1], axis.pos[2], axis.pos[3], (unsigned)axis.left);
    if (n <= 0 || (unsigned)n >= sizeof msg ||
        HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)n, 25u) != HAL_OK)
        Error_Handler();
}

static void axis_poll(void)
{
    /* 串口先于下一步，X 不等行尾。接收错误时禁止继续走步。 */
    uint32_t sr = USART1->SR;
    AxisEvent event = AX_NONE;
    if (sr & (USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) {
        (void)USART1->DR;
        event = axis_fault(&axis);
    } else if (sr & USART_SR_RXNE) {
        char c = (char)USART1->DR;
        event = axis_byte(&axis, c, HAL_GetTick());
    }
    sync_outputs(event);
    report(event);
    event = axis_tick(&axis, HAL_GetTick());
    sync_outputs(event);
    report(event);
}
/* USER CODE END 0 */

int main(void)
{
  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */

  HAL_Init();

  /* USER CODE BEGIN Init */
  axis_pins_init();
  /* USER CODE END Init */

  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  /* USER CODE END SysInit */

  MX_GPIO_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  MODIFY_REG(GPIOA->PUPDR, GPIO_PUPDR_PUPD10, GPIO_PUPDR_PUPD10_0);
  report(AX_STATUS);
  /* USER CODE END 2 */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
    axis_poll();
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
  if (pins_ready) steps_low();  /* 故障时停发 STEP，维持原有 EN。 */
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
