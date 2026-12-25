// SPDX-License-Identifier: GPL-3.0-only
//
// daynight_page.hpp - the three grey lines under "Log the car's day / night messages" on iDrive's page Developer Options
// > Cluster and car tests (79). Free text, English only, as Logging's.
//   text  kStatus, nbt_knob while the box is ticked, a line per message: "C31 count=<n> age_at=<s> last=<hex>" (day /
//         night), "222 ..." (the dimmer), "720 ..." (the lights), then "up=<s>"; "" = no file. age_at: the uptime of the
//         last message
//   now   the uptime, CLOCK_MONOTONIC as nbt_knob's log stamps
// A line counts only when it is whole, with its line break: one that is cut off or damaged reads as no file.
// Pure, host-tested (test_daynight_page_host.cpp).
#ifndef NBT_DAYNIGHT_PAGE_HPP
#define NBT_DAYNIGHT_PAGE_HPP

#include <stdio.h>
#include <string.h>

namespace daynight {

enum { kLines = 3, kWidth = 96, kHex = 16 };   // kHex: 8 bytes, more are not shown
const char* const kStatus = "/fs/ram3/nbt-aa-daynight";

struct Row { long long count, at; char last[kHex + 1]; };

// "key=<at most 10 digits> " at *p, *p after it
inline bool number(const char** p, const char* key, long long* v) {
    const size_t n = strlen(key);
    if (strncmp(*p, key, n)) return false;
    const char* s = *p + n;
    int digits = 0;
    for (*v = 0; *s >= '0' && *s <= '9'; ++s, ++digits) {
        if (digits == 10) return false;
        *v = *v * 10 + (*s - '0');
    }
    if (!digits || *s != ' ') return false;
    *p = s + 1;
    return true;
}
// the line that begins with id ("C31 "); false = none, or not as expected
inline bool row(const char* text, const char* id, Row* r) {
    const char* p = text;
    while (p && strncmp(p, id, strlen(id))) { p = strchr(p, '\n'); if (p) ++p; }
    if (!p) return false;
    p += strlen(id);
    if (!number(&p, "count=", &r->count) || !number(&p, "age_at=", &r->at) || strncmp(p, "last=", 5)) return false;
    p += 5;
    size_t n = 0;
    for (; (*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f'); ++p, ++n)
        if (n < kHex) r->last[n] = *p;
    r->last[n < kHex ? n : (size_t)kHex] = 0;
    return *p == '\n' && n % 2 == 0;
}
inline void age(long long s, char* out, size_t size) {
    if (s <= 0) snprintf(out, size, "%s", "just now");   // also a time still to come
    else if (s < 60) snprintf(out, size, "%d s ago", (int)s);
    else if (s < 3600) snprintf(out, size, "%d min ago", (int)(s / 60));
    else snprintf(out, size, "%lld h ago", s / 3600);
}
inline void lines(const char* text, long long now, char out[kLines][kWidth]) {
    static const char* const ids[kLines] = {"C31 ", "222 ", "720 "};
    static const char* const names[kLines] = {"Day / night", "Dimmer", "Lights"};
    for (int i = 0; i < kLines; ++i) {
        Row r;
        if (!row(text, ids[i], &r)) { snprintf(out[i], kWidth, "%s", "waiting for the first message"); continue; }
        if (r.count == 0) { snprintf(out[i], kWidth, "%s: no message yet", names[i]); continue; }
        char what[kHex + 4], when[32];
        if (!r.last[0]) snprintf(what, sizeof(what), "%s", "empty");   // a message without data
        else if (i == 0 && !strncmp(r.last, "01", 2)) snprintf(what, sizeof(what), "%s", "day");
        else if (i == 0 && !strncmp(r.last, "02", 2)) snprintf(what, sizeof(what), "%s", "night");
        else if (i == 0 && !strncmp(r.last, "00", 2)) snprintf(what, sizeof(what), "%s", "no change");
        else snprintf(what, sizeof(what), "0x%.*s", i == 0 ? 2 : (int)kHex, r.last);
        age(now - r.at, when, sizeof(when));
        snprintf(out[i], kWidth, "%s: %s, %lld msg, %s", names[i], what, r.count, when);
    }
}

}   // namespace daynight

#endif
