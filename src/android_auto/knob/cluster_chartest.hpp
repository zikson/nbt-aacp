// cluster_chartest.hpp - nbt_cluster's character test (mode=chartest in /fs/ram3/nbt-cluster-demo): twelve texts, one after
// the other in the cluster's street field, to see which codings and letters a cluster draws. Each is the bytes of a text
// command after its instance: the coding byte, the text, its end. Here the texts, their timing and the progress file's
// line; the drawing is nbt_cluster.cpp's. Pure, host-tested (test_cluster_chartest_host.cpp).
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include "hex_bytes.hpp"

namespace chartest {

struct Line { char id; const char* hex; };   // each text starts with its id and a space
// codings: 01 8 bit (Latin-1), 00 UTF-16BE, 02 UTF-8, 03 the RDS character table (a guess)
const Line kLines[] = {
    { '1', "01 31 20 41 42 43 20 61 62 63 20 31 32 33 00" },                                  // ABC abc 123
    { '2', "01 32 20 E9 FC F6 DF F1 E8 00" },                                                 // éüößñè
    { '3', "01 33 20 A6 A8 B4 B8 BC BD BE 00" },                                              // ISO 8859-15: Š š Ž ž Œ œ Ÿ
    { '4', "00 00 34 00 20 00 41 00 42 00 43 00 20 00 E9 00 20 00 FC 00 00" },                // ABC é ü
    { '5', "00 00 35 00 20 01 0D 00 20 01 07 00 20 01 61 00 20 01 7E 00 20 01 11 00 00" },    // č ć š ž đ
    { '6', "00 00 36 00 20 01 0C 00 20 01 06 00 20 01 60 00 20 01 7D 00 20 01 10 00 00" },    // Č Ć Š Ž Đ
    { '7', "00 00 37 00 20 01 42 00 20 01 51 00 20 01 59 00 20 01 1B 00 20 01 05 00 20 01 1F 00 20 01 31 00 00" },   // ł ő ř ě ą ğ ı
    { '8', "00 00 38 00 20 04 10 04 11 04 12 00 20 04 30 04 31 04 32 00 20 04 02 04 09 04 0A 04 0B 04 0F 00 00" },   // АБВ абв ЂЉЊЋЏ
    { '9', "00 00 39 00 20 03 B1 00 20 03 B2 00 20 03 B3 00 20 03 A9 00 00" },                // α β γ Ω
    { 'A', "02 41 20 C4 8D 20 C4 87 20 C5 A1 20 C5 BE 20 C4 91 00" },                         // č ć š ž đ
    { 'B', "02 42 20 C3 A9 20 C3 BC 20 C3 B6 00" },                                           // é ü ö
    { 'C', "03 43 20 DB FB DC DD DE 20 CB EB CC CD CE 00" },                                  // čćšžđ ČĆŠŽĐ
};
const unsigned kCount = sizeof(kLines) / sizeof(kLines[0]);
const int kSeconds = 20, kSecondsMin = 5, kSecondsMax = 60;   // how long a line shows
// The field is empty this long before each line: the answer to the emptying text (~230 ms, the same function and
// instance) is in by then and is not taken for the line's
const long long kGapMs = 1000;

inline std::vector<uint8_t> bytes(const Line& l) { std::vector<uint8_t> v; hexb::parse(l.hex, v); return v; }
// the demo file's seconds=: no number: kSeconds
inline int secondsOf(const char* v) {
    char* end;
    const long n = strtol(v, &end, 10);
    return end == v ? kSeconds : n < kSecondsMin ? kSecondsMin : n > kSecondsMax ? kSecondsMax : (int)n;
}

// one pass over the lines
struct Pass {
    enum Act { kNothing, kPrepare, kShow, kEmpty, kEnd };   // to do now: the field made ready, line shown, emptied, all over
    bool on;
    unsigned line;   // the one showing or next, from 0
    int seconds;
    Pass() : on(false), line(0), seconds(kSeconds), phase_(0), at_(0) {}
    void start(int s) { on = true; line = 0; seconds = s; phase_ = 0; }
    void again() { phase_ = 0; }   // the cluster lost everything: made ready again, then this line from its start
    Act step(long long now) {
        if (!on || (phase_ && now < at_)) return kNothing;
        if (phase_ == 0) { phase_ = 1; at_ = now + kGapMs; return kPrepare; }
        if (phase_ == 1) { phase_ = 2; at_ = now + seconds * 1000LL; return kShow; }
        if (++line == kCount) { on = false; return kEnd; }
        phase_ = 1; at_ = now + kGapMs;
        return kEmpty;
    }
private:
    int phase_;   // 0 not begun, 1 the gap before a line, 2 a line shows
    long long at_;
};

// the progress file from the start on, with the line showing or next; else "state=done" / "state=stopped"
inline std::string running(const Pass& p) {
    char b[80];
    snprintf(b, sizeof(b), "state=running line=%u of=%u id=%c seconds=%d\n", p.line + 1, kCount, kLines[p.line].id, p.seconds);
    return b;
}

}  // namespace chartest
