/* nbt_carplay host test: the time and the distance to the destination in nav.state (cp_iap2.c route_guidance -> nav_write,
 * with cluster-arrival), for the cluster's on-board computer.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   gcc -std=gnu99 -Wall -Wextra -Isrc/carplay src/carplay/test_iap2_arrival_host.c -o test_arrival
 *   mkdir -p /tmp/nbt-tests && ./test_arrival        (exit 0 = every check passed)
 *
 * 5201's 6 (seconds) and 7 (metres) come in 1 to 8 bytes and are kept at 1000000000 at most; another length is no value.
 * One that a message leaves out stays, dest_at is the moment of the last 6 alone, also when nav.state is only written
 * again; both go when the iPhone guides no more and at the session's end. With the option's flag file nav.state is what
 * it is without it and the three lines after it, while the iPhone guides; without the file not a byte more.
 * What cp_iap2.c needs of the rest and the messages are test_iap2_nav_host.c's.
 */
#define FLAG_ARRIVAL "/tmp/nbt-tests/cluster-arrival"
#define main nav_main
#include "test_iap2_nav_host.c"
#undef main

static void flag(int on)
{
    if (on)
        fclose(fopen(FLAG_ARRIVAL, "w"));
    else
        unlink(FLAG_ARRIVAL);
}

/* the route's first manoeuvre: without one nav.state is not written (a route's end forgets them) */
static void first_turn(void)
{
    memset(&g_man, 0, sizeof(g_man));
    g_rg.seq = g_rg.cur = 0;
    turn(0, 1, -90, NONE);
}

/* parameter id: v in n bytes */
static void number(unsigned id, unsigned long long v, unsigned n)
{
    unsigned char b[9];
    unsigned i;
    for (i = n; i > 0; --i, v >>= 8)
        b[i - 1] = (unsigned char)v;
    add(id, b, n);
}

/* a 5201 at this moment: the state (-1: not in it), 6 and 7 (n bytes, 0: not in it) */
static void dest(long long at, int s, unsigned long long eta, unsigned eta_n, unsigned long long m, unsigned m_n)
{
    g_now = at;
    g_len = 0;
    if (eta_n)
        number(6, eta, eta_n);
    if (m_n)
        number(7, m, m_n);
    if (s >= 0)
        number(1, (unsigned)s, 1);   /* last: the values before it count as well */
    route_guidance(g_msg, g_len);
}

static void expect3(const char* what, const char* eta, const char* m, const char* at)
{
    expect(what, "eta_sec", eta);
    expect(what, "dest_m", m);
    expect(what, "dest_at", at);
}

static void whole(char* out, unsigned size)
{
    FILE* f = fopen(NAV_STATE, "r");
    const size_t n = f ? fread(out, 1, size - 1, f) : 0;
    out[n] = 0;
    if (f)
        fclose(f);
}

static void same(const char* what, const char* got, const char* want)
{
    ++g_checks;
    if (strcmp(got, want)) {
        printf("FAIL %s:\n%s---- want\n%s", what, got, want);
        g_failed = 1;
    }
}

/* one route from its start to its end: nav.state after each message */
static void route(char out[][1024])
{
    char road[124];
    unsigned k = 0;
    memset(road, 'x', sizeof(road) - 1);   /* the longest streets */
    road[sizeof(road) - 1] = 0;
    memset(&g_man, 0, sizeof(g_man));
    g_rg.seq = 0;
    g_road = road;
    turn(0, 29, 90, NONE);
    turn(1, 1, -90, NONE);
    lane(0, 90);
    guide(0, 1, 0);
    whole(out[k++], 1024);
    dest(5000, -1, 1860, 4, 24500, 4);
    whole(out[k++], 1024);
    dest(6000, 6, 0, 0, 24400, 4);
    whole(out[k++], 1024);
    dest(7000, 0, 0, 0, 0, 0);
    whole(out[k++], 1024);
    g_road = "";
}

