// SPDX-License-Identifier: GPL-3.0-only
//
// chartest_page.hpp - iDrive's page Developer Options > Cluster and car tests (79): the request of "Start cluster
// character test" and the grey line under the button. Free text, English only, as Logging's.
//   request  kRequest: "mode=chartest" and "run=<number>", another number at every press, so nbt_cluster starts again;
//            it takes the place of the web page's demo, which is the same file
//   status   kStatus, nbt_cluster: "state=running line=<1..12> of=12 id=<character> seconds=<N>", "state=done" or
//            "state=stopped"; "" = no file
// Pure, host-tested (test_chartest_page_host.cpp).
#ifndef NBT_CHARTEST_PAGE_HPP
#define NBT_CHARTEST_PAGE_HPP

#include <stdio.h>
#include <string.h>

namespace chartest {

enum { kLines = 12 };
const char* const kRequest = "/fs/ram3/nbt-cluster-demo";
const char* const kStatus = "/fs/ram3/nbt-cluster-chartest";

inline bool ends(char c) { return !c || c == ' ' || c == '\n' || c == '\r'; }

// the value of "key=" in the first line, where a word begins; 0 = none
inline const char* word(const char* text, const char* key) {
    const size_t n = strlen(key);
    for (const char* p = text; *p && *p != '\n'; ++p)
        if ((p == text || p[-1] == ' ') && !strncmp(p, key, n) && p[n] == '=') return p + n + 1;
    return 0;
}
inline bool is(const char* value, const char* v) {
    const size_t n = strlen(v);
    return value && !strncmp(value, v, n) && ends(value[n]);
}
// a value of one or two digits, -1 = something else
inline int small(const char* v) {
    if (!v || v[0] < '0' || v[0] > '9') return -1;
    if (ends(v[1])) return v[0] - '0';
    return v[1] >= '0' && v[1] <= '9' && ends(v[2]) ? (v[0] - '0') * 10 + v[1] - '0' : -1;
}

// the grey line; anything unknown reads as no file
inline void label(const char* status, char* out, size_t size) {
    const char* state = word(status, "state");
    if (is(state, "running")) {
        const int line = small(word(status, "line"));
        const char* id = word(status, "id");
        if (line >= 1 && line <= kLines && small(word(status, "of")) == kLines && id && *id > ' ' && *id < 127 && ends(id[1])) {
            snprintf(out, size, "Line %d of %d on the cluster (%c)", line, (int)kLines, *id);
            return;
        }
    }
    if (is(state, "done")) snprintf(out, size, "%s", "Test finished");
    else if (is(state, "stopped")) snprintf(out, size, "%s", "Test stopped");
    else snprintf(out, size, "Shows %d numbered lines on the cluster, 20 s each", (int)kLines);
}

// the request's text, its length
inline int request(long long run, char* out, size_t size) { return snprintf(out, size, "mode=chartest\nrun=%lld\n", run); }

}   // namespace chartest

#endif
