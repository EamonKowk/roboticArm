#include "grip_control.h"
#include <string.h>

void grip_init(Grip *g)
{
    *g = (Grip){.us = GRIP_START_US};
}

Reply grip_tick(Grip *g, uint32_t now)
{
    if (g->enabled && now - g->last_action >= GRIP_IDLE_MS) {
        g->enabled = false;
        g->length = 0;
        return TIMEOUT;
    }
    return SILENT;
}

static Reply command(Grip *g, uint32_t now)
{
    if (!strcmp(g->line, "?")) return STATUS;
    if (!strcmp(g->line, "ARM")) {
        /* 超时或手动停止后沿用上次目标，不自动回中。 */
        g->enabled = true;
        g->last_action = now;
        return STATUS;
    }
    if (g->line[1] != '\0') return BAD_COMMAND;
    if (!g->enabled) return NEED_ARM;
    int delta;
    switch (g->line[0]) {
    case '+': delta = 10; break;
    case '-': delta = -10; break;
    case '>': delta = 2; break;
    case '<': delta = -2; break;
    case 'O': g->open_us = g->us; return MARK_OPEN;
    case 'G': g->grasp_us = g->us; return MARK_GRASP;
    default: return BAD_COMMAND;
    }
    if (now - g->last_action < GRIP_STEP_MS) return TOO_FAST;
    int target = g->us + delta;
    if (target < GRIP_MIN_US || target > GRIP_MAX_US) return LIMIT;
    g->us = (uint16_t)target;
    g->last_action = now;
    return STATUS;
}

Reply grip_input(Grip *g, char c, uint32_t now)
{
    /* X 不等行尾，停掉输出，丢弃这一行剩余字符。 */
    if (c == 'X' || c == 'x') {
        g->enabled = false;
        g->length = 0;
        g->discard = true;
        g->last_byte = now;
        return STOPPED;
    }
    if (now - g->last_byte > 1000u) {
        g->length = 0;
        g->discard = false;
    }
    g->last_byte = now;
    if (c == '\r' || c == '\n') {
        bool reject = g->discard;
        g->discard = false;
        if (reject || !g->length) {
            g->length = 0;
            return SILENT;
        }
        g->line[g->length] = '\0';
        g->length = 0;
        return command(g, now);
    }
    if (g->discard) return SILENT;
    if (g->length >= sizeof(g->line) - 1 || c < ' ' || c > '~') {
        g->discard = true;
        return BAD_COMMAND;
    }
    g->line[g->length++] = c;
    return SILENT;
}
