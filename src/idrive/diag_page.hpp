// SPDX-License-Identifier: GPL-3.0-only
//
// diag_page.hpp - "Diagnostic read test" on iDrive's page Developer Options > Cluster and car tests (79): what a press of
// the button does, and the two grey lines under it. Free text, English only, as Logging's.
//   guard    press(): the car's speed (the CDS value of driving.speedActual as it came) must be known and 0; one press in
//            10 s. The engine is not looked at. A press that is not allowed writes nothing
//   request  kRequest: "press=<ms>", the time of the press and nothing else: what is read, and from which unit, is fixed in
//            nbt_knob (src/android_auto/knob/diag_read.hpp), which takes the file away and sends once
//   status   kStatus, nbt_knob: "diag press=<ms> ignored=<ms> code=<n> took=<ms> len=<n> age_at=<s> state=<word>
//            answer=<hex>"; "" = no file
// Times are CLOCK_MONOTONIC ms, as nbt_knob's. Pure, host-tested (test_diag_page_host.cpp).
#ifndef NBT_DIAG_PAGE_HPP
#define NBT_DIAG_PAGE_HPP

#include "daynight_page.hpp"
#include <stdlib.h>

namespace diagpage {

enum { kLines = 2, kBetweenMs = 10000, kTakenMs = 4000, kSayMs = 5000, kBytes = 14 };   // kBytes: more are not shown
const char* const kRequest = "/fs/ram3/nbt-aa-diagread-press";
const char* const kStatus = "/fs/ram3/nbt-aa-diagread";

enum Speed { kUnknown, kMoving, kStanding };
// text: "" while none has come, {"speedActual":0}, or iDrive's {"error":400}. Only the number 0 is standing
inline Speed speed(const char* text) {
    const char* const key = "\"speedActual\":";
    const char* p = strstr(text, key);
    if (!p) return kUnknown;
    p += strlen(key);
    while (*p == ' ') ++p;
    if (*p != '-' && (*p < '0' || *p > '9')) return kUnknown;
    char* e;
    const double v = strtod(p, &e);
    while (*e == ' ') ++e;
    if (*e != ',' && *e != '}') return kUnknown;
    return v == 0 ? kStanding : kMoving;
}

enum What { kNone, kNoSpeed, kDriving, kSoon, kWritten, kNotWritten };
struct Last {
    int what;             // of the last press
    long long at;         // when it was
    long long written;    // the last request's number, 0 none
};
// a press of the button; true: write request(now) to kRequest
inline bool press(Last& l, const char* speedText, long long now) {
    const Speed s = speed(speedText);
    l.at = now;
    if (s != kStanding) { l.what = s == kUnknown ? kNoSpeed : kDriving; return false; }
    if (l.written && now - l.written < kBetweenMs) { l.what = kSoon; return false; }
    l.what = kWritten;
    l.written = now;
    return true;
}
inline int request(long long now, char* out, size_t size) { return snprintf(out, size, "press=%lld\n", now); }

struct Status { long long press, ignored, code, took, len, at; char state[20]; char hex[kBytes * 2 + 1]; };
inline bool read(const char* text, Status* s) {
    const char* p = text;
    if (strncmp(p, "diag ", 5)) return false;
    p += 5;
    if (!daynight::number(&p, "press=", &s->press) || !daynight::number(&p, "ignored=", &s->ignored) || !daynight::number(&p, "code=", &s->code) ||
        !daynight::number(&p, "took=", &s->took) || !daynight::number(&p, "len=", &s->len) || !daynight::number(&p, "age_at=", &s->at) ||
        strncmp(p, "state=", 6)) return false;
    p += 6;
    size_t n = 0;
    for (; (*p >= 'a' && *p <= 'z') || *p == '-'; ++p) { if (n == sizeof(s->state) - 1) return false; s->state[n++] = *p; }
    s->state[n] = 0;
    if (strncmp(p, " answer=", 8)) return false;
    p += 8;
    for (n = 0; (*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'); ++p, ++n) if (n < kBytes * 2) s->hex[n] = *p;
    s->hex[n < kBytes * 2 ? n : (size_t)(kBytes * 2)] = 0;
    return *p == '\n' && n % 2 == 0;
}
inline void bytes(const Status& s, char* out, size_t size) {   // "62 F1 50 01 02 03", " .. 40 bytes" when some are left out
    size_t n = 0;
    for (size_t i = 0; s.hex[i] && n + 3 < size; ++i) {
        if (i && i % 2 == 0) out[n++] = ' ';
        out[n++] = s.hex[i] >= 'a' ? (char)(s.hex[i] - 'a' + 'A') : s.hex[i];
    }
    out[n] = 0;
    if (s.len > kBytes) snprintf(out + n, size - n, " .. %lld bytes", s.len);
}
inline void outcome(const Status& s, long long now, char out[kLines][daynight::kWidth]) {
    const size_t w = daynight::kWidth;
    char what[56], when[32];
    if (!strcmp(s.state, "waiting")) { snprintf(out[0], w, "%s", "Sent, waiting for the answer"); return; }
    if (!strcmp(s.state, "pending")) { snprintf(out[0], w, "%s", "The unit is not ready yet, waiting"); return; }
    if (!strcmp(s.state, "answer")) snprintf(what, sizeof(what), "Answer after %lld ms", s.took);
    else if (!strcmp(s.state, "refused")) snprintf(what, sizeof(what), "The gateway refused it, code %02X", (unsigned)s.code & 0xFF);
    else if (!strcmp(s.state, "negative")) snprintf(what, sizeof(what), "The engine unit refused it, code %02X", (unsigned)s.code & 0xFF);
    else if (!strcmp(s.state, "malformed")) snprintf(what, sizeof(what), "%s", "Answer not understood");
    else if (!strcmp(s.state, "bus-error")) snprintf(what, sizeof(what), "%s", "Error from the gateway's MOST function");
    else if (!strcmp(s.state, "no-answer")) snprintf(what, sizeof(what), "%s", "Sent, no answer within 2 s");
    else if (!strcmp(s.state, "pending-no-answer")) snprintf(what, sizeof(what), "%s", "Not ready, then no answer within 5 s");
    else if (!strcmp(s.state, "no-route")) snprintf(what, sizeof(what), "%s", "Not sent: no route to the gateway");
    else if (!strcmp(s.state, "send-failed")) snprintf(what, sizeof(what), "%s", "Not sent: the send failed");
    else { snprintf(out[0], w, "%s", "Status not understood"); return; }
    daynight::age(now / 1000 - s.at, when, sizeof(when));
    snprintf(out[0], w, "%s, %s", what, when);
    bytes(s, out[1], w);
}
inline void lines(const char* text, const Last& l, long long now, char out[kLines][daynight::kWidth]) {
    const size_t w = daynight::kWidth;
    const char* say = 0;
    Status s;
    const bool ok = read(text, &s);
    out[0][0] = out[1][0] = 0;
    if (l.what == kNoSpeed) say = "Not sent: the car's speed is not known";
    else if (l.what == kDriving) say = "Not sent: the car is moving";
    else if (l.what == kNotWritten) say = "Not sent: the request could not be written";
    else if (l.what == kSoon && now - l.at < kSayMs) say = "Not sent: wait 10 s between two tests";
    else if (l.written && ok && s.ignored == l.written && s.press != l.written) say = "Not sent: wait 10 s between two tests";
    else if (l.written && (!ok || s.press != l.written))
        say = now - l.written < kTakenMs ? "Waiting for nbt_knob" : "No word from nbt_knob, see knob.log";
    else if (!ok) say = "Stand still first. Reads once, changes nothing";
    if (say) snprintf(out[0], w, "%s", say);
    else outcome(s, now, out);
}

}   // namespace diagpage

#endif
