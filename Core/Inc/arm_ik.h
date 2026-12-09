#ifndef ARM_IK_H
#define ARM_IK_H
/* 4 自由度机械臂正/逆解
 *
 * 关节定义：
 *   j[0] = θ1 底座偏航（绕 +Z）
 *   j[1] = θ2 肩    （相对水平 +r 轴）
 *   j[2] = θ3 肘    （相对大臂延长线，0 = 伸直）
 *   j[3] = θ4 腕    （J4_MODE=0 时为腕俯仰角；=1 时为夹爪回转角）
 *
 * 角度单位：度；长度单位：mm
 */
typedef enum {
    ARM_OK = 0,
    ARM_ERR_TARGET,       /* 目标点非法（例如正好在 Z 轴上，θ1 无法确定） */
    ARM_ERR_UNREACHABLE,  /* 超出工作空间（够不着） */
    ARM_ERR_LIMIT         /* 有解，但超出关节限位 */
} arm_status_t;
typedef struct {
    float j[4];           /* 四个关节角，度 */
} arm_joints_t;
typedef struct {
    float x, y, z;        /* TCP 目标，基座坐标，mm */
    float tool_pitch_deg; /* 仅 J4_MODE=0 使用；填 < -900 表示用配置里的默认值 */
    float tool_roll_deg;  /* 仅 J4_MODE=1 使用：夹爪绕自身轴的回转角（度） */
} arm_target_t;
/* 正解：关节角 -> TCP（mm） */
void arm_fk(const arm_joints_t *q, float *x, float *y, float *z);
/* 逆解（肘部构型用 arm_config.h 的 ARM_ELBOW_SIGN） */
arm_status_t arm_ik(const arm_target_t *t, arm_joints_t *q);
/* 逆解（肘部构型可逐次指定：+1 / -1，方便两个解都试一遍） */
arm_status_t arm_ik_ex(const arm_target_t *t, int elbow_sign, arm_joints_t *q);
/* 便捷接口：夹爪姿态用配置默认值 */
arm_status_t arm_ik_xyz(float x, float y, float z, arm_joints_t *q);
/* 检查四个关节是否都在限位内 */
arm_status_t arm_check_limits(const arm_joints_t *q);
/* 错误码转字符串，方便串口打印日志 */
const char *arm_status_str(arm_status_t s);
#endif /* ARM_IK_H */