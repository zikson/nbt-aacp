// Host test: the car's position from its GPS receiver, wheels and yaw rate (aa_track.h, motion_feed.hpp) on a made-up drive.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
//   gcc -std=gnu99 -c src/carplay/cp_location.c src/carplay/cp_dr.c
//   g++ -Wall -Wextra src/android_auto/test_aa_track_host.cpp cp_location.o cp_dr.o -lm -o test_aa_track && ./test_aa_track
//       (exit 0 = every check passed)
//
// A town drive: straights of 150 to 400 m, bends of 90 degrees, stops. The receiver's messages are made as they come on the
// MOST bus and go through nbt_knob's text. No real position is in here.
#include "aa_track.h"
#include "knob/motion_feed.hpp"
#include <stdlib.h>
#include <string>

static int g_failed, g_checks;
static void check(const char* what, bool ok)
{
    ++g_checks;
    if (!ok) {
        printf("FAIL %s\n", what);
        g_failed = 1;
    }
}

struct Drive {
    aa_track t;
    motion::Feed feed;
    long long now;
    double e, n, h, v, ticks, lat0, lon0;      // the truth: metres, degrees clockwise, m/s
    double pe[6], pn[6], ph[6], pv[6];         // the last half second: the receiver's message is that old
    double ge, gn;                             // how far off it is: this drifts, it does not jump
    bool wheels, reverse, stuck, gps;
    int kind;
    double sum, worst, worstCourse, claimed;
    unsigned outs, seconds, from[4], seed;
    std::string text;
    Drive() : now(100000), e(0), n(0), h(90), v(0), ticks(65000), lat0(48), lon0(11), ge(0), gn(0), wheels(true), reverse(false),
              stuck(false), gps(true), kind(4), seed(7)
    {
        aa_track_init(&t);
        memset(&feed, 0, sizeof(feed));
        for (int i = 0; i < 6; ++i)
            pe[i] = pn[i] = pv[i] = 0, ph[i] = 90;
        clear();
    }
    void clear() { sum = worst = worstCourse = claimed = 0; outs = seconds = 0; memset(from, 0, sizeof(from)); }
    double rnd() { seed = seed * 1103515245u + 12345u; return ((seed >> 16) & 32767) / 32767.0 * 2 - 1; }

    void receiver()
    {
        static uint8_t d[23];
        ge += 0.3 * rnd() - 0.02 * ge;
        gn += 0.3 * rnd() - 0.02 * gn;
        const double la = lat0 + (pn[5] + gn) / AT_M_PER_DEG, lo = lon0 + (pe[5] + ge) / (AT_M_PER_DEG * cos(lat0 * AT_RAD));
        const int32_t a = (int32_t)floor(la * 4294967296.0 / 360 + 0.5), o = (int32_t)floor(fmod(lo + 540, 360) * 4294967296.0 / 360 - 2147483648.0 + 0.5);
        const unsigned s = (unsigned)(pv[5] * 100);
        if (!stuck) {
            for (int i = 0; i < 4; ++i)
                d[i] = (uint8_t)((uint32_t)o >> (24 - 8 * i)), d[4 + i] = (uint8_t)((uint32_t)a >> (24 - 8 * i));
            d[11] = (uint8_t)(s >> 8);
            d[12] = (uint8_t)s;
            d[13] = (uint8_t)(int)floor(fmod(720 - ph[5], 360) * 256 / 360 + 0.5);
        }
        d[8] = (uint8_t)kind;
        d[9] = 9;
        d[10] = 14;
        motion::takeFix(feed, d, 23, now);
    }