int main(void)
{
    static const char* const lines[3] = {"eta_sec=-1\ndest_m=-1\ndest_at=0\n", "eta_sec=1860\ndest_m=24500\ndest_at=5000\n",
                                         "eta_sec=1860\ndest_m=24400\ndest_at=5000\n"};
    static char off[4][1024], on[4][1024], want[1100];
    unsigned i;
    char what[80], num[24];

    flag(1);
    first_turn();
    dest(1000, 1, 0, 0, 0, 0);
    expect3("guiding, nothing sent yet", "-1", "-1", "0");
    /* every length, the top byte set too */
    for (i = 1; i <= 8; ++i) {
        const unsigned long long v = i < 4 ? 0x81ULL << 8 * (i - 1) : 0x3b9ac9ffULL;   /* 999999999 */
        dest(2000 + i, -1, v, i, v - 1, i);
        snprintf(what, sizeof(what), "%u bytes", i);
        snprintf(num, sizeof(num), "%llu", v);
        expect(what, "eta_sec", num);
        snprintf(num, sizeof(num), "%llu", v - 1);
        expect(what, "dest_m", num);
        snprintf(num, sizeof(num), "%u", 2000 + i);
        expect(what, "dest_at", num);
    }
    dest(2100, -1, 0, 1, 0, 1);
    expect3("0 is a value (there)", "0", "0", "2100");
    dest(2200, -1, 1000000000, 4, 1000000001, 4);
    expect3("the most, and one more", "1000000000", "1000000000", "2200");
    dest(2300, -1, 0xffffffffULL, 4, 0x8000000000000000ULL, 8);
    expect3("far too much: kept at the most, never negative", "1000000000", "1000000000", "2300");
    /* partial messages */
    dest(3000, -1, 1860, 4, 24500, 4);
    expect3("both", "1860", "24500", "3000");
    dest(4000, -1, 0, 0, 24000, 4);
    expect3("the distance alone: the time and its moment stay", "1860", "24000", "3000");
    dest(5000, -1, 1800, 8, 0, 0);
    expect3("the time alone", "1800", "24000", "5000");
    dest(6000, -1, 7, 9, 7, 9);
    expect3("9 bytes are no value", "1800", "24000", "5000");
    g_now = 6100;
    g_len = 0;
    add(6, g_msg, 0);
    add(7, g_msg, 0);
    route_guidance(g_msg, g_len);
    expect3("no byte is no value", "1800", "24000", "5000");
    g_now = 7000;
    guide(3, 4, 0);
    expect3("a message about the next turn", "1800", "24000", "5000");
    g_now = 12500;
    nav_write();   /* iap2_run, every 5 s */
    expect3("written again as it stands", "1800", "24000", "5000");
    /* the display's unit goes on as nav.state's */
    for (i = 0; i < 5; ++i) {
        static const char* const unit[5] = {"3", "5", "1", "7", "6"};   /* km, mi, m, yd, ft */
        g_len = 0;
        number(12, i, 1);
        route_guidance(g_msg, g_len);
        expect("the unit", "unit", unit[i]);
    }
    /* taken away and put back while the iPhone guides */
    flag(0);
    nav_write();
    expect3("the option off on the way", "", "", "");
    dest(13000, -1, 1700, 4, 23000, 4);
    expect3("the option still off", "", "", "");
    flag(1);
    nav_write();
    expect3("on again: the last values", "1700", "23000", "13000");
    /* the iPhone guides no more: nothing of them in nav.state, and nothing left for the next route */
    for (i = 0; i < 6; ++i) {
        static const int over[6] = {0, 2, 3, 4, 5, 7};
        first_turn();
        dest(14000, 6, 600, 4, 5000, 4);
        expect3("proceed to the route", "600", "5000", "14000");
        snprintf(what, sizeof(what), "state %d", over[i]);
        dest(15000, over[i], 500, 4, 4000, 4);
        expect(what, "status", "0");
        expect3(what, "", "", "");
        first_turn();
        dest(16000, 1, 0, 0, 0, 0);
        snprintf(what, sizeof(what), "guiding again after state %d", over[i]);
        expect3(what, "-1", "-1", "0");
    }
    /* the session's end */
    {
        static const struct iap2_carplay cp;
        int ret = -1;
        const struct iap2_io io = {silent_write, silent_read, &ret};
        first_turn();
        dest(20000, 1, 900, 4, 9000, 4);
        expect3("before the session's end", "900", "9000", "20000");
        iap2_run(&io, &cp, IAP2_WIRED);
        expect3("the session over", "", "", "");
        first_turn();
        dest(30000, 1, 0, 0, 0, 0);
        expect3("the next session, nothing sent yet", "-1", "-1", "0");
    }
    /* the same route without and with the option */
    state(0);
    flag(0);
    route(off);
    flag(1);
    route(on);
    for (i = 0; i < 4; ++i) {
        snprintf(what, sizeof(what), "the option off, message %u: no such line", i);
        ++g_checks;
        if (strstr(off[i], "eta_sec=") || strstr(off[i], "dest_")) {
            printf("FAIL %s\n", what);
            g_failed = 1;
        }
        snprintf(what, sizeof(what), "the option on, message %u: the same and the three lines", i);
        snprintf(want, sizeof(want), "%s%s", off[i], i < 3 ? lines[i] : "");
        same(what, on[i], want);
    }
    flag(0);
    printf("%d checks, %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    return g_failed;
}
