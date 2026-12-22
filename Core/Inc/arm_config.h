#ifndef ARM_CONFIG_H
#define ARM_CONFIG_H
#include <stdint.h>

#define ARM_D_MM              2.78f    /* TODO 肩关节轴线相对底座旋转轴的水平偏移 */
#define ARM_H0_MM           151.58f    /* TODO 肩关节轴线离台面的高度 */
#define ARM_L1_MM           170.0f    /* TODO 肩关节 -> 肘关节 */
#define ARM_L2_MM           115.0f    /* TODO 肘关节 -> 腕关节 */
#define ARM_L3_MM            175.0f    /* TODO 腕关节 -> 夹爪中心(TCP) */



#ifndef ARM_J4_MODE
#define ARM_J4_MODE           0
#endif
/* J4_MODE = 0 时，夹爪期望姿态角 φ（相对水平 +r 轴，逆时针为正）
 *   -90  = 夹爪竖直向下（最常见的抓取姿态）
 *     0  = 夹爪水平向前
 * 调用 IK 时也可以逐次覆盖（tool_pitch_deg 填别的值）。 */
#define ARM_TOOL_PITCH_DEG    0.0f     /* 侧夹：夹爪水平伸入（顶夹才用 -90） */
/* J4_MODE = 1 时，夹爪相对小臂(L2)的固定安装角 δ
 *   -90 表示小臂水平时夹爪正好朝下 */
#define ARM_TOOL_MOUNT_DEG  (-90.0f)
/* ---------------- 3. 肘部构型 ----------------
 * 同一个目标点一般有两组解（肘上 / 肘下）。+1 或 -1。
 * 运行时若某目标解出来超限位，可以把这里取反，或调用 arm_ik_ex() 指定。 */
#define ARM_ELBOW_SIGN        (+1)
/* ---------------- 4. 关节限位 / 舵机标定 ----------------
 * 关节角(度) -> 脉宽(us)：  pulse = us_at_zero + dir * angle * us_per_deg
 *
 * 机械零位定义（必须按这个摆好再量）：
 *   θ1 = 0 ：底座指向 +X
 *   θ2 = 0 ：大臂(L1)水平
 *   θ3 = 0 ：小臂(L2)与大臂共线（伸直）
 *   θ4 = 0 ：夹爪(L3)与小臂共线（J4 为 roll 时是夹爪的机械零位）
 */
typedef struct {
    float min_deg;        /* 关节角下限（度） */
    float max_deg;        /* 关节角上限（度） */
    float us_per_deg;     /* 每 1 度对应的脉宽变化（us/deg） */
    float us_at_zero;     /* 关节角 = 0 度时的脉宽（us） */
    float dir;            /* +1：角度增大脉宽增大；-1：角度增大脉宽减小 */
    float max_speed_dps;  /* 规划用最大角速度（度/秒），保护舵机 */
} arm_joint_cfg_t;
extern const arm_joint_cfg_t g_arm_joint_cfg[4];
/* ---------------- 5. 工作台 / 抓取高度 ---------------- */
#define TABLE_Z_MM            0.0f    /* TODO 台面在基座坐标中的 Z（一般 0 或负数） */
#define GRASP_Z_MM           55.0f    /* TODO 侧夹：物块中心高度（TCP 落在中心） */
#define APPROACH_BACK_MM     40.0f    /* TODO 侧夹前沿半径方向退后多少，再推进去 */
/* ---------------- 6. 相机（眼在手外）参数 ----------------
 * 单应矩阵 H：像素 (u,v) -> 基座平面 (X,Y)，单位 mm
 *   X = (h00*u + h01*v + h02) / (h20*u + h21*v + 1)
 *   Y = (h10*u + h11*v + h12) / (h20*u + h21*v + 1)
 *
 * 下面只是占位值（近似 1:1），**必须**用 4 点标定替换，
 * 或者在运行时调用 hand_eye_solve() 算出 H 再覆盖。
 * 标定步骤见 README 第 5 节。
 */
#define VISION_H00    2.160767f
#define VISION_H01    1.760794f
#define VISION_H02    -2022.961354f
#define VISION_H10    -0.322874f
#define VISION_H11    -0.406625f
#define VISION_H12    963.708267f
#define VISION_H20    -0.000751184f
#define VISION_H21    0.006567959f
/* K230 图像分辨率（像素），用于过滤明显越界的坐标 */
#define VISION_IMG_W  1280
#define VISION_IMG_H  720
#endif /* ARM_CONFIG_H */