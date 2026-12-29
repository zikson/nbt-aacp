// SPDX-License-Identifier: GPL-3.0-only
//
// load_page.hpp - "CPU load 1 s" and "CPU load 5 s" on iDrive's page Developer Options > Cluster and car tests (79): what a
// press of one of them does, and the two grey lines between them. Free text, English only, as Logging's.
//   guard    press(): starts nothing unless, in this order, the car stands (diag_page.hpp's speed), the gear is P, the parking
//            assistant is known and off, no call is on, no run is on, and the last one is 10 s over. "5 s" only after a
//            "1 s" that ended with "done" since the head unit's start. What is not known counts as not allowed; each refusal
//            has its own text
//   program  the slot's nbt_loadtest, started by the plugin with "1" or "5"; not there: kMissing. It looks at the gear and
//            the parking assistant again itself, all the time it runs: out of P it ends
//   status   kStatus, nbt_loadtest: "load at=<s> want=<s> took=<ms> threads=<n> busy=<percent> state=<word>", <word> running,
//            done, stopped or failed; "" = no file: none ran since the head unit's start. A line that is cut off or damaged is
//            not understood, and then no run is started either
// Press times are CLOCK_MONOTONIC ms, at= is the same clock in seconds: a status counts as the press's own when its second is
// not before the press's. Pure, host-tested (test_load_page_host.cpp).
#ifndef NBT_LOAD_PAGE_HPP
#define NBT_LOAD_PAGE_HPP

#include "daynight_page.hpp"
#include "diag_page.hpp"
#include "pdc_state.hpp"

