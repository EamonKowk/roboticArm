#include "axis_id.h"
#include <assert.h>
#include <stdio.h>

static AxisEvent send(AxisState *s, const char *cmd, uint32_t now)
{
    AxisEvent last = AX_NONE;
    while (*cmd) {
        AxisEvent e = axis_byte(s, *cmd++, now);
        if (e != AX_NONE) last = e;
    }
    return last;
}

static void jog(AxisState *s, unsigned id, int count, uint32_t t)
{
    char cmd[] = "+1\n";
    int sign = count < 0 ? -1 : 1;
    cmd[0] = sign > 0 ? '+' : '-';
    cmd[1] = (char)('0' + count * sign);
    int old[AXES];
    for (int i = 0; i < AXES; ++i) old[i] = s->pos[i];
    assert(send(s, cmd, t) == AX_MOVE);
    assert(!s->high && s->direction == sign && s->sel == id);
    assert(send(s, "M4\n", t+1) == AX_BUSY);
    assert(send(s, "-1\n", t+2) == AX_BUSY);
    assert(send(s, "FREE\n", t+3) == AX_BUSY);
    unsigned edges = 0;
    AxisEvent done = AX_NONE;
    for (unsigned i = 0; i < 600; ++i) {
        bool high = s->high;
        AxisEvent result = axis_tick(s, t+i);
        if (i < DIR_SETUP_MS) assert(!s->high);
        if (!high && s->high) {
            assert(s->sel == id);
            assert((s->enabled & (1u << (id-1))) != 0);
            assert(i == DIR_SETUP_MS + edges * (HIGH_MS + LOW_MS));
            ++edges;
        }
        if (result == AX_DONE) {
            assert(done == AX_NONE && !s->high && !s->left);
            assert(send(s, "+1\n", t+i+1) == AX_WAIT);
            done = result;
        }
    }
    assert(done == AX_DONE && (int)edges == count * sign);
    for (unsigned i = 0; i < AXES; ++i)
        assert(s->pos[i] == old[i] + (id == i+1 ? count : 0));
}

static void test_cycle(void)
{
    AxisState s = {0};
    const uint32_t base = UINT32_MAX - 1234u;
    assert(send(&s, "?\n", base) == AX_STATUS && !s.enabled && !s.servo_us);
    assert(send(&s, "M1\nRUN4\n", base) == AX_LOCKED && !s.cycling);
    assert(send(&s, "X\n", base) == AX_STOP);
    assert(send(&s, "RUN4\n", base) == AX_PENDING);
    assert(s.pending && !s.cycling && !s.enabled && !s.high && !s.servo_us);
    assert(send(&s, "~", base) == AX_RUN);
    assert(s.armed && s.cycling && !s.sel && !s.high && s.enabled == 15);
    assert(s.left == 200 && s.cycle_dir == 1 && s.servo_us == 1500);
    assert(send(&s, "RUN4\n", base) == AX_BUSY);
    assert(send(&s, "M1\n", base) == AX_BUSY);
    assert(send(&s, "FREE\n", base) == AX_BUSY);
    const int pwm[] = {1500, 1300, 1500, 1700};
    unsigned edges = 0, turns = 0;
    for (uint32_t ms = 0; ms < ARM_SETTLE_MS + 20000u; ++ms) {
        uint32_t now = base + ms;
        if (ms % 75 == 0) assert(send(&s, "~", now) == AX_PONG);
        const bool old_high = s.high;
        const int old_dir = s.cycle_dir;
        AxisEvent event = axis_tick(&s, now);
        assert(s.cycling && s.enabled == 15 && s.servo_us == pwm[(ms/1000)%4]);
        if (s.high && !old_high) {
            assert(ms == ARM_SETTLE_MS + 10u*edges);
            ++edges;
        }
        if (event == AX_TURN) {
            ++turns;
            assert(old_high && !s.high && s.cycle_dir == -old_dir);
            assert(edges == 200u*turns && s.left == 200);
        } else {
            assert(event == AX_NONE && s.cycle_dir == old_dir);
        }
        int expected = (int)(edges % 400);
        if (expected > 200) expected = 400 - expected;
        assert(axis_position(&s, 0) == expected && axis_position(&s, 1) == -expected);
        assert(axis_position(&s, 2) == expected && axis_position(&s, 3) == -expected);
    }
    assert(edges == 2000 && turns == 10 && s.travel == 0);
    uint32_t t = base + ARM_SETTLE_MS + 20000u;
    axis_tick(&s, t);
    assert(s.high && s.travel == 1);
    assert(send(&s, "X\n", t+1) == AX_STOP);
    assert(!s.cycling && !s.high && s.enabled == 15 && s.servo_us == 1500);
    assert(send(&s, "RUN4\n~", t+2) == AX_RUN && s.left == 199);
    axis_tick(&s, t+102);
    assert(s.high && s.travel == 2);
    assert(axis_tick(&s, t+302) == AX_LINK_LOST);
    assert(!s.high && !s.cycling && s.enabled == 15 && s.servo_us == 1500);
    assert(send(&s, "?\n", t+305) == AX_STATUS && !s.cycling);
    assert(send(&s, "X\nFREE\n", t+310) == AX_FREE && !s.enabled && !s.servo_us);

    AxisState stopped = {0};
    assert(send(&stopped, "RUN4\n", 0) == AX_PENDING);
    assert(send(&stopped, "M4\n", 1) == AX_BUSY);
    assert(axis_tick(&stopped, HEARTBEAT_MS - 1) == AX_NONE);
    assert(!stopped.high && !stopped.travel && !stopped.enabled && !stopped.servo_us);
    assert(send(&stopped, "~", HEARTBEAT_MS) == AX_LINK_LOST);
    assert(!stopped.cycling && !stopped.high);
    assert(send(&stopped, "~?\n", 310) == AX_STATUS && !stopped.cycling);
    assert(send(&stopped, "RUN4\n", 320) == AX_PENDING);
    assert(send(&stopped, "X\n~", 330) == AX_STOP && !stopped.pending);
    assert(send(&stopped, "RUN4\n~", 400) == AX_RUN);
    axis_tick(&stopped, 500);
    assert(axis_fault(&stopped) == AX_FAULT && !stopped.high && !stopped.cycling);
    assert(stopped.enabled == 15 && stopped.servo_us == 1500);
}

