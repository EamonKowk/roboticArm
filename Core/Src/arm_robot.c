/**
  ******************************************************************************
  * @file    arm_robot.c
  * @brief   4 路步进机械臂运动控制 + 夹爪舵机
  ******************************************************************************
  */

#include "arm_robot.h"
#include "main.h"

/* @@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@
 * @  接线表：按实际接线改这里（改完重新编译）
 * @    J1/J2 用的是你现在的 PC6/PC7、PC8/PC9 + PD6/PD7 使能。
 * @    J3/J4 的引脚是占位值（PD0~PD3），务必换成实际接线！
 * @    EN 填 NULL 表示该驱动器没有使能脚。
 * @@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@ */
/* 步进电机细分配置：整步数 x 细分 / 360 = 每度步数。按你的驱动板拨码改 */
#define MOTOR_STEPS_PER_REV  200.0f
#define MOTOR_MICROSTEPS       8.0f
#define MOTOR_STEPS_PER_DEG  (MOTOR_STEPS_PER_REV * MOTOR_MICROSTEPS / 360.0f)

typedef struct {
    GPIO_TypeDef *step_port;
    uint16_t      step_pin;
    GPIO_TypeDef *dir_port;
    uint16_t      dir_pin;
    GPIO_TypeDef *en_port;      /* NULL = 该轴没有使能脚 */
    uint16_t      en_pin;
    float         sign;         /* +1/-1：角度增大时 DIR 电平 */
    float         speed_dps;    /* 预留：单轴默认速度 */
} stepper_cfg_t;
static const stepper_cfg_t g_stepper[ARM_MOTOR_NUM] = {
    { GPIOC, GPIO_PIN_6, GPIOC, GPIO_PIN_7, GPIOD, GPIO_PIN_6, +1.0f, 60.0f },  /* J1 底座 */
    { GPIOC, GPIO_PIN_8, GPIOC, GPIO_PIN_9, GPIOD, GPIO_PIN_7, +1.0f, 60.0f },  /* J2 肩   */
    { GPIOD, GPIO_PIN_0, GPIOD, GPIO_PIN_1, NULL,  0U,        +1.0f, 60.0f },  /* J3 肘  TODO */
    { GPIOD, GPIO_PIN_2, GPIOD, GPIO_PIN_3, NULL,  0U,        +1.0f, 60.0f },  /* J4 腕  TODO */
};

static arm_joints_t s_cur;          /* 当前关节角（开环） */

/* ------------------------------------------------------------------ 延时 */

static uint8_t s_dwt_ok;

static void DelayUs(uint32_t us)
{
    if (s_dwt_ok != 0U)
    {
        uint32_t start = DWT->CYCCNT;
        uint32_t ticks = us * (SystemCoreClock / 1000000U);
        while ((DWT->CYCCNT - start) < ticks)
        {
        }
    }
    else
    {
        HAL_Delay((us + 999U) / 1000U);
    }
}

/* ------------------------------------------------------------------ 底层 */

static void StepPulse(GPIO_TypeDef *port, uint16_t pin)
{
    HAL_GPIO_WritePin(port, pin, GPIO_PIN_SET);
    DelayUs(3U);
    HAL_GPIO_WritePin(port, pin, GPIO_PIN_RESET);
}

static void PinAsOutput(GPIO_TypeDef *port, uint16_t pin)
{
    GPIO_InitTypeDef g = {0};

    if ((port == NULL) || (pin == 0U))
    {
        return;
    }
    g.Pin   = pin;
    g.Mode  = GPIO_MODE_OUTPUT_PP;
    g.Pull  = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(port, &g);
}

/* ------------------------------------------------------------------ 初始化 */

void Arm_Init(void)
{
    uint8_t i;

    /* DWT 周期计数器：用来做微秒级步进延时 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
    s_dwt_ok = ((DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) != 0U) ? 1U : 0U;

    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    for (i = 0U; i < ARM_MOTOR_NUM; i++)
    {
        PinAsOutput(g_stepper[i].step_port, g_stepper[i].step_pin);
        PinAsOutput(g_stepper[i].dir_port,  g_stepper[i].dir_pin);
        HAL_GPIO_WritePin(g_stepper[i].step_port, g_stepper[i].step_pin, GPIO_PIN_RESET);
        HAL_GPIO_WritePin(g_stepper[i].dir_port,  g_stepper[i].dir_pin,  GPIO_PIN_RESET);

        if (g_stepper[i].en_port != NULL)
        {
            PinAsOutput(g_stepper[i].en_port, g_stepper[i].en_pin);
            HAL_GPIO_WritePin(g_stepper[i].en_port, g_stepper[i].en_pin, GPIO_PIN_SET); /* 使能 */
        }
    }

    /* 停掉 main.c 里 TIM3 的演示动画：只留 PWM 输出给夹爪 */
    TIM3->DIER &= ~TIM_DIER_UIE;
    TIM3->SR    = 0U;
    HAL_NVIC_DisableIRQ(TIM3_IRQn);

    s_cur.j[0] = 0.0f;
    s_cur.j[1] = 0.0f;
    s_cur.j[2] = 0.0f;
    s_cur.j[3] = 0.0f;

    Gripper_Open();
}

