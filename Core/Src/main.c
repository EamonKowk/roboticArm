#include "main.h"
/* USER CODE BEGIN Includes */
#include "axis_id.h"
#include <stdio.h>
#include <string.h>
/* USER CODE END Includes */

UART_HandleTypeDef huart1;

/* USER CODE BEGIN PV */
/*
 * 测试模式选择（两个开关不能同时为 1）：
 *   AUTO_FOUR_AXIS_TEST=1：四轴上电自动 200 步正/反循环，不驱动舵机。
 *   SERVO_TEST_MODE=1：四轴保持 EN 低，PA6 固定输出 SERVO_TEST_US 舵机脉宽。
 *   两者都为 0：原来的串口控制台模式（axis_console.ps1）。
 */
#ifndef AUTO_FOUR_AXIS_TEST
#define AUTO_FOUR_AXIS_TEST 0
#endif
#ifndef SERVO_TEST_MODE
#define SERVO_TEST_MODE 1
#endif
/* 复位/张开位置：1500us 时实测为最大张角。 */
#ifndef SERVO_RESET_US
#define SERVO_RESET_US 1500u
#endif
/* 固定舵机测试脉宽，范围 1000..1700 us；当前夹紧候选值。 */
#ifndef SERVO_TEST_US
#define SERVO_TEST_US 1000u
#endif
/* 循环中在复位/张开和夹紧位置各保持多久。 */
#ifndef SERVO_RESET_HOLD_MS
#define SERVO_RESET_HOLD_MS 1000u
#endif
#ifndef SERVO_CLAMP_HOLD_MS
#define SERVO_CLAMP_HOLD_MS 1000u
#endif
/* 复位值与夹紧值之间平滑过渡的步长和间隔。 */
#ifndef SERVO_RAMP_STEP_US
#define SERVO_RAMP_STEP_US 5u
#endif
#ifndef SERVO_RAMP_STEP_MS
#define SERVO_RAMP_STEP_MS 20u
#endif
#if SERVO_RAMP_STEP_US == 0u
#error "SERVO_RAMP_STEP_US must be > 0"
#endif
#if AUTO_FOUR_AXIS_TEST && SERVO_TEST_MODE
#error "AUTO_FOUR_AXIS_TEST and SERVO_TEST_MODE cannot both be 1"
#endif
#if SERVO_TEST_US < 1000u || SERVO_TEST_US > 1700u
#error "SERVO_TEST_US must be within 1000..1700 us"
#endif
#if !AUTO_FOUR_AXIS_TEST && !SERVO_TEST_MODE
static AxisState axis;
#endif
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

#if !AUTO_FOUR_AXIS_TEST && !SERVO_TEST_MODE
/* 上电和查询时都报告固件中的映射，方便控制台识别旧固件。 */
static const char pin_map[] = "AXISMAP CN1=SWAP_CHANNELS CN3=SWAP_CHANNELS TEST=RUN4\r\n";
#endif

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
    output_low((Pin){GPIOA, GPIO_PIN_6}); /* 待机时 H1 保持低电平。 */
    pins_ready = true;
}

static void steps_low(void)
{
    for (unsigned i = 0; i < AXES; ++i) write_pin(pins[i].step, false);
}

#if AUTO_FOUR_AXIS_TEST
/* 自动四轴测试：先 200 步正转，再 200 步反转，循环往复；PA6 始终保持低电平。 */
static void auto_dirs(int8_t dir)
{
    for (unsigned i = 0; i < AXES; ++i)
        write_pin(pins[i].dir, dir * axis_sign(i) > 0);
}

static void auto_steps(unsigned count)
{
    for (unsigned n = 0; n < count; ++n) {
        for (unsigned i = 0; i < AXES; ++i) write_pin(pins[i].step, true);
        HAL_Delay(CYCLE_HALF_MS);
        for (unsigned i = 0; i < AXES; ++i) write_pin(pins[i].step, false);
        HAL_Delay(CYCLE_HALF_MS);
    }
}

