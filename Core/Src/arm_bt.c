/**
  ******************************************************************************
  * @file    arm_bt.c
  * @brief   HC-05 蓝牙模块收发驱动（USART3: PD8=TX, PD9=RX, 9600 8N1）
  *
  *  接收：单字节中断 + 256 字节环形缓冲，主循环用 BT_ReadLine() 取整行，不阻塞。
  *  发送：HAL_UART_Transmit() 阻塞式，9600 下每字节约 1 ms，短报文可接受。
  *
  *  说明：USART3_IRQHandler 和 NVIC 使能都放在本文件里，所以不必回 CubeMX
  *        勾 USART3 global interrupt。若以后在 CubeMX 里勾了，请删掉本文件的
  *        USART3_IRQHandler() 以及 BT_Init() 里的两行 HAL_NVIC_*，否则重复定义。
  ******************************************************************************
  */

#include "arm_bt.h"
#include <string.h>
#include "main.h"

extern UART_HandleTypeDef huart3;

#define BT_BUF_SIZE    256U
#define BT_BUF_MASK    (BT_BUF_SIZE - 1U)
#define BT_NVIC_PRIO   3U          /* 低于 TIM3 的 2，避免打断舵机时序 */

static uint8_t  s_buf[BT_BUF_SIZE];
static volatile uint16_t s_head;   /* 只由中断写 */
static volatile uint16_t s_tail;   /* 只由主循环写 */
static volatile uint32_t s_dropped;
static uint8_t  s_rx_byte;

/* ---------------------------------------------------------------- 内部实现 */

static void BT_StartRx(void)
{
  (void)HAL_UART_Receive_IT(&huart3, &s_rx_byte, 1U);
}

static void BT_Push(uint8_t byte)
{
  uint16_t next = (uint16_t)((s_head + 1U) & BT_BUF_MASK);

  if (next == s_tail)          /* 缓冲满：丢掉新字节，只累加计数 */
  {
    ++s_dropped;
    return;
  }
  s_buf[s_head] = byte;
  s_head = next;
}

/* ------------------------------------------------------------------ 初始化 */

void BT_Init(void)
{
  s_head    = 0U;
  s_tail    = 0U;
  s_dropped = 0U;

  HAL_NVIC_SetPriority(USART3_IRQn, BT_NVIC_PRIO, 0U);
  HAL_NVIC_EnableIRQ(USART3_IRQn);

  __HAL_UART_CLEAR_OREFLAG(&huart3);   /* 清掉上电时残留的溢出标志 */
  BT_StartRx();
}

/* -------------------------------------------------------------------- 发送 */

void BT_Send(const void *data, uint16_t len)
{
  if ((data == NULL) || (len == 0U))
  {
    return;
  }
  (void)HAL_UART_Transmit(&huart3, (const uint8_t *)data, len, 1000U);
}

void BT_SendStr(const char *s)
{
  if (s == NULL)
  {
    return;
  }
  BT_Send(s, (uint16_t)strlen(s));
}

void BT_SendLine(const char *s)
{
  BT_SendStr(s);
  BT_SendStr("\r\n");
}

void BT_SendInt(int32_t value)
{
  char     tmp[12];
  uint32_t i = 0U;
  uint32_t v;

  if (value < 0)
  {
    BT_SendStr("-");
    v = (uint32_t)(-(int64_t)value);
  }
  else
  {
    v = (uint32_t)value;
  }

  do
  {
    tmp[i++] = (char)('0' + (v % 10U));
    v /= 10U;
  } while ((v != 0U) && (i < (uint32_t)sizeof(tmp)));

  while (i > 0U)
  {
    BT_Send(&tmp[--i], 1U);
  }
}

/* -------------------------------------------------------------------- 接收 */

int BT_Available(void)
{
  return (int)((uint16_t)(s_head - s_tail) & BT_BUF_MASK);
}

int BT_ReadByte(uint8_t *byte)
{
  if ((byte == NULL) || (s_tail == s_head))
  {
    return 0;
  }
  *byte = s_buf[s_tail];
  s_tail = (uint16_t)((s_tail + 1U) & BT_BUF_MASK);
  return 1;
}

int16_t BT_ReadLine(char *buf, uint16_t size)
{
  static uint16_t len;
  static uint8_t  overflow;
  uint8_t byte;

  if ((buf == NULL) || (size < 2U))
  {
    return BT_ERR_TOOLONG;
  }

  while (BT_ReadByte(&byte) != 0)
  {
    if ((byte == '\r') || (byte == '\n'))
    {
      if (overflow != 0U)            /* 超长行整行丢弃 */
      {
        overflow = 0U;
        len      = 0U;
        return BT_ERR_TOOLONG;
      }
      if (len == 0U)                 /* 跳过 CRLF 里的空行 */
      {
        continue;
      }
      buf[len] = '\0';
      {
        int16_t n = (int16_t)len;
        len = 0U;
        return n;
      }
    }

    if (len < (uint16_t)(size - 1U))
    {
      buf[len++] = (char)byte;
    }
    else
    {
      overflow = 1U;
    }
  }

  return BT_ERR_NOLINE;
}

void BT_Flush(void)
{
  s_tail = s_head;
}

uint32_t BT_Dropped(void)
{
  return s_dropped;
}

/* ------------------------------------------------------------- HAL 回调接管 */

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART3)
  {
    BT_Push(s_rx_byte);
    BT_StartRx();
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART3)
  {
    __HAL_UART_CLEAR_OREFLAG(huart);   /* 溢出/帧错误后必须重新挂接收 */
    BT_StartRx();
  }
}

void USART3_IRQHandler(void)
{
  HAL_UART_IRQHandler(&huart3);
}