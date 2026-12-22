#ifndef AXIS_ID_H
#define AXIS_ID_H

#include <stdbool.h>
#include <stdint.h>

/* 识别阶段只记录已发送的 STEP 上升沿，不能据此推断关节绝对位置。 */
enum {
    AXES = 4, MAX_JOG = 8, MAX_OFFSET = 16,
    ARM_SETTLE_MS = 100, DIR_SETUP_MS = 12, HIGH_MS = 10, LOW_MS = 30,
    REST_MS = 250, IDLE_MS = 15000, LINE_MS = 500
};

typedef enum {
    AX_NONE, AX_STATUS, AX_SELECT, AX_ARMED, AX_MOVE, AX_DONE, AX_STOP, AX_FREE,
    AX_IDLE, AX_WAIT, AX_RANGE, AX_LOCKED, AX_BUSY, AX_INVALID, AX_FAULT
} AxisEvent;

typedef struct {
    /* sel 为 1..4，0 表示未选择。enabled 位 0..3 分别对应 M1..M4。 */
    uint8_t sel, enabled, left;
    bool armed, high, release_ok;
    int8_t direction;
    int16_t pos[AXES];
    uint32_t action_at, edge_at, rest_at;
    uint16_t rest_ms;
    char line[5];
    uint8_t len;
    bool discard;
    uint32_t byte_at;
} AxisState;

/* 零初始化即为无选轴、无使能、无脉冲。每次调用后由主循环同步输出。 */
AxisEvent axis_tick(AxisState *s, uint32_t now);
AxisEvent axis_byte(AxisState *s, char c, uint32_t now);
AxisEvent axis_fault(AxisState *s);

#endif
