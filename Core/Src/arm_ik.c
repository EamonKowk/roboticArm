#include "arm_ik.h"
#include "arm_config.h"
#include <math.h>
#define ARM_PI   3.14159265358979f
#define ARM_D2R  (ARM_PI / 180.0f)
#define ARM_R2D  (180.0f / ARM_PI)
/* 把角度规整到 (-180, 180] */
static float norm180(float a)
{
    while (a > 180.0f)   a -= 360.0f;
    while (a <= -180.0f) a += 360.0f;
    return a;
}
/* ------------------------------------------------------------------ */
/* 正解                                                                */
/* ------------------------------------------------------------------ */
void arm_fk(const arm_joints_t *q, float *x, float *y, float *z)
{
    float t1 = q->j[0] * ARM_D2R;
    float t2 = q->j[1] * ARM_D2R;
    float t3 = q->j[2] * ARM_D2R;
    float a2 = t2 + t3;                 /* 小臂方向 */
#if ARM_J4_MODE == 0
    float a3 = a2 + q->j[3] * ARM_D2R;  /* 夹爪方向由第 4 轴决定 */
#else
    float a3 = a2 + ARM_TOOL_MOUNT_DEG * ARM_D2R; /* 夹爪固定在小臂上 */
#endif
    float r = ARM_D_MM
            + ARM_L1_MM * cosf(t2)
            + ARM_L2_MM * cosf(a2)
            + ARM_L3_MM * cosf(a3);
    *x = r * cosf(t1);
    *y = r * sinf(t1);
    *z = ARM_H0_MM
       + ARM_L1_MM * sinf(t2)
       + ARM_L2_MM * sinf(a2)
       + ARM_L3_MM * sinf(a3);
}
/* ------------------------------------------------------------------ */
/* 逆解                                                                */
/* ------------------------------------------------------------------ */
arm_status_t arm_ik_ex(const arm_target_t *t, int elbow_sign, arm_joints_t *q)
{
    if (t == 0 || q == 0) {
        return ARM_ERR_TARGET;
    }
    float r = sqrtf(t->x * t->x + t->y * t->y);
    if (r < 1e-3f) {
        return ARM_ERR_TARGET;          /* 目标在 Z 轴上，θ1 不确定 */
    }
    float L2e = ARM_L2_MM;              /* 等效小臂长度 */
    float alpha = 0.0f;                 /* 等效小臂相对真实小臂的角度 */
    float u, v;                         /* 腕心相对肩关节的 (r, z) 分量 */
#if ARM_J4_MODE == 0
    /* 腕俯仰：先把工具段 L3 从目标点里扣掉，得到"腕心"，再两连杆求解 */
    float phi_deg = (t->tool_pitch_deg < -900.0f) ? ARM_TOOL_PITCH_DEG
                                                  : t->tool_pitch_deg;
    float phi = phi_deg * ARM_D2R;
    u = r - ARM_L3_MM * cosf(phi) - ARM_D_MM;
    v = t->z - ARM_L3_MM * sinf(phi) - ARM_H0_MM;
#else
    /* 腕回转：L2 与 L3 刚性相连，合成一根等效杆 L2e（角度偏移 alpha） */
    float d = ARM_TOOL_MOUNT_DEG * ARM_D2R;
    float ex = ARM_L2_MM + ARM_L3_MM * cosf(d);
    float ey = ARM_L3_MM * sinf(d);
    L2e   = sqrtf(ex * ex + ey * ey);
    alpha = atan2f(ey, ex);
    u = r - ARM_D_MM;
    v = t->z - ARM_H0_MM;
#endif
    if (L2e < 1e-3f) {
        return ARM_ERR_TARGET;
    }
    /* 余弦定理求肘角 */
    float c3 = (u * u + v * v - ARM_L1_MM * ARM_L1_MM - L2e * L2e)
             / (2.0f * ARM_L1_MM * L2e);
    if (c3 > 1.0f || c3 < -1.0f) {
        return ARM_ERR_UNREACHABLE;
    }
    float s3   = sqrtf(1.0f - c3 * c3) * (float)elbow_sign;
    float th3e = atan2f(s3, c3);                                 /* 等效肘角 */
    float th2  = atan2f(v, u) - atan2f(L2e * s3, ARM_L1_MM + L2e * c3);
    float th1  = atan2f(t->y, t->x);
    float th3  = th3e - alpha;                                    /* 真实肘角 */
    float th4;
#if ARM_J4_MODE == 0
    /* 夹爪姿态角 φ = θ2 + θ3 + θ4 */
    float phi_deg2 = (t->tool_pitch_deg < -900.0f) ? ARM_TOOL_PITCH_DEG
                                                   : t->tool_pitch_deg;
    th4 = phi_deg2 * ARM_D2R - th2 - th3e;
#else
    /* 腕回转不参与定位，直接使用给定回转角 */
    th4 = t->tool_roll_deg * ARM_D2R;
#endif
    q->j[0] = norm180(th1 * ARM_R2D);
    q->j[1] = norm180(th2 * ARM_R2D);
    q->j[2] = norm180(th3 * ARM_R2D);
    q->j[3] = norm180(th4 * ARM_R2D);
    return arm_check_limits(q);
}
arm_status_t arm_ik(const arm_target_t *t, arm_joints_t *q)
{
    return arm_ik_ex(t, ARM_ELBOW_SIGN, q);
}
arm_status_t arm_ik_xyz(float x, float y, float z, arm_joints_t *q)
{
    arm_target_t t;
    t.x = x;
    t.y = y;
    t.z = z;
    t.tool_pitch_deg = -900.0f;   /* 用配置默认姿态 */
    t.tool_roll_deg  = 0.0f;
    return arm_ik(&t, q);
}
arm_status_t arm_check_limits(const arm_joints_t *q)
{
    for (int i = 0; i < 4; i++) {
        if (q->j[i] < g_arm_joint_cfg[i].min_deg - 1e-3f ||
            q->j[i] > g_arm_joint_cfg[i].max_deg + 1e-3f) {
            return ARM_ERR_LIMIT;
        }
    }
    return ARM_OK;
}
const char *arm_status_str(arm_status_t s)
{
    switch (s) {
    case ARM_OK:             return "OK";
    case ARM_ERR_TARGET:     return "bad target";
    case ARM_ERR_UNREACHABLE:return "unreachable";
    case ARM_ERR_LIMIT:      return "joint limit";
    default:                 return "unknown";
    }
}