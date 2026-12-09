/**
  ******************************************************************************
  * @file    arm_comm.h
  * @brief   相机串口协议：上电发 kai，接收 #颜色 X Y Z$
  ******************************************************************************
  */
#ifndef ARM_COMM_H
#define ARM_COMM_H

void ArmComm_Init(void);   /* main 里调一次：发 kai + 挂上解析 */
void ArmComm_Tick(void);   /* 主循环里反复调：超时重发 kai + 收帧 + 抓取 */

#endif /* ARM_COMM_H */