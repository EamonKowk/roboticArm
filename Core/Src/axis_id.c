#include "axis_id.h"
#include <string.h>

static void cancel(AxisState *s)
{
    /* 停止和超时不撤销保持电流，以免悬臂突然掉落。 */
    s->armed = false;
    s->sel = 0;
    s->high = false;
    s->left = 0;
    s->release_ok = false;
    s->len = 0;
}

AxisEvent axis_fault(AxisState *s)
{
    cancel(s);
    s->discard = true;
    return AX_FAULT;
}

static bool running(const AxisState *s)
{
    return s->high || s->left != 0;
}

static void expire(AxisState *s, uint32_t now)
{
    if ((s->len || s->discard) && now - s->byte_at >= LINE_MS) {
        s->len = 0;
        s->discard = true; /* 超时行必须等到行尾再恢复，不能把后缀当新指令。 */
    }
    if (s->release_ok && now - s->action_at >= IDLE_MS)
        s->release_ok = false;
}

AxisEvent axis_tick(AxisState *s, uint32_t now)
{
    expire(s, now);
    if (!s->armed) return AX_NONE;
    if (now - s->action_at >= IDLE_MS) {
        cancel(s);
        return AX_IDLE;
    }
    if (!running(s) || now - s->edge_at < s->rest_ms) return AX_NONE;

    /* 每轮最多翻转一次。调度延迟时延长间隔，不追发积压的脉冲。 */
    s->edge_at = now;
    if (!s->high) {
        s->high = true;
        s->rest_ms = HIGH_MS;
        s->pos[s->sel - 1] += s->direction;
        --s->left;
    } else {
        s->high = false;
        s->rest_ms = LOW_MS;
        if (!s->left) {
            s->rest_at = now;
            s->rest_ms = REST_MS;
            return AX_DONE;
        }
    }
    return AX_NONE;
}

static AxisEvent command(AxisState *s, uint32_t now)
{
    const char *line = s->line;
    if (!strcmp(line, "?")) return AX_STATUS;
    if (running(s)) return AX_BUSY;
    const bool can_release = s->release_ok;
    s->release_ok = false;

    if (!strcmp(line, "FREE")) {
        /* 先 X 停止，支撑好全部关节后才可主动释放。 */
        if (!can_release || s->armed || s->sel) return AX_LOCKED;
        s->enabled = 0;
        return AX_FREE;
    }
    if (line[0] == 'M' && line[1] >= '1' && line[1] <= '4' && !line[2]) {
        s->sel = (uint8_t)(line[1] - '0');
        s->armed = false;
        return AX_SELECT;
    }
    if (!strcmp(line, "A")) {
        if (!s->sel) return AX_LOCKED;
        s->enabled |= (uint8_t)(1u << (s->sel - 1));
        s->armed = true;
        s->action_at = s->rest_at = now;
        s->rest_ms = ARM_SETTLE_MS;
        return AX_ARMED;
    }
    if ((line[0] != '+' && line[0] != '-') ||
        line[1] < '1' || line[1] > '0' + MAX_JOG || line[2] != 0)
        return AX_INVALID;
    if (!s->armed || !s->sel) return AX_LOCKED;
    if (now - s->rest_at < s->rest_ms) return AX_WAIT;
    int count = line[1] - '0';
    int sign = line[0] == '+' ? 1 : -1;
    int end = s->pos[s->sel - 1] + sign * count;
    if (end > MAX_OFFSET || end < -MAX_OFFSET) return AX_RANGE;
    s->direction = (int8_t)sign;
    s->left = (uint8_t)count;
    s->action_at = s->edge_at = now;
    s->rest_ms = DIR_SETUP_MS;
    return AX_MOVE;
}

AxisEvent axis_byte(AxisState *s, char c, uint32_t now)
{
    expire(s, now);
    s->byte_at = now;
    if (c == 'x' || c == 'X' || c == ' ') {
        cancel(s);
        s->action_at = now;
        s->discard = true;
        s->release_ok = true;
        return AX_STOP;
    }
    if (s->armed && now - s->action_at >= IDLE_MS) {
        cancel(s);
        s->discard = (c != '\n' && c != '\r');
        return AX_IDLE;
    }
    if (c == '\n' || c == '\r') {
        bool valid = s->len && !s->discard;
        s->line[s->len] = 0;
        s->len = 0;
        s->discard = false;
        return valid ? command(s, now) : AX_NONE;
    }
    if (s->discard) return AX_NONE;
    if (s->len >= sizeof(s->line) - 1 || c < '!' || c > '~') {
        s->len = 0;
        s->discard = true;
        return AX_INVALID;
    }
    s->line[s->len++] = c;
    return AX_NONE;
}
