/**
  ******************************************************************************
  * @file    arm_bt.h
  * @brief   HC-05 蓝牙模块收发接口（USART3: PD8=TX, PD9=RX, 9600 8N1）
  ******************************************************************************
  */
#ifndef ARM_BT_H
#define ARM_BT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* 返回值约定 */
#define BT_ERR_NOLINE   (-1)   /* 还没有收到完整的一行 */
#define BT_ERR_TOOLONG  (-2)   /* 这一行超过 buf 容量，已整行丢弃 */

void     BT_Init(void);                             /* main 里调一次：开中断并挂上接收 */
void     BT_Send(const void *data, uint16_t len);   /* 阻塞发送原始数据 */
void     BT_SendStr(const char *s);                 /* 阻塞发送字符串 */
void     BT_SendLine(const char *s);                /* 阻塞发送字符串 + CRLF */
void     BT_SendInt(int32_t value);                 /* 阻塞发送十进制整数 */

int      BT_Available(void);                        /* 缓冲里还有多少字节可读 */
int      BT_ReadByte(uint8_t *byte);                /* 读 1 字节：1=成功 0=没有 */
int16_t  BT_ReadLine(char *buf, uint16_t size);     /* 读一行：>=0 长度 / BT_ERR_* */
void     BT_Flush(void);                            /* 清空接收缓冲 */
uint32_t BT_Dropped(void);                          /* 缓冲满而丢弃的字节数 */

#ifdef __cplusplus
}
#endif

#endif /* ARM_BT_H */