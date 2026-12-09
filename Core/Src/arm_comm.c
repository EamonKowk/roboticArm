/**
  ******************************************************************************
  * @file    arm_comm.c
  * @brief   相机（K230）串口协议 + 抓取调度
  *
  *  上行：上电发 "kai"，之后每 1 s 重发一次，直到收到第一帧有效目标。
  *  下行：#颜色 X Y Z$   —— 整数，X/Y/Z 单位 mm
  *  收到帧后：逆解 -> 四轴联动 -> 夹爪开合 -> 蓝牙回包 DONE / IKERR:xxx
  ******************************************************************************
  */

#include "arm_comm.h"
#include "arm_bt.h"
#include "arm_robot.h"
#include "arm_ik.h"
#include "main.h"
#include <stdio.h>

#define ARMCOMM_KAI_TAIL       "\r\n"   /* 相机只认纯 "kai" 就改成 "" */
#define ARMCOMM_KAI_PERIOD_MS  1000U
#define ARMCOMM_FRAME_MAX      40U
#define ARMCOMM_TARGET_COLOR   0        /* 0 = 任何颜色都抓；填编号则只抓该色 */
#define ARMCOMM_XY_SCALE       1.0f     /* 相机单位是 0.1mm 时改 0.1 */
#define ARMCOMM_Z_OFFSET_MM    0.0f     /* 相机 Z 与基座 Z 的固定偏差 */

static char     s_frame[ARMCOMM_FRAME_MAX];
static uint8_t  s_len;
static uint8_t  s_active;
static uint8_t  s_have_target;
static uint32_t s_last_kai_ms;

static void SendKai(void)
{
    BT_SendStr("kai");
    BT_SendStr(ARMCOMM_KAI_TAIL);
}

void ArmComm_Init(void)
{
    s_len          = 0U;
    s_active       = 0U;
    s_have_target  = 0U;

    SendKai();
    s_last_kai_ms = HAL_GetTick();

    BT_SendLine("READY");
}

static void HandleFrame(void)
{
    int   v[4];
    int   st;
    float x, y, z;

    if (sscanf(s_frame, "%d %d %d %d", &v[0], &v[1], &v[2], &v[3]) != 4)
    {
        BT_SendLine("ERR:FRAME");
        return;
    }

    s_have_target = 1U;        /* 已经握手成功，停止重发 kai */

    if ((ARMCOMM_TARGET_COLOR != 0) && (v[0] != ARMCOMM_TARGET_COLOR))
    {
        return;                /* 不是要的颜色，静默忽略 */
    }

    x = (float)v[1] * ARMCOMM_XY_SCALE;
    y = (float)v[2] * ARMCOMM_XY_SCALE;
    z = (float)v[3] + ARMCOMM_Z_OFFSET_MM;

    BT_SendStr("TARGET c=");
    BT_SendInt(v[0]);
    BT_SendStr(" x=");
    BT_SendInt(v[1]);
    BT_SendStr(" y=");
    BT_SendInt(v[2]);
    BT_SendStr(" z=");
    BT_SendInt(v[3]);
    BT_SendLine("");

    st = Arm_Grasp(x, y, z);

    if (st == 0)
    {
        BT_SendLine("DONE");
    }
    else
    {
        BT_SendStr("IKERR:");
        BT_SendLine(arm_status_str((arm_status_t)st));
    }

    BT_Flush();                /* 丢掉动作期间堆积的旧帧，避免抓着上一个目标 */
}

void ArmComm_Tick(void)
{
    uint8_t b;

    if ((s_have_target == 0U) &&
        ((HAL_GetTick() - s_last_kai_ms) >= ARMCOMM_KAI_PERIOD_MS))
    {
        SendKai();
        s_last_kai_ms = HAL_GetTick();
    }

    while (BT_ReadByte(&b) != 0)
    {
        if (b == (uint8_t)'#')
        {
            s_active = 1U;
            s_len    = 0U;
            continue;
        }
        if (s_active == 0U)
        {
            continue;
        }
        if (b == (uint8_t)'$')
        {
            s_active = 0U;
            s_frame[s_len] = '\0';
            HandleFrame();
            continue;
        }
        if ((b == (uint8_t)'\r') || (b == (uint8_t)'\n'))
        {
            continue;          /* 容忍相机多发的换行 */
        }

        if (s_len < (uint8_t)(ARMCOMM_FRAME_MAX - 1U))
        {
            s_frame[s_len++] = (char)b;
        }
        else
        {
            s_active = 0U;     /* 帧过长：丢弃，等下一个 '#' */
        }
    }
}