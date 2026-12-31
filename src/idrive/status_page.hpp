// SPDX-License-Identifier: GPL-3.0-only
//
// status_page.hpp - the grey lines of iDrive's pages Developer Options > Status (90) and Status > Performance (91), and of
// the same two in the web interface. Free text, English only, as Logging's. An empty line is hidden.
//   Status       what our programs say they are doing: NBT_STATUS_DIR/phone, tls, wifi, picture, sound (nbt_status.h). A
//                line counts only while the program that wrote it runs; the encryption's only with the phone's line of the
//                same program. Then the slot in use, and the time since the start (first-picture). Without a phone's line
//                native_service's state says why (/fs/ram3/nbt-aa-state, "" when it is not kept up to date)
//   Performance  NBT_STATUS_DIR/perf, one line of nbt_perf (src/android_auto/perf/perf_calc.h, perf_page): "perf now=<s>
//                at=<s> secs=<s> <key>=<number> ...". Not for kOldS: nbt_perf does not run
// A file that is absent, empty, cut off or damaged reads as none; a number that cannot be is left out.
// status() and perf() are pure; statusLines() and perfLines() read the files for them (host-tested: test_status_page_host.cpp).
#ifndef NBT_STATUS_PAGE_HPP
#define NBT_STATUS_PAGE_HPP

#include <stdarg.h>
#include <time.h>
#include "settings.hpp"
#include "../android_auto/nbt_status.h"