/* ------------------------------------------------------------------ 夹爪 */

void Gripper_SetPulse(uint16_t us)
{
    if (us < 500U)   { us = 500U; }
    if (us > 2500U)  { us = 2500U; }
    TIM3->CCR1 = (uint32_t)us;
}

void Gripper_Open(void)
{
    Gripper_SetPulse(GRIPPER_OPEN_US);
}

void Gripper_Close(void)
{
    Gripper_SetPulse(GRIPPER_CLOSE_US);
}

/* -------------------------------------------------------------- 协调运动 */

void Arm_MoveJoints(const arm_joints_t *target)
{
    Arm_MoveJointsCoordinated(target, 0.0f);
}

void Arm_MoveJointsCoordinated(const arm_joints_t *target, float speed_dps)
{
    int32_t  steps[ARM_MOTOR_NUM];
    uint32_t mag[ARM_MOTOR_NUM];
    int32_t  err[ARM_MOTOR_NUM];
    uint32_t maxmag = 0U;
    uint32_t half_us;
    uint32_t i;
    uint32_t k;
    float    speed;

    if (target == NULL)
    {
        return;
    }

    for (i = 0U; i < ARM_MOTOR_NUM; i++)
    {
        float delta = target->j[i] - s_cur.j[i];
        float f     = delta * MOTOR_STEPS_PER_DEG * g_stepper[i].sign;

        steps[i] = (int32_t)((f >= 0.0f) ? (f + 0.5f) : (f - 0.5f));
        mag[i]   = (uint32_t)((steps[i] >= 0) ? steps[i] : -steps[i]);
        err[i]   = 0;

        if (mag[i] > maxmag)
        {
            maxmag = mag[i];
        }
    }

    if (maxmag == 0U)
    {
        s_cur = *target;
        return;
    }

    speed = (speed_dps > 0.0f) ? speed_dps : ARM_MOVE_SPEED_DPS;
    half_us = (uint32_t)(500000.0f / (speed * MOTOR_STEPS_PER_DEG));
    if (half_us < 20U)    { half_us = 20U; }
    if (half_us > 20000U) { half_us = 20000U; }

    /* 先定方向，再统一发脉冲 */
    for (i = 0U; i < ARM_MOTOR_NUM; i++)
    {
        if (mag[i] > 0U)
        {
            HAL_GPIO_WritePin(g_stepper[i].dir_port, g_stepper[i].dir_pin,
                              (steps[i] >= 0) ? GPIO_PIN_SET : GPIO_PIN_RESET);
        }
    }
    DelayUs(20U);   /* DIR 建立时间 */

    /* Bresenham：四轴按比例同时走，走最多的轴决定总步数 */
    for (k = 0U; k < maxmag; k++)
    {
        for (i = 0U; i < ARM_MOTOR_NUM; i++)
        {
            if (mag[i] == 0U)
            {
                continue;
            }
            err[i] += (int32_t)mag[i];
            if (err[i] >= (int32_t)maxmag)
            {
                err[i] -= (int32_t)maxmag;
                StepPulse(g_stepper[i].step_port, g_stepper[i].step_pin);
            }
        }
        DelayUs(half_us);
    }

    s_cur = *target;
    HAL_Delay(20U);
}

void Arm_GetJoints(arm_joints_t *q)
{
    if (q != NULL)
    {
        *q = s_cur;
    }
}

/* -------------------------------------------------------------- 抓取流程 */

int Arm_Grasp(float x, float y, float z)
{
    arm_target_t t;
    arm_joints_t q;
    arm_joints_t q_up;
    arm_status_t st;

    t.x              = x;
    t.y              = y;
    t.z              = z;
    t.tool_pitch_deg = -999.0f;   /* 用 arm_config.h 里的默认姿态 */
    t.tool_roll_deg  = 0.0f;

    st = arm_ik_ex(&t, +1, &q);
    if (st != ARM_OK)
    {
        st = arm_ik_ex(&t, -1, &q);     /* 换肘部构型再试 */
    }
    if (st != ARM_OK)
    {
        return (int)st;
    }

    t.z = z + ARM_APPROACH_LIFT_MM;
    if (arm_ik_ex(&t, +1, &q_up) != ARM_OK)
    {
        if (arm_ik_ex(&t, -1, &q_up) != ARM_OK)
        {
            q_up = q;                   /* 上方点够不着就直接下去 */
        }
    }

    Gripper_Open();
    HAL_Delay(150U);

    Arm_MoveJointsCoordinated(&q_up, ARM_MOVE_SPEED_DPS);
    Arm_MoveJointsCoordinated(&q,    ARM_MOVE_SPEED_DPS * 0.5f);
    HAL_Delay(150U);

    Gripper_Close();
    HAL_Delay(400U);                    /* 等夹爪夹稳 */

    Arm_MoveJointsCoordinated(&q_up, ARM_MOVE_SPEED_DPS * 0.7f);
    return 0;
}