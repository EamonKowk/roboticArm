/* 在电脑上运行，验证串口解析和行程限制，不连接电机或串口。 */
#include "grip_control.h"
#include <assert.h>
#include <stdio.h>

static Reply send(Grip *g, const char *s, uint32_t ms)
{
    Reply result = SILENT;
    for (; *s; ++s) {
        Reply r = grip_input(g, *s, ms);
        if (r != SILENT) result = r;
    }
    return result;
}

int main(void)
{
    Grip g;
    grip_init(&g);
    assert(!g.enabled && g.us == 1500 && !g.open_us && !g.grasp_us);
    assert(send(&g, "?\r\n", 10) == STATUS && !g.enabled);
    assert(send(&g, "+\r\n", 20) == NEED_ARM && !g.enabled);
    assert(send(&g, "ARM+\r\n", 25) == BAD_COMMAND && !g.enabled);
    send(&g, "AR", 30);
    send(&g, "M\n", 2030);
    assert(!g.enabled);
    assert(send(&g, "ARM\r\n", 3000) == STATUS && g.enabled && g.us == 1500);
    assert(send(&g, "+\n", 3100) == TOO_FAST && g.us == 1500);
    assert(send(&g, "+\n", 3200) == STATUS && g.us == 1510);
    assert(send(&g, "<\r", 3400) == STATUS && g.us == 1508);
    assert(send(&g, "O\r", 3410) == MARK_OPEN && g.open_us == 1508);
    assert(send(&g, ">\n", 3600) == STATUS && g.us == 1510);
    assert(send(&g, "-\r", 3800) == STATUS && g.us == 1500);
    assert(send(&g, "G\n", 3820) == MARK_GRASP && g.grasp_us == 1500);
    assert(send(&g, "+++\n", 4000) == BAD_COMMAND && g.us == 1500);
    assert(send(&g, "X", 4010) == STOPPED && !g.enabled);
    send(&g, "ARM\n", 4020);
    assert(!g.enabled);
    send(&g, "ARM\n", 4200);
    assert(g.enabled && g.us == 1500);
    for (int i = 1; i <= 20; i++) assert(send(&g, "+\n", 4200+200*i) == STATUS);
    assert(send(&g, ">\n", 8400) == LIMIT && g.us == 1700);
    for (int i = 1; i <= 40; i++) assert(send(&g, "-\n", 8400+200*i) == STATUS);
    assert(send(&g, "<\n", 16600) == LIMIT && g.us == 1300);
    assert(send(&g, "?\n", 31000) == STATUS);
    assert(grip_tick(&g, 31399) == SILENT);
    assert(grip_tick(&g, 31400) == TIMEOUT && !g.enabled);
    send(&g, "ARM\n", UINT32_MAX-45u);
    assert(g.enabled && g.us == 1300 && g.open_us == 1508 && g.grasp_us == 1500);
    assert(grip_tick(&g, 15000u) == TIMEOUT && !g.enabled);
    puts("PASS: default OFF, parser, rates, marks, stop, limits, inactivity, tick rollover");
}
