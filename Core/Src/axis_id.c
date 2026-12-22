#include "axis_id.h"
#include <string.h>

_Static_assert(CYCLE_STEPS > 0 && CYCLE_STEPS <= UINT8_MAX, "cycle counter overflow");
static const uint16_t servo_pattern[] = {1500, 1300, 1500, 1700};

static void cancel(AxisState *s)
{
    /* 停止和超时不撤销保持电流，以免悬臂突然掉落。 */
    s->armed = false;
    s->pending = s->cycling = false;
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
    return s->pending || s->cycling || s->high || s->left != 0;
}

static AxisEvent link_lost(AxisState *s)
{
    /* 有残缺指令才丢弃到下一行。完整超时后允许立即查询。 */
    if (s->len) s->discard = true;
    cancel(s);
    return AX_LINK_LOST;
}

static AxisEvent cycle_start(AxisState *s, uint32_t now)
{
    s->pending = false;
    s->enabled = (1u << AXES) - 1u;
    s->armed = s->cycling = true;
    if (!s->travel) s->cycle_dir = 1;
    if (s->travel == CYCLE_STEPS) s->cycle_dir = -1;
    s->left = s->cycle_dir > 0 ? CYCLE_STEPS - s->travel : s->travel;
    s->action_at = s->edge_at = s->servo_at = now;
    s->rest_ms = ARM_SETTLE_MS;
    s->servo_us = servo_pattern[s->servo_index];
    return AX_RUN;
}

static AxisEvent cycle_tick(AxisState *s, uint32_t now)
{
    if (now - s->action_at >= HEARTBEAT_MS) return link_lost(s);
    if (now - s->servo_at >= SERVO_DWELL_MS) {
        s->servo_at = now;
        s->servo_index = (s->servo_index + 1u) % (sizeof servo_pattern / sizeof *servo_pattern);
        s->servo_us = servo_pattern[s->servo_index];
    }
    /* 四轴共用 STEP 时基，延迟时不补发，换向前保持完整低电平。 */
    if (now - s->edge_at < s->rest_ms) return AX_NONE;
    s->edge_at = now;
    s->rest_ms = CYCLE_HALF_MS;
    s->high = !s->high;
    if (s->high) {
        s->travel += s->cycle_dir;
        --s->left;
    } else if (!s->left) {
        s->cycle_dir = -s->cycle_dir;
        s->left = CYCLE_STEPS;
        return AX_TURN;
    }
    return AX_NONE;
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
    if (s->pending && now - s->action_at >= HEARTBEAT_MS) return link_lost(s);
    if (!s->armed) return AX_NONE;
    if (s->cycling) return cycle_tick(s, now);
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

    if (!strcmp(line, "RUN4")) {
        if (s->sel || s->armed) return AX_LOCKED;
        /* 先确认双向通信。主机收到 PENDING 再回首个心跳，之前不改变任何输出。 */
        s->pending = true;
        s->action_at = now;
        return AX_PENDING;
    }
    if (!strcmp(line, "FREE")) {
        /* 先 X 停止，支撑好全部关节后才可主动释放。 */
        if (!can_release || s->armed || s->sel) return AX_LOCKED;
        s->enabled = 0;
        s->servo_us = 0;
        s->servo_index = 0;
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
    if ((s->pending || s->cycling) && now - s->action_at >= HEARTBEAT_MS) {
        AxisEvent event = link_lost(s);
        if (c != '~') s->discard = (c != '\n' && c != '\r');
        return event;
    }
    if (c == '~' && !s->len && !s->discard) {
        if (s->pending) return cycle_start(s, now);
        if (!s->cycling) return AX_NONE;
        s->action_at = now;
        return AX_PONG;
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
