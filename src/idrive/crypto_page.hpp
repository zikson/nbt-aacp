// SPDX-License-Identifier: GPL-3.0-only
//
// crypto_page.hpp - "Encryption speed test" on iDrive's page Developer Options > Cluster and car tests (79): what a press
// of the button does, and the two grey lines under it. Free text, English only, as Logging's.
//   guard    press(): none while the status says running and is not older than 30 s, one press in 10 s. A press that is
//            not allowed starts nothing. The car's speed does not matter here
//   program  the slot's nbt_cryptotest, started by the plugin; not there: kMissing
//   status   kStatus, nbt_cryptotest: "crypto at=<s> took=<ms> today=<n> table=<n> sse2=<n> aes=<n> state=<word>",
//            <word> running, done, wrong or failed; "" = no file. The four values are cycles per byte times 10. A line
//            that is cut off or damaged reads as no file
// Press times are CLOCK_MONOTONIC ms, at= is the same clock in seconds: a status counts as the press's own when its
// second is not before the press's. Pure, host-tested (test_crypto_page_host.cpp).
#ifndef NBT_CRYPTO_PAGE_HPP
#define NBT_CRYPTO_PAGE_HPP

#include "daynight_page.hpp"

namespace cryptopage {

enum { kLines = 2, kBetweenMs = 10000, kTakenMs = 4000, kSayMs = 5000, kRunningS = 30 };
const char* const kStatus = "/fs/ram3/nbt-aa-cryptotest";
const char* const kProgram = "nbt_cryptotest";
const char* const kLog = "/fs/ram3/nbt-cryptotest.log";   // the program's stdout and stderr

struct Status { long long at, took, today, table, sse2, aes; char state[12]; };
inline bool read(const char* text, Status* s) {
    const char* p = text;
    if (strncmp(p, "crypto ", 7)) return false;
    p += 7;
    if (!daynight::number(&p, "at=", &s->at) || !daynight::number(&p, "took=", &s->took) || !daynight::number(&p, "today=", &s->today) ||
        !daynight::number(&p, "table=", &s->table) || !daynight::number(&p, "sse2=", &s->sse2) || !daynight::number(&p, "aes=", &s->aes) ||
        strncmp(p, "state=", 6)) return false;
    p += 6;
    size_t n = 0;
    for (; *p >= 'a' && *p <= 'z'; ++p) { if (n == sizeof(s->state) - 1) return false; s->state[n++] = *p; }
    s->state[n] = 0;
    return n && *p == '\n';
}
inline bool running(const Status& s, long long now) { return !strcmp(s.state, "running") && now / 1000 - s.at <= kRunningS; }

enum What { kNone, kBusy, kSoon, kStarted, kMissing, kNotStarted };
struct Last {
    int what;             // of the last press
    long long at;         // when it was
    long long started;    // when the program was last started, 0 none
};
// a press of the button; text: kStatus as it is now; true: start the program
inline bool press(Last& l, const char* text, long long now) {
    Status s;
    l.at = now;
    if (read(text, &s) && running(s, now)) { l.what = kBusy; return false; }
    if (l.started && now - l.started < kBetweenMs) { l.what = kSoon; return false; }
    l.what = kStarted;
    l.started = now;
    return true;
}
// the press was allowed and nothing was started (kMissing, kNotStarted): no wait, nothing to wait for
inline void notStarted(Last& l, int why) {
    l.what = why;
    l.started = 0;
}

inline void outcome(const Status& s, long long now, char out[kLines][daynight::kWidth]) {
    const size_t w = daynight::kWidth;
    if (!strcmp(s.state, "running"))
        snprintf(out[0], w, "%s", running(s, now) ? "Running" : "No word from the test program");
    else if (!strcmp(s.state, "done")) {
        char when[32];
        daynight::age(now / 1000 - s.at, when, sizeof(when));
        snprintf(out[0], w, "Now %lld.%lld, table %lld.%lld, SSE2 %lld.%lld", s.today / 10, s.today % 10, s.table / 10, s.table % 10,
                 s.sse2 / 10, s.sse2 % 10);
        snprintf(out[1], w, "cycles per byte, AES alone %lld.%lld, %s", s.aes / 10, s.aes % 10, when);
    } else if (!strcmp(s.state, "wrong")) snprintf(out[0], w, "%s", "A version decrypted wrongly, see crypto-test.log");
    else if (!strcmp(s.state, "failed")) snprintf(out[0], w, "%s", "The test failed, see crypto-test.log");
    else snprintf(out[0], w, "%s", "Status not understood");
}
inline void lines(const char* text, const Last& l, long long now, char out[kLines][daynight::kWidth]) {
    const size_t w = daynight::kWidth;
    const char* say = 0;
    Status s;
    const bool ok = read(text, &s);
    out[0][0] = out[1][0] = 0;
    if (l.what == kMissing) say = "Not in this package";
    else if (l.what == kNotStarted) say = "The test program could not be started";
    else if (l.what == kSoon && now - l.at < kSayMs) say = "Wait 10 s between two tests";
    else if (l.started && (!ok || s.at < l.started / 1000))   // nothing from this start yet
        say = now - l.started < kTakenMs ? "Starting" : !ok && text[0] ? "Status not understood" : "No word from the test program";
    else if (!ok) say = text[0] ? "Status not understood" : "Best parked, without a phone. Takes about 5 s";
    if (say) snprintf(out[0], w, "%s", say);
    else outcome(s, now, out);
}

}   // namespace cryptopage

#endif