namespace loadpage {

enum { kLines = 2, kBetweenMs = 10000, kTakenMs = 4000, kSayMs = 5000, kOverS = 2 };   // kOverS: a run's alarm comes 1 s late
enum { kGearPark = 3 };   // driving.gear: gear() below
enum { kPdcOn = 1, kPdcOff = 2, kPdcSide = 100 };   // sensors.PDCStatus; 100 is the plugin's: iDrive's side cameras
const char* const kStatus = "/fs/ram3/nbt-aa-loadtest";
const char* const kProgram = "nbt_loadtest";
const char* const kLog = "/fs/ram3/nbt-loadtest.log";   // the program's stdout and stderr
const char* const kGear = "/fs/ram3/nbt-aa-gear";       // the last driving.gear as it came; nbt_loadtest reads it too

struct Status { long long at, want, took, threads, busy; char state[12]; };
inline bool read(const char* text, Status* s) {
    const char* p = text;
    if (strncmp(p, "load ", 5)) return false;
    p += 5;
    if (!daynight::number(&p, "at=", &s->at) || !daynight::number(&p, "want=", &s->want) || !daynight::number(&p, "took=", &s->took) ||
        !daynight::number(&p, "threads=", &s->threads) || !daynight::number(&p, "busy=", &s->busy) || strncmp(p, "state=", 6)) return false;
    p += 6;
    size_t n = 0;
    for (; *p >= 'a' && *p <= 'z'; ++p) { if (n == sizeof(s->state) - 1) return false; s->state[n++] = *p; }
    s->state[n] = 0;
    return n && *p == '\n' && (s->want == 1 || s->want == 5);
}
inline bool running(const Status& s, long long now) { return !strcmp(s.state, "running") && now / 1000 - s.at <= s.want + kOverS; }

// the car as the plugin knows it
struct Car {
    const char* speed;    // driving.speedActual as it came, "" none yet
    const char* gear;     // kGear's text, "" none
    const char* pdc;      // sensors.PDCStatus' file, "" none
    bool camera;          // iDrive opened a camera display (it can come before the value)
    int call;             // 1 one is on, 0 none, -1 not known
};
// 1 N, 2 R, 3 P, 5 to 14 D; 15 (a manual gearbox) and everything else: not known, -1
inline int gear(const char* text) {
    const int g = strstr(text, "\"gear\":") ? carNumber(text) : -1;
    return (g >= 1 && g <= 3) || (g >= 5 && g < 15) ? g : -1;
}
inline int pdc(const char* text) {   // -1 not known
    const int p = strstr(text, "\"PDCStatus\":") ? carNumber(text) : -1;
    return p == kPdcOn || p == kPdcOff || p == kPdcSide ? p : -1;
}

enum What { kNone, kNoSpeed, kDriving, kNoGear, kNotPark, kNoPdc, kPdc, kNoCall, kCall, kOdd, kBusy, kSoon, kFirst, kStarted, kMissing,
            kNotStarted };
struct Last {
    int what;             // of the last press
    long long at;         // when it was
    long long started;    // when the program was last started, 0 none
    bool one;             // a "1 s" ended with "done" since the head unit's start
};
// why a press starts nothing, 0: it may
inline int refusal(const Last& l, int want, const Car& c, const char* text, long long now) {
    const diagpage::Speed v = diagpage::speed(c.speed);
    if (v != diagpage::kStanding) return v == diagpage::kUnknown ? kNoSpeed : kDriving;
    const int g = gear(c.gear), p = pdc(c.pdc);
    if (g < 0) return kNoGear;
    if (g != kGearPark) return kNotPark;
    if (c.camera || p == kPdcOn || p == kPdcSide) return kPdc;
    if (p != kPdcOff) return kNoPdc;
    if (c.call) return c.call < 0 ? kNoCall : kCall;
    Status s;
    const bool ok = read(text, &s);
    if (!ok && text[0]) return kOdd;
    if (ok && running(s, now)) return kBusy;
    if ((l.started && now - l.started < kBetweenMs) || (ok && now / 1000 - s.at < kBetweenMs / 1000)) return kSoon;
    if (want != 1 && !l.one) return kFirst;
    return 0;
}
// a press of a button; want: 1 or 5; text: kStatus as it is now; true: start the program with it
inline bool press(Last& l, int want, const Car& c, const char* text, long long now) {
    Status s;
    if (read(text, &s) && s.want == 1 && !strcmp(s.state, "done")) l.one = true;   // kept: the next run writes over it
    l.at = now;
    l.what = refusal(l, want, c, text, now);
    if (l.what) return false;
    l.what = kStarted;
    l.started = now;
    return true;
}
// the press was allowed and nothing was started (kMissing, kNotStarted): no wait, nothing to wait for
inline void notStarted(Last& l, int why) {
    l.what = why;
    l.started = 0;
}

inline const char* refused(int what) {
    switch (what) {
        case kNoSpeed: return "Not started: the car's speed is not known";
        case kDriving: return "Only with the car standing";
        case kNoGear: return "Not started: the gear is not known";
        case kNotPark: return "Only in P";
        case kNoPdc: return "Not started: parking assistant on or off is not known";
        case kPdc: return "Not with the parking assistant or a camera on";
        case kNoCall: return "Not started: whether a call is on is not known";
        case kCall: return "Not during a call";
        case kOdd: return "Not started: status not understood";
        case kBusy: return "Not started: one is running";
        case kSoon: return "Wait 10 s between two runs";
        case kFirst: return "First the 1 s run";
        default: return 0;
    }
}
inline void outcome(const Status& s, long long now, char out[kLines][daynight::kWidth]) {
    const size_t w = daynight::kWidth;
    const int want = (int)s.want;
    if (!strcmp(s.state, "running")) {
        if (running(s, now)) snprintf(out[0], w, "CPU load %d s is running", want);
        else snprintf(out[0], w, "%s", "No word from the load program");
        return;
    }
    char when[32];
    daynight::age(now / 1000 - s.at, when, sizeof(when));
    if (!strcmp(s.state, "done")) {
        snprintf(out[0], w, "CPU load %d s: done, %s", want, when);
        if (s.busy) snprintf(out[1], w, "%lld threads, %lld %% busy. Times in load-test.log", s.threads, s.busy);
        else snprintf(out[1], w, "%s", "Times in load-test.log");
    } else if (!strcmp(s.state, "stopped")) {
        snprintf(out[0], w, "CPU load %d s: ended after %lld.%lld s, %s", want, s.took / 1000, s.took / 100 % 10, when);
        snprintf(out[1], w, "%s", "Gear or parking assistant changed, or not known");
    } else if (!strcmp(s.state, "failed")) {
        snprintf(out[0], w, "CPU load %d s: failed, %s", want, when);
        snprintf(out[1], w, "%s", "See load-test.log");
    } else snprintf(out[0], w, "%s", "Status not understood");
}
inline void lines(const char* text, const Last& l, long long now, char out[kLines][daynight::kWidth]) {
    const size_t w = daynight::kWidth;
    const char* say = 0;
    Status s;
    const bool ok = read(text, &s);
    out[0][0] = out[1][0] = 0;
    if (l.what == kMissing) say = "Not in this package";
    else if (l.what == kNotStarted) say = "The load program could not be started";
    else if (refused(l.what) && now - l.at < kSayMs) say = refused(l.what);
    else if (l.started && (!ok || s.at < l.started / 1000))   // nothing from this start yet
        say = now - l.started < kTakenMs ? "Starting" : !ok && text[0] ? "Status not understood" : "No word from the load program";
    else if (!ok) say = text[0] ? "Status not understood" : "Car parked, music on: does it stutter? 1 s first";
    if (say) snprintf(out[0], w, "%s", say);
    else outcome(s, now, out);
}

}   // namespace loadpage

#endif
