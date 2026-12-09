/**
  ******************************************************************************
  * @file    arm_robot.h
  * @brief   4 路步进机械臂运动控制 + 夹爪舵机（TIM3_CH1 / PA6）
  ******************************************************************************
  *
  *  上电约定：机械臂必须停在"全零位"（θ1..θ4 = 0，见 arm_config.h 的零位定义），
  *  程序从 0 开始累计步数。没有限位开关，位置是开环的，中途失步不可恢复。
  ******************************************************************************
  */
#ifndef ARM_ROBOT_H
#define ARM_ROBOT_H

#include <stdint.h>
#include "arm_ik.h"

#define ARM_MOTOR_NUM        4U

/* 夹爪舵机脉宽（us）—— 按你的夹爪实测改这两个数 */
#define GRIPPER_OPEN_US      1100U
#define GRIPPER_CLOSE_US     1900U

/* 抓取流程参数 */
#define ARM_APPROACH_LIFT_MM  40.0f   /* 先到目标正上方多少 mm，再垂直下降 */
#define ARM_MOVE_SPEED_DPS    50.0f   /* 联动时的基准角速度（度/秒） */

void Arm_Init(void);            /* 配 GPIO、关掉 TIM3 演示中断、置零当前位姿 */
void Gripper_SetPulse(uint16_t us);
void Gripper_Open(void);
void Gripper_Close(void);

/* 四轴协调运动（同时到目标），阻塞。speed_dps<=0 时用默认速度 */
void Arm_MoveJoints(const arm_joints_t *target);
void Arm_MoveJointsCoordinated(const arm_joints_t *target, float speed_dps);

/* 完整抓取：张开夹爪 -> 上方接近 -> 垂直下降 -> 夹紧 -> 抬起。
 * 返回 0 成功；否则为 arm_status_t 的值（1=目标非法 2=够不着 3=超限位） */
int Arm_Grasp(float x, float y, float z);

void Arm_GetJoints(arm_joints_t *q);   /* 当前关节角（开环累计值） */

#endif /* ARM_ROBOT_H */