namespace statuspage {

enum { kLines = 7, kWidth = 96, kOldS = 15 };
// NbtAndroidAuto.xml: the pages, their labels, their raDataModels
const unsigned kState = 90, kLine = 5200, kModel = 6120, kPerfState = 91, kPerfLine = 5211, kPerfModel = 6132;
enum { kPhone, kTls, kWifi, kPicture, kSound, kFiles };
const char* const kFile[kFiles] = {"phone", "tls", "wifi", "picture", "sound"};

// "40 s", "12 min", "1 h 20 min"
inline void span(long long s, char* out, size_t size) {
    if (s < 0) s = 0;
    if (s > 999 * 3600LL) s = 999 * 3600LL;
    if (s < 120) snprintf(out, size, "%d s", (int)s);
    else if (s < 7200) snprintf(out, size, "%d min", (int)(s / 60));
    else snprintf(out, size, "%d h %d min", (int)(s / 3600), (int)(s / 60 % 60));
}

// a phone without a line of its own: what native_service's state says
inline const char* waiting(const char* state) {
    const bool carplay = strstr(state, "kind=carplay") != 0, android = strstr(state, "kind=android") != 0;
    if (!strstr(state, "state=")) return "our service does not run";
    if (strstr(state, "state=connecting") || strstr(state, "state=starting_decoder") || strstr(state, "state=running"))
        return carplay ? "CarPlay is starting" : android ? "Android Auto is starting" : "starting";
    if (strstr(state, "state=draining")) return "the connection ends";
    if (strstr(state, "state=replug_required")) return "to be plugged in again";
    if (strstr(state, "state=unsupported_device")) return "not supported";
    if (strstr(state, "state=several_devices")) return "several devices on USB";
    if (strstr(state, "state=usb_not_enabled")) return "on USB, not enabled";
    return "none connected";
}

// alive: whether that process is there. slot: the line of the slot in use. first: first-picture. now: uptime, s
inline void status(const char* state, const char* const file[kFiles], bool (*alive)(long), const char* slot, const char* first,
                   long long now, char out[kLines][kWidth]) {
    char text[kFiles][NBT_STATUS_TEXT], t[16], at[16];
    long pid[kFiles];
    long long since[kFiles];
    for (int i = 0; i < kFiles; ++i)
        if (!nbt_status_parse(file[i], &pid[i], &since[i], text[i]) || !alive(pid[i])) text[i][0] = 0;
    for (int i = 0; i < kLines; ++i) out[i][0] = 0;
    if (text[kPhone][0]) {
        span(now - since[kPhone], t, sizeof(t));
        snprintf(out[0], kWidth, "Phone: %s, for %s", text[kPhone], t);
        if (text[kTls][0] && pid[kTls] == pid[kPhone]) snprintf(out[1], kWidth, "Encryption: %s", text[kTls]);
    } else snprintf(out[0], kWidth, "Phone: %s", waiting(state));
    snprintf(out[2], kWidth, "Wi-Fi: %s", text[kWifi][0] ? text[kWifi] : "not in use");
    snprintf(out[3], kWidth, "Picture: %s", text[kPicture][0] ? text[kPicture] : "none");
    snprintf(out[4], kWidth, "Sound: %s", text[kSound][0] ? text[kSound] : "none");
    snprintf(out[5], kWidth, "%s", slot);
    span(now, t, sizeof(t));
    char* end;
    const long long picture = strtoll(first, &end, 10);
    if (first[0] >= '0' && first[0] <= '9' && *end == '\n' && picture > 0 && picture <= now) {
        span(picture, at, sizeof(at));
        snprintf(out[6], kWidth, "On for %s, first picture after %s", t, at);
    } else snprintf(out[6], kWidth, "On for %s, no picture yet", t);
}

// " key=<number>" of the line, within lo .. hi
inline bool number(const char* line, const char* key, double lo, double hi, double* v) {
    char k[16];
    const int n = snprintf(k, sizeof(k), " %s=", key);
    const char* p = strstr(line, k);
    if (!p || n >= (int)sizeof(k)) return false;
    p += n;
    const bool minus = *p == '-';
    if (minus) ++p;
    int digits = 0;
    double x = 0, unit = 1;
    for (; *p >= '0' && *p <= '9'; ++p, ++digits) x = x * 10 + (*p - '0');
    if (!digits || digits > 12) return false;
    if (*p == '.') for (++p; *p >= '0' && *p <= '9'; ++p) x += (*p - '0') * (unit /= 10);
    if (*p != ' ' && *p != '\n') return false;
    *v = minus ? -x : x;
    return *v >= lo && *v <= hi;
}
// one more part of a line: the first one after its heading, the others after a comma
inline void part(char out[kWidth], const char* heading, const char* format, ...) __attribute__((format(printf, 3, 4)));
inline void part(char out[kWidth], const char* heading, const char* format, ...) {
    size_t n = strlen(out);
    snprintf(out + n, kWidth - n, "%s", n ? ", " : heading);
    n = strlen(out);
    va_list ap;
    va_start(ap, format);
    vsnprintf(out + n, kWidth - n, format, ap);
    va_end(ap);
}

// ticked: the box "Measure performance"
inline void perf(bool ticked, const char* line, long long now, char out[kLines][kWidth]) {
    double v = 0, at = 0, secs = 0;
    char t[16];
    for (int i = 0; i < kLines; ++i) out[i][0] = 0;
    const char* const end = strchr(line, '\n');
    if (!ticked) { snprintf(out[0], kWidth, "%s", "Off: nothing is measured"); return; }
    if (strncmp(line, "perf ", 5) || !end || end[1] || !number(line, "now", 0, 1e9, &v) || now - v > kOldS || v - now > kOldS ||
        !number(line, "at", 0, 1e9, &at) || !number(line, "secs", 0, 600, &secs)) {
        snprintf(out[0], kWidth, "%s", "Waiting for the measuring program");
        return;
    }
    if (secs < 1) { snprintf(out[0], kWidth, "%s", "Drive a minute with the phone's picture"); return; }
    span((long long)(now - at), t, sizeof(t));
    snprintf(out[0], kWidth, now - at < 10 ? "%.0f s with the picture, just now" : "%.0f s with the picture, %s ago", secs, t);
    double idle;
    if (number(line, "all", 0, 100, &v) && number(line, "idle", 0, 100, &idle)) {
        const size_t n = strlen(out[0]);
        snprintf(out[0] + n, kWidth - n, ": all %.0f %%, idle %.0f %%", v, idle);
    }
    const double most = 800;   // % of one CPU thread
    if (number(line, "ours", 0, most, &v)) {
        const char* before = ": ";
        snprintf(out[1], kWidth, "Ours %.0f", v);
        static const char* const key[] = {"session", "decoder", "wifi"};
        static const char* const name[] = {"session", "decoder", "Wi-Fi"};
        for (int i = 0; i < 3; ++i) {
            size_t n = strlen(out[1]);
            if (!number(line, key[i], 0, most, &v)) continue;
            snprintf(out[1] + n, kWidth - n, "%s%s %.0f", before, name[i], v);
            before = ", ";
            n = strlen(out[1]);
            if (!i && number(line, "thread", 0, most, &v)) snprintf(out[1] + n, kWidth - n, " (thread %.0f)", v);
        }
    }
    if (number(line, "map", 0, most, &v)) part(out[2], "BMW: ", "map %.0f", v);
    if (number(line, "nav", 0, most, &v)) part(out[2], "BMW: ", "navigation %.0f", v);
    if (number(line, "idrive", 0, most, &v)) part(out[2], "BMW: ", "iDrive %.0f", v);
    if (number(line, "pics", 0, 999, &v)) part(out[3], "Pictures: ", "%.1f per second", v);
    if (number(line, "slow", 0, 99999, &v)) part(out[3], "Pictures: ", "slowest %.1f ms", v);
    if (number(line, "dry", 0, 1e6, &v)) part(out[4], "Sound: ", "ran empty %.0f time%s", v, v == 1 ? "" : "s");
    if (number(line, "gap", 0, 99999, &v)) part(out[4], "Sound: ", "longest gap %.0f ms", v);
    if (number(line, "lost", 0, 1e7, &v)) part(out[5], "Wi-Fi: ", "%.0f lost", v);
    if (number(line, "dropped", 0, 1e7, &v)) part(out[5], "Wi-Fi: ", "%.0f dropped", v);
    if (number(line, "signal", -200, 0, &v)) part(out[5], "Wi-Fi: ", "signal %.0f dBm", v);
    if (number(line, "free", 0, 99999, &v)) part(out[6], "Memory: ", "%.0f MB free", v);
}

// ---- the files ----

inline long long uptime() { return nbt_status_ms() / 1000; }
inline bool runs(long pid) { return nbt_status_alive(pid) != 0; }
// a small file whole, "" without one; maxAge > 0: nor when it is older (s)
inline void read(const char* path, int maxAge, char* out, size_t size) {
    struct stat st;
    const int fd = settings::openRam(path);
    ssize_t n = -1;
    if (fd >= 0 && (!maxAge || (fstat(fd, &st) == 0 && (long)(time(0) - st.st_mtime) <= maxAge))) n = ::read(fd, out, size - 1);
    if (fd >= 0) close(fd);
    out[n > 0 ? n : 0] = 0;
}
// running: the slot in use or 0
inline void statusLines(char running, char out[kLines][kWidth]) {
    char state[200], file[kFiles][NBT_STATUS_TEXT + 48], first[32], slot[kWidth], path[64];
    const char* files[kFiles];
    read("/fs/ram3/nbt-aa-state", 8, state, sizeof(state));   // native_service touches it every 2 s
    for (int i = 0; i < kFiles; ++i) {
        snprintf(path, sizeof(path), "%s/%s", NBT_STATUS_DIR, kFile[i]);
        read(path, 0, file[i], sizeof(file[i]));
        files[i] = file[i];
    }
    read(NBT_STATUS_FIRST, 0, first, sizeof(first));
    slot[0] = 0;
    if (running) settings::slotLine(running, running, slot, sizeof(slot));
    status(state, files, runs, slot, first, uptime(), out);
}
inline void perfLines(char out[kLines][kWidth]) {
    char line[480];
    read(NBT_STATUS_DIR "/perf", 0, line, sizeof(line));
    perf(settings::flagSet(settings::kFlagMeasure), line, uptime(), out);
}

}   // namespace statuspage

#endif
