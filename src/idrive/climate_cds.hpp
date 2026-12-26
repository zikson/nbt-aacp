// SPDX-License-Identifier: GPL-3.0-only
//
// climate_cds.hpp - "Log the car's climate messages" (climate-log), the plugin's part: the car data (CDS) names of the
// climate, what of their values goes to the package's logs/climate-cds.log, and the guard around asking for them. The
// names were read out of the car's programs, not yet seen on a car; the values are logged as they come, and the page shows
// some of their numbers as they are (climate_page.hpp).
// The guard: a crash of iDrive because of these names would come again at every start while the box is ticked. So kTrying
// is written before the first of them is asked for and removed kGuardMs after the last (the values come later, through a
// queue); found at a start, nothing is asked for until the box was unticked and ticked again. A head unit switched off
// within that time leaves it too: on the safe side.
// Pure, host-tested (test_climate_cds_host.cpp).
#ifndef NBT_CLIMATE_CDS_HPP
#define NBT_CLIMATE_CDS_HPP

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace climate {

// not sensors.temperatureExterior: the trip values have its handler, and iDrive keeps one per name
enum { kNames = 11 };
const char* const kName[kNames] = {
    "climate.seatHeatDriver", "climate.seatHeatPassenger", "climate.driverSettings", "climate.passengerSettings",
    "climate.ACCompressor", "climate.ACMode", "climate.ACSystemTemperatures", "climate.residualHeat",
    "climate.airConditionerCompressor", "controls.defrostRear", "sensors.temperatureInterior" };
const char* const kTrying = "climate-log.trying";       // these two in the package folder
const char* const kCdsLog = "logs/climate-cds.log";

// ---- the guard
enum { kGuardMs = 20000 };
enum State { kStart,     // nothing looked at yet
             kIdle,      // not ticked
             kBlocked,   // the last try did not finish
             kNoFile,    // the guard's file could not be written
             kTry,       // asked for, the guard's file is there
             kRuns };    // kGuardMs later: the file is gone
enum Act { kNothing, kSubscribe, kRemoveFile, kRemoveOld, kSayBlocked };   // kSubscribe: write the file, then ask
struct Guard { int state; long long until; };   // until: when the file goes, 0 while the names are being asked for
// ticked: the box; file: kTrying is there (looked at in kStart only). The names stay asked for until the next start,
// also with the box unticked (their values are left out then), so they are asked for once per start.
inline Act step(Guard& g, bool ticked, bool file, long long now) {
    switch (g.state) {
        case kStart:
            if (ticked && file) { g.state = kBlocked; return kSayBlocked; }
            if (!ticked) { g.state = kIdle; return file ? kRemoveOld : kNothing; }
            break;
        case kIdle:
            if (!ticked) return kNothing;
            break;
        case kBlocked:
        case kNoFile: {
            if (ticked) return kNothing;
            const bool old = g.state == kBlocked;
            g.state = kIdle;
            return old ? kRemoveOld : kNothing;
        }
        case kTry:
            if (!g.until || now < g.until) return kNothing;
            g.state = kRuns;
            return kRemoveFile;
        default:
            return kNothing;
    }
    g.state = kTry;
    g.until = 0;
    return kSubscribe;
}
inline void asked(Guard& g, long long now) { g.until = now + kGuardMs; }   // all of them
inline bool subscribed(const Guard& g) { return g.state == kTry || g.state == kRuns; }

// ---- the values. A line only for a value that is another one than its name's last. kPerName: what one name may take of
// the file in a start, so that one that never stands still (the compressor's power) leaves room for the others; all
// eleven stay under the file's kCap, which also holds over several starts of iDrive (logs is turned over at each start of
// the service). kBuf: written once a second at most, all at once.
enum { kText = 256, kBuf = 4096, kSpare = 128, kPerName = 20 * 1024, kCap = 256 * 1024, kFullAt = kCap - kBuf - kSpare };
struct Feed {
    char last[kNames][kText];
    unsigned took[kNames];     // bytes of the file
    unsigned heard;            // a bit per name that gave a value since the box was ticked
    unsigned values, lost;     // lost: lines that did not fit into buf
    char buf[kBuf + kSpare];   // for the file
    size_t n;
};
inline int names(const Feed& f) { int n = 0; for (int i = 0; i < kNames; ++i) if (f.heard >> i & 1) ++n; return n; }
inline bool add(Feed& f, const char* text) {
    const size_t n = strlen(text);
    if (f.n + n > kBuf) return false;
    memcpy(f.buf + f.n, text, n);
    f.n += n;
    return true;
}
inline void lineOf(Feed& f, int i, long long now) {
    if (f.took[i] >= kPerName) return;
    char b[kText + 100];
    const int n = snprintf(b, sizeof(b), "%lld.%03d CDS %s = '%s'\n", now / 1000, (int)(now % 1000), kName[i], f.last[i]);
    if (!add(f, b)) { ++f.lost; return; }
    f.took[i] += (unsigned)n;
    if (f.took[i] < kPerName) return;
    snprintf(b, sizeof(b), "[climate] %s: enough of it, no more lines\n", kName[i]);
    if (!add(f, b)) ++f.lost;
}
inline void count(Feed& f, int i) {
    if (strstr(f.last[i], "\"error\"")) return;   // iDrive's answer for a name it does not have: logged, no value
    f.heard |= 1u << i;
    ++f.values;
}
// a value; on: the box is ticked (else it is only kept, for begin)
inline void take(Feed& f, int i, const char* text, bool on, long long now) {
    char t[kText];
    size_t n = 0;
    for (; text[n] && n < sizeof(t) - 1; ++n) t[n] = text[n] >= ' ' && text[n] < 127 ? text[n] : '?';
    t[n] = 0;
    const bool same = !strcmp(t, f.last[i]);
    strcpy(f.last[i], t);
    if (!on) return;
    count(f, i);
    if (!same) lineOf(f, i, now);
}
// the box was ticked: the counts from here on, first what is known already (ticked again in the same start)
inline void begin(Feed& f, const char* date, long long now) {
    char b[96];
    f.heard = f.values = 0;
    snprintf(b, sizeof(b), "[climate] car data on, %s, up %lld.%03d\n", date, now / 1000, (int)(now % 1000));
    if (!add(f, b)) ++f.lost;
    for (int i = 0; i < kNames; ++i) if (f.last[i][0]) { count(f, i); lineOf(f, i, now); }
}
// makes buf ready to be written to a file of that size; false: the file is full, nothing to write
inline bool pack(Feed& f, long long size) {
    if (size >= kFullAt) { f.n = 0; f.lost = 0; return false; }
    if (f.lost) { f.n += snprintf(f.buf + f.n, 64, "[climate] %u lines not written: too many at once\n", f.lost); f.lost = 0; }
    if (size + (long long)f.n >= kFullAt) f.n += snprintf(f.buf + f.n, 64, "[climate] log full\n");
    return f.n > 0;
}

}   // namespace climate

#endif