static void auto_cycle_init(void)
{
    for (unsigned i = 0; i < AXES; ++i) write_pin(pins[i].en, true);
    auto_dirs(1);
    HAL_Delay(ARM_SETTLE_MS);
}

static void auto_cycle_once(void)
{
    auto_dirs(1);
    auto_steps(CYCLE_STEPS);
    auto_dirs(-1);
    HAL_Delay(CYCLE_HALF_MS);
    auto_steps(CYCLE_STEPS);
    auto_dirs(1);
    HAL_Delay(CYCLE_HALF_MS);
}
#else
/* H1 的 PA6 复用为 TIM3_CH1。PWM 由硬件维持，不阻塞 STEP 或串口。 */
static void servo_set(uint16_t us)
{
    static uint16_t previous;
    if (us == previous) return;
    if (!us) {
        TIM3->CCER = 0;
        TIM3->CR1 = 0;
        output_low((Pin){GPIOA, GPIO_PIN_6});
    } else if (!previous) {
        __HAL_RCC_TIM3_CLK_ENABLE();
        uint32_t clock = HAL_RCC_GetPCLK1Freq();
        if (RCC->CFGR & RCC_CFGR_PPRE1) clock *= 2u;
        TIM3->PSC = clock / 1000000u - 1u;
        TIM3->ARR = 19999u;
        TIM3->CCR1 = us;
        TIM3->CCMR1 = TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE;
        TIM3->CR1 = TIM_CR1_ARPE;
        TIM3->EGR = TIM_EGR_UG;
        TIM3->SR = 0;
        GPIO_InitTypeDef pin = {
            .Pin = GPIO_PIN_6, .Mode = GPIO_MODE_AF_PP, .Pull = GPIO_NOPULL,
            .Speed = GPIO_SPEED_FREQ_LOW, .Alternate = GPIO_AF2_TIM3
        };
        HAL_GPIO_Init(GPIOA, &pin);
        TIM3->CCER = TIM_CCER_CC1E;
        TIM3->CR1 |= TIM_CR1_CEN;
    } else {
        TIM3->CCR1 = us;
    }
    previous = us;
}

#if SERVO_TEST_MODE
static void servo_log(const char *text)
{
    size_t n = strlen(text);
    if (n)
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)n, 25u);
}

static void servo_ramp(uint16_t from, uint16_t to)
{
    int32_t us = (int32_t)from;
    const int32_t target = (int32_t)to;
    const int32_t step = (int32_t)SERVO_RAMP_STEP_US;

    while (us != target) {
        if (us < target) {
            us += step;
            if (us > target) us = target;
        } else {
            us -= step;
            if (us < target) us = target;
        }
        servo_set((uint16_t)us);
        HAL_Delay(SERVO_RAMP_STEP_MS);
    }
}
#endif
#endif

#if !AUTO_FOUR_AXIS_TEST && !SERVO_TEST_MODE
/* 只在边沿或状态改变时写引脚。切换选择不释放先前已使能的轴。 */
static void sync_outputs(AxisEvent event)
{
    static bool was_high;
    if (was_high && !axis.high) steps_low();
    if (event == AX_RUN || event == AX_TURN) {
        for (unsigned i = 0; i < AXES; ++i)
            write_pin(pins[i].dir, axis.cycle_dir * axis_sign(i) > 0);
    }
    if (event == AX_ARMED || event == AX_FREE || event == AX_RUN) {
        for (unsigned i = 0; i < AXES; ++i)
            write_pin(pins[i].en, (axis.enabled & (1u << i)) != 0);
    }
    if (event == AX_MOVE) write_pin(pins[axis.sel - 1].dir, axis.direction > 0);
    if (!was_high && axis.high) {
        if (axis.cycling) {
            for (unsigned i = 0; i < AXES; ++i) write_pin(pins[i].step, true);
        } else {
            write_pin(pins[axis.sel - 1].step, true);
        }
    }
    servo_set(axis.servo_us);
    was_high = axis.high;
}

