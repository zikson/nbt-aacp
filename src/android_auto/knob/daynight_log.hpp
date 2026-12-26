// daynight_log.hpp - what the car says about day and night on the MOST bus, for nbt_knob's log of it (the package's file
// daynight-log; only listened to, nothing is sent). FBlock 05 instance 00, op Status: C31 day / night change-over (1 byte:
// 1 day, 2 night, 0 no change), 222 dimmer (1 byte), 720 light status (several bytes). Read out of the car's programs,
// not yet seen on a car. A message comes once per receiver: the same payload again within kSameMs is counted, not logged.
// Times are CLOCK_MONOTONIC ms, as knob.log's. Pure, host-tested (test_daynight_log_host.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>

namespace daynight {

enum { kIds = 3, kKeep = 16, kQueue = 64, kSameMs = 2000 };
const uint16_t kFkt[kIds] = { 0xC31, 0x222, 0x720 };

struct Event { long long ms; uint16_t src, dst, fkt; uint8_t op; size_t len; uint8_t d[kKeep]; };   // len: the message's own
struct Log {
    Event last[kIds];
    unsigned count[kIds];
    Event q[kQueue];   // for the log file, till the main loop takes them
    int qn;
    unsigned lost;     // did not fit into q
    bool changed;      // since the status was last written
};
inline void clear(Log& l) { memset(&l, 0, sizeof(l)); l.changed = true; }

inline int indexOf(uint16_t fkt) {
    for (int i = 0; i < kIds; ++i) if (kFkt[i] == fkt) return i;
    return -1;
}
inline void take(Log& l, uint16_t fkt, uint16_t src, uint16_t dst, uint8_t op, const uint8_t* d, size_t len, long long now) {
    const int i = indexOf(fkt);
    if (i < 0) return;
    Event e;
    memset(&e, 0, sizeof(e));
    e.ms = now; e.src = src; e.dst = dst; e.fkt = fkt; e.op = op; e.len = len;
    if (len) memcpy(e.d, d, len < (size_t)kKeep ? len : (size_t)kKeep);
    const Event& was = l.last[i];
    const bool same = l.count[i] && was.len == len && !memcmp(was.d, e.d, kKeep) && now - was.ms < kSameMs;
    l.last[i] = e;
    ++l.count[i];
    l.changed = true;
    if (same) return;
    if (l.qn < kQueue) l.q[l.qn++] = e;
    else ++l.lost;
}
inline std::string hex(const Event& e) {
    std::string s;
    char b[3];
    for (size_t i = 0; i < e.len && i < (size_t)kKeep; ++i) { snprintf(b, sizeof(b), "%02x", e.d[i]); s += b; }
    return s;
}
// the status file
inline std::string status(const Log& l, long long now) {
    std::string s;
    char b[80];
    for (int i = 0; i < kIds; ++i) {
        snprintf(b, sizeof(b), "%03X count=%u age_at=%lld last=", kFkt[i], l.count[i], l.last[i].ms / 1000);
        s += b + hex(l.last[i]) + "\n";
    }
    snprintf(b, sizeof(b), "up=%lld\n", now / 1000);
    return s + b;
}
// a message's line in the log
inline std::string line(const Event& e) {
    char b[120];
    snprintf(b, sizeof(b), "%lld.%03d %04X->%04X 05/00 fkt=%03X op=%X len=%u: ", e.ms / 1000, (int)(e.ms % 1000), e.src, e.dst,
             e.fkt, e.op, (unsigned)e.len);
    return b + hex(e) + "\n";
}

// The log stays under kCap: it is full from kFullAt on (a line is far shorter than what is left), and the line that gets
// it there is followed by the last one. By the file's size alone, so a restarted nbt_knob goes on rightly.
const size_t kCap = 256 * 1024, kFullAt = kCap - 256;
inline void append(size_t& size, const std::string& text, std::string& out,   // size: the file's with out written
                   const char* full = "[daynight] log full\n") {
    if (size >= kFullAt) return;
    out += text; size += text.size();
    if (size < kFullAt) return;
    out += full; size += strlen(full);
}

}  // namespace daynight