int main(void)
{
    test_cycle();
    AxisState s = {0};
    assert(axis_tick(&s, 99999) == AX_NONE && !s.high && !s.enabled);
    assert(send(&s, "?\r\n", 0) == AX_STATUS);
    assert(send(&s, "A\n", 1) == AX_LOCKED);
    assert(send(&s, "+1\n", 2) == AX_LOCKED);
    assert(send(&s, "M0\n", 3) == AX_INVALID);
    assert(send(&s, "M5\n", 4) == AX_INVALID);
    assert(send(&s, "M1A\n", 5) == AX_INVALID);
    assert(send(&s, "M2", 6) == AX_NONE);
    assert(send(&s, "\n", 800) == AX_NONE && s.sel == 0);
    for (unsigned id=1; id<=4; ++id) {
        char select[] = "M1\n";
        select[1] = (char)('0' + id);
        uint32_t t = id * 10000u;
        assert(send(&s, select, t) == AX_SELECT);
        assert(s.sel == id && !s.armed && !s.high && !s.left);
        assert(s.enabled == (1u << (id-1))-1);
        assert(send(&s, "+1\n", t+1) == AX_LOCKED);
        assert(send(&s, "A\n", t+2) == AX_ARMED);
        assert(s.enabled == (1u << id)-1 && !s.high);
        assert(send(&s, "+1\n", t+3) == AX_WAIT);
        assert(send(&s, "+0\n", t+4) == AX_INVALID);
        assert(send(&s, "+9\n", t+5) == AX_INVALID);
        assert(send(&s, "-10\n", t+6) == AX_INVALID);
        assert(send(&s, "12345+1\n", t+7) == AX_INVALID && s.left == 0);
        jog(&s, id, 1, t+200);
        jog(&s, id, -1, t+1000);
        jog(&s, id, 8, t+2000);
        jog(&s, id, 8, t+3000);
        assert(send(&s, "+1\n", t+4000) == AX_RANGE);
        jog(&s, id, -8, t+5000);
        jog(&s, id, -8, t+6000);
        assert(s.pos[id-1] == 0);
    }

    assert(send(&s, "-8\n", 47500) == AX_MOVE);
    axis_tick(&s, 47512);
    assert(s.high && s.pos[3] == -1);
    assert(send(&s, "X", 47513) == AX_STOP);
    assert(!s.sel && !s.high && !s.armed && !s.left && s.enabled == 15);
    assert(send(&s, "FREE\n", 47514) == AX_NONE); /* 拒绝 X 后同一行的尾巴 */
    assert(axis_tick(&s, 48000) == AX_NONE && s.pos[3] == -1);
    assert(send(&s, "FREE\n", 48001) == AX_FREE && !s.enabled);
    assert(send(&s, "M1\n", 48010) == AX_SELECT);
    assert(send(&s, "A\n", 48011) == AX_ARMED);
    assert(send(&s, "FREE\n", 48012) == AX_LOCKED && s.enabled == 1);
    assert(send(&s, "?\n", 60000) == AX_STATUS);
    assert(axis_tick(&s, 63011) == AX_IDLE && !s.sel && s.enabled == 1);
    assert(send(&s, "+1\n", 63012) == AX_LOCKED);
    assert(send(&s, "X\n", 64000) == AX_STOP);
    assert(send(&s, "FREE\n", 79000) == AX_LOCKED && s.enabled == 1);
    assert(send(&s, "M2\n", UINT32_MAX-600) == AX_SELECT);
    assert(send(&s, "A\n", UINT32_MAX-500) == AX_ARMED);
    jog(&s, 2, -8, UINT32_MAX-200);
    jog(&s, 2, -8, 800);
    assert(send(&s, "-1\n", 2000) == AX_RANGE);
    assert(send(&s, "+8\n", 2100) == AX_MOVE);
    assert(axis_fault(&s) == AX_FAULT);
    assert(axis_tick(&s, 2400) == AX_NONE && !s.high && !s.left && !s.armed && !s.sel);
    assert(s.enabled == 3 && s.pos[1] == -16);
    puts("PASS: RUN4, PWM sequence, watchdog, 4 independent axes, STEP edges, delays, stop, hold, release, expiry, bounds, fault, wrap.");
    return 0;
}