static void report(AxisEvent event)
{
    static const char *const label[] = {
        [AX_STATUS] = "STATUS", [AX_SELECT] = "SELECT", [AX_ARMED] = "ARMED",
        [AX_MOVE] = "MOVE", [AX_DONE] = "DONE", [AX_STOP] = "STOP",
        [AX_FREE] = "FREE", [AX_IDLE] = "IDLE", [AX_WAIT] = "WAIT",
        [AX_RANGE] = "RANGE", [AX_LOCKED] = "LOCKED", [AX_BUSY] = "BUSY",
        [AX_INVALID] = "INVALID", [AX_FAULT] = "FAULT",
        [AX_PENDING] = "PENDING", [AX_RUN] = "RUN", [AX_LINK_LOST] = "LINK_LOST"
    };
    if (event == AX_NONE || event == AX_TURN) return;
    if (event == AX_PONG) {
        if (HAL_UART_Transmit(&huart1, (uint8_t *)"~\r\n", 3u, 5u) != HAL_OK)
            Error_Handler();
        return;
    }
    if (event == AX_STATUS &&
        HAL_UART_Transmit(&huart1, (uint8_t *)pin_map, sizeof pin_map - 1U, 25u) != HAL_OK)
        Error_Handler();
    char msg[104];
    unsigned en = axis.enabled;
    int n = snprintf(msg, sizeof msg,
        "AXIS1 %s sel=%u arm=%u en=%u%u%u%u pos=%d,%d,%d,%d left=%u\r\n",
        label[event], (unsigned)axis.sel, (unsigned)axis.armed,
        en & 1u, (en >> 1) & 1u, (en >> 2) & 1u, (en >> 3) & 1u,
        axis_position(&axis, 0), axis_position(&axis, 1),
        axis_position(&axis, 2), axis_position(&axis, 3), (unsigned)axis.left);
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
#endif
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
#if SERVO_TEST_MODE
  {
    char msg[128];
    int n = snprintf(msg, sizeof msg,
        "SERVO CYCLE reset=%u us test=%u us hold=%u/%u ms ramp=%u us/%u ms\r\n",
        (unsigned)SERVO_RESET_US, (unsigned)SERVO_TEST_US,
        (unsigned)SERVO_RESET_HOLD_MS, (unsigned)SERVO_CLAMP_HOLD_MS,
        (unsigned)SERVO_RAMP_STEP_US, (unsigned)SERVO_RAMP_STEP_MS);
    if (n > 0 && (unsigned)n < sizeof msg)
        (void)HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)n, 25u);
  }
  servo_set(SERVO_RESET_US);
  servo_log("SERVO RESET\r\n");
  HAL_Delay(SERVO_RESET_HOLD_MS);
#elif AUTO_FOUR_AXIS_TEST
  auto_cycle_init();
#else
  report(AX_STATUS);
#endif
  /* USER CODE END 2 */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
#if SERVO_TEST_MODE
    /* 反复：复位/张开 → 平滑夹紧 → 保持 → 平滑复位 → 保持。 */
    servo_log("SERVO RAMP\r\n");
    servo_ramp(SERVO_RESET_US, SERVO_TEST_US);
    servo_log("SERVO CLAMP\r\n");
    HAL_Delay(SERVO_CLAMP_HOLD_MS);
    servo_log("SERVO RAMP\r\n");
    servo_ramp(SERVO_TEST_US, SERVO_RESET_US);
    servo_log("SERVO RESET\r\n");
    HAL_Delay(SERVO_RESET_HOLD_MS);
#elif AUTO_FOUR_AXIS_TEST
    auto_cycle_once();
#else
    axis_poll();
#endif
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
