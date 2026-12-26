// SPDX-License-Identifier: GPL-3.0-only
//
// climate_page.hpp - the grey lines under "Log the car's climate messages" on iDrive's page Developer Options > Cluster and
// car tests (79). Free text, English only, as Logging's. Two lines of counts and a function's number, three of the car
// data's current values: the numbers as the car gives them, never what one means (not known yet).
//   text   kStatus, nbt_knob while the box is ticked; its first line "climate msgs=<n> functions=<n> other=<n>
//          age_at=<s> last=<hex>"; "" = no file. age_at: the uptime of the last message, last: its function
//   now    the uptime, CLOCK_MONOTONIC as nbt_knob's log stamps
//   state, feed: the plugin's own car data part (climate_cds.hpp), its counts and each name's last value text
//   outside  the value text of sensors.temperatureExterior (the trip values have that name), "" = none yet
// Pure, host-tested (test_climate_page_host.cpp).
#ifndef NBT_CLIMATE_PAGE_HPP
#define NBT_CLIMATE_PAGE_HPP

#include "climate_cds.hpp"
#include "daynight_page.hpp"

namespace climate {

enum { kLines = 5 };
const char* const kStatus = "/fs/ram3/nbt-aa-climate";

inline void busLine(const char* text, long long now, char* out, size_t size) {
    const char* p = text;
    long long msgs, functions, other, at;
    char last[4] = "", when[32];
    const char* const id = "climate ";
    bool ok = !strncmp(p, id, strlen(id));
    if (ok) p += strlen(id);
    ok = ok && daynight::number(&p, "msgs=", &msgs) && daynight::number(&p, "functions=", &functions) &&
         daynight::number(&p, "other=", &other) && daynight::number(&p, "age_at=", &at) && !strncmp(p, "last=", 5);
    if (ok) {
        int n = 0;
        for (p += 5; n < 3 && ((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'F')); ++p) last[n++] = *p;
        last[n] = 0;
        ok = *p == '\n' && n == (msgs ? 3 : 0);
    }
    if (!ok) { snprintf(out, size, "%s", "Climate bus: waiting for the first message"); return; }
    if (!msgs) { snprintf(out, size, "%s", "Climate bus: no message yet"); return; }
    daynight::age(now - at, when, sizeof(when));
    snprintf(out, size, "Climate bus: %lld msg, %lld function%s, last %s, %s", msgs, functions, functions == 1 ? "" : "s", last, when);
}
// ---- the values. A value text is the car's short JSON, at most kText - 1 characters; nothing in it is trusted.
enum { kNum = 8 };   // a number's characters and the end
inline bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
// out: the number after the key "key", its characters as they stand: an integer (optional minus, at most 6), a temperature
// (also one dot and digits, at most 7). "-" for anything else: no such key or more than one, an error answer, a text that
// is not one whole {...} object (cut off, say), a value that is not such a number.
inline void number(const char* text, const char* key, bool temperature, char out[kNum]) {
    out[0] = '-';
    out[1] = 0;
    const size_t keyLen = strlen(key);
    size_t i = 0, at = 0;
    int depth = 0, found = 0;
    if (text[0] != '{') return;
    for (; i < kText && text[i]; ++i) {
        const char c = text[i];
        if (c == '"') {
            const size_t start = ++i;
            for (; i < kText && text[i] && text[i] != '"'; ++i)
                if (text[i] == '\\' && (++i >= kText || !text[i])) return;
            if (i >= kText || !text[i]) return;
            const size_t len = i - start;
            if (len == 5 && !memcmp(text + start, "error", 5)) return;
            if (len != keyLen || memcmp(text + start, key, keyLen)) continue;
            size_t j = i + 1;
            while (j < kText && space(text[j])) ++j;
            if (j < kText && text[j] == ':') { ++found; at = j + 1; }
        }
        else if (c == '{') ++depth;
        else if (c == '}') { if (!--depth) { ++i; break; } }
        else if (c == '[' || c == ']') return;
    }
    while (i < kText && space(text[i])) ++i;
    if (depth || i >= kText || text[i] || found != 1) return;
    // the text ends within kText and no test below passes the end
    const char* p = text + at;
    while (space(*p)) ++p;
    const char* const first = p;
    if (*p == '-') ++p;
    if (*p < '0' || *p > '9') return;
    while (*p >= '0' && *p <= '9') ++p;
    if (temperature && *p == '.') {
        if (*++p < '0' || *p > '9') return;
        while (*p >= '0' && *p <= '9') ++p;
    }
    const size_t n = (size_t)(p - first);
    while (space(*p)) ++p;
    if ((*p != ',' && *p != '}') || n > (temperature ? 7u : 6u)) return;
    memcpy(out, first, n);
    out[n] = 0;
}
// the three lines of values; f.last is indexed as kName
inline void valueLines(const Feed& f, const char* outside, char out[3][daynight::kWidth]) {
    char a[kNum], b[kNum], c[kNum], d[kNum], e[kNum], g[kNum];
    number(f.last[4], "ACCompressor", false, a);
    number(f.last[5], "recirculation", false, b);
    number(f.last[5], "maxCool", false, c);
    number(f.last[5], "defrost", false, d);
    number(f.last[9], "defrostRear", false, e);
    snprintf(out[0], daynight::kWidth, "A/C %s, recirculation %s, max cool %s, defrost %s, rear %s", a, b, c, d, e);
    number(f.last[2], "desiredTemperature", true, a);
    number(f.last[3], "desiredTemperature", true, b);
    number(f.last[2], "automaticBlower", false, c);
    number(f.last[3], "automaticBlower", false, d);
    number(f.last[2], "program", false, e);
    number(f.last[3], "program", false, g);
    snprintf(out[1], daynight::kWidth, "Set %s / %s, blower auto %s / %s, program %s / %s", a, b, c, d, e, g);
    number(f.last[10], "temperatureInterior", true, a);
    number(outside, "temperatureExterior", true, b);
    number(f.last[0], "seatHeatDriver", false, c);
    number(f.last[1], "seatHeatPassenger", false, d);
    snprintf(out[2], daynight::kWidth, "Inside %s, outside %s, seat heat %s / %s", a, b, c, d);
}
// out: the bus, the car data's counts, then the three lines of values while the names are asked for, else the note
inline void lines(const char* text, long long now, int state, const Feed& f, const char* outside, char out[kLines][daynight::kWidth]) {
    busLine(text, now, out[0], daynight::kWidth);
    out[2][0] = out[3][0] = out[4][0] = 0;
    if (state == kBlocked || state == kNoFile) {
        snprintf(out[1], daynight::kWidth, "%s", state == kBlocked ? "Car data: off, the last try did not finish"
                                                                   : "Car data: off, its guard file could not be written");
        snprintf(out[2], daynight::kWidth, "%s", "Untick and tick the box to try again");
    }
    else if (state == kTry || state == kRuns) {
        snprintf(out[1], daynight::kWidth, "Car data: %d of %d names, %u value%s", names(f), (int)kNames, f.values,
                 f.values == 1 ? "" : "s");
        valueLines(f, outside, out + 2);
    }
    else snprintf(out[1], daynight::kWidth, "%s", "Car data: starts in a moment");
}

}   // namespace climate

#endif
