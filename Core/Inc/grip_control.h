#ifndef GRIP_CONTROL_H
#define GRIP_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

/* 仅沿用旧程序的电气试验窗口，不能据此判定齿轮行程。 */
enum {
    GRIP_MIN_US = 1300,
    GRIP_START_US = 1500,
    GRIP_MAX_US = 1700,
    GRIP_IDLE_MS = 15000,
    GRIP_STEP_MS = 200
};

typedef struct {
    uint16_t us, open_us, grasp_us;
    bool enabled;
    uint32_t last_action, last_byte;
    char line[4];
    unsigned length;
    bool discard;
} Grip;

typedef enum {
    SILENT, STATUS, STOPPED, TIMEOUT, LIMIT, TOO_FAST,
    NEED_ARM, BAD_COMMAND, MARK_OPEN, MARK_GRASP, RX_FAULT
} Reply;

void grip_init(Grip *g);
Reply grip_tick(Grip *g, uint32_t now);
Reply grip_input(Grip *g, char c, uint32_t now);

#endif