    void tick(double want, double rate)   // 100 ms
    {
        now += 100;
        v += want > v ? fmin(0.25, want - v) : fmax(-0.35, want - v);
        const double m = v * 0.1 * (reverse ? -1 : 1), turn = v > 0.5 ? rate * 0.1 : 0;
        e += m * sin((h + turn / 2) * AT_RAD);
        n += m * cos((h + turn / 2) * AT_RAD);
        h += turn;
        ticks += fabs(m) / 0.0213;
        for (int i = 5; i > 0; --i)
            pe[i] = pe[i - 1], pn[i] = pn[i - 1], ph[i] = ph[i - 1], pv[i] = pv[i - 1];
        pe[0] = e, pn[0] = n, ph[0] = reverse ? h + 180 : h, pv[0] = v;
        if (wheels) {
            const unsigned c = (unsigned)fmod(ticks, 65535), y = (unsigned)(32768 + (-turn * 10 + 0.4) * 200);
            const uint8_t w[6] = {(uint8_t)(c >> 8), (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)c, 0, 0}, r[2] = {(uint8_t)(y >> 8), (uint8_t)y};
            const uint8_t dir = reverse ? 2 : 1;
            motion::take(feed, 0xCA2, 1, 2, w, 6, now);
            motion::take(feed, 0x624, 1, 2, r, 2, now);
            motion::take(feed, 0x626, 1, 2, &dir, 1, now);
        }
        if (gps && now % 1000 == 0)
            receiver();
        if (now % 200 == 0) {
            static char b[16384];
            motion::text(feed, b, sizeof(b), now);
            aa_track_records(&t, b);
        }
        if (now % 1000 == 400) {
            at_out o = at_out();
            const at_from f = aa_track_out(&t, now, &o);
            ++seconds;
            ++from[f];
            if (f < AT_GPS)
                return;
            const double de = (fmod(o.lon - lon0 + 540, 360) - 180) * AT_M_PER_DEG * cos(lat0 * AT_RAD) - e;
            const double off = hypot(de, (o.lat - lat0) * AT_M_PER_DEG - n);
            const double c = fabs(fmod(o.course - (reverse ? h + 180 : h) + 72000 + 180, 360) - 180);
            ++outs;
            sum += off;
            worst = fmax(worst, off);
            claimed = o.accuracy;
            if (v > 3)
                worstCourse = fmax(worstCourse, c);
        }
    }
    void run(double m, double speed) { for (double d = 0; d < m; d += v * 0.1) tick(speed, 0); }
    void stand(int s) { for (int i = 0; i < s * 10; ++i) tick(0, 0); }
    void bend(double deg) { for (double d = 0; fabs(d) < fabs(deg); d += v > 0.5 ? (deg > 0 ? 2 : -2) : 0) tick(6, deg > 0 ? 20 : -20); }
    void town(int blocks)
    {
        for (int i = 0; i < blocks; ++i) {
            run(150 + 125 * (rnd() + 1), 10 + 4 * rnd());
            if (i % 3 == 2)
                stand(15);
            bend(rnd() > 0 ? 90 : -90);
        }
    }
};

int main()
{
    {
        Drive d;
        at_out o;
        check("nothing before the first position", aa_track_out(&d.t, d.now, &o) == AT_NEVER);
        d.stand(20);
        check("standing at the start", d.from[AT_GPS] >= 18 && !d.from[AT_LOST] && d.worst < 6);
        d.clear();
        d.town(12);
        check("a town drive: never lost, never far off", d.outs == d.seconds && d.worst < 9 && d.sum / d.outs < 4);
        check("... the heading as well", d.worstCourse < 25);
        check("learned", dr_percent(&d.t.car.dr) == 100);
        d.clear();
        d.stand(400);
        check("a long stop, the same position all the time", d.outs == d.seconds && d.worst < 8);
        d.stuck = true;
        d.stand(30);
        d.clear();
        d.run(8, 1);
        check("creeping while the receiver's position stays", d.outs == d.seconds && d.worst < 12);
        d.run(300, 12);
        check("driving on with a stuck receiver: the wheels", d.from[AT_WHEELS] > 15 && d.worst < 30);
        d.stuck = false;
        d.town(2);
        d.clear();
        d.gps = false;
        d.town(5);
        check("a tunnel of over a kilometre with bends", d.from[AT_WHEELS] + d.from[AT_GPS] == d.seconds && d.from[AT_WHEELS] > 100 && d.worst < 50);
        check("... and it says that it is less sure", d.claimed > 25);
        d.gps = true;
        d.run(40, 10);
        d.clear();
        d.town(2);
        check("the receiver is back", d.from[AT_GPS] == d.seconds && d.worst < 9);
        d.kind = 1;
        d.clear();
        d.town(2);
        check("messages without a fix are no positions", d.from[AT_WHEELS] > 30 && d.worst < 0.04 * d.t.car.dr.since_m);
        d.kind = 4;
        d.town(1);
        d.stand(3);
        d.clear();
        d.reverse = true;
        d.run(40, 2);
        check("reversing", d.outs == d.seconds && d.worst < 9);
        d.reverse = false;
        d.stand(3);
        d.gps = d.wheels = false;
        d.run(200, 12);
        d.clear();
        d.run(100, 12);
        check("neither GPS nor wheels: no position", !d.outs && d.from[AT_LOST] == d.seconds);
    }
    {
        Drive d;
        d.wheels = false;
        d.town(1);
        d.clear();
        d.town(6);
        check("a car without wheels and yaw rate on the bus: the receiver alone", d.from[AT_GPS] == d.seconds && d.worst < 16);
    }
    {
        Drive d;
        d.lat0 = -33.9;
        d.lon0 = 179.995;
        d.town(12);
        check("south, across 180 degrees", d.outs + 1 >= d.seconds && d.worst < 9);
    }
    {
        Drive d;
        d.kind = 0;
        d.town(1);
        check("a receiver that never had a fix", d.from[AT_NEVER] == d.seconds);
        aa_track_records(&d.t, "n 1\nn 5 x\nn 999999999999 910000000 0 0 0 14\nn 999999999999999 0 0 0 0 14\nn");
        check("broken records", !d.t.fixes);
    }
    printf("%d checks, %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    return g_failed;
}
