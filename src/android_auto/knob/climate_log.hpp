// climate_log.hpp - what the climate function block (FBlock 71, any instance) says on the MOST bus, for nbt_knob's log of
// it (the package's file climate-log; only listened to, nothing is sent). The function ids and names were read out of the
// car's programs, not yet seen on a car, and what the bytes mean is not known: they are logged as they come, never read.
// Every function id is logged, also one that is not in the list, and every operation (Status, but also a Get or Set the
// car's own menu sends, if the tap shows it). A message comes once per receiver: the same one again within kSameMs is
// counted, not logged. Times are CLOCK_MONOTONIC ms, as knob.log's. Pure, host-tested (test_climate_log_host.cpp).
#pragma once
#include "daynight_log.hpp"

namespace climate {

const uint8_t kFBlock = 0x71;
struct Known { uint16_t fkt; const char* name; };
const Known kKnown[] = {
    { 0x200, "ACFront" }, { 0x201, "ACFrontFunctions" }, { 0x202, "ResidualHeat" }, { 0x210, "ACFond" },
    { 0x222, "AirConditionDRStatus" }, { 0x223, "AirConditionPSStatus" }, { 0x230, "ParkFunctions" },
    { 0x240, "SeatHeatingDR" }, { 0x241, "SeatHeatingPS" }, { 0x242, "SeatHeatingDRR" }, { 0x243, "SeatHeatingPSR" },
    { 0x244, "SeatHeatingLamination" }, { 0x255, "TemperatureInside" }, { 0x256, "TemperatureExterior" },
    { 0x257, "RearScreenHeater" }, { 0x25A, "AirConditionInternalControl" }, { 0xC01, "ClimateComfortEfficiency" },
    { 0xC03, "ActualValueTorqueACCompressor" }, { 0xC04, "ActualValuePowerACCompressor" } };
// a place per known function, then kNew for the first unknown ones heard; kOther: all further ones together
enum { kNames = sizeof(kKnown) / sizeof(kKnown[0]), kNew = 13, kOther = kNames + kNew, kKeep = 48, kQueue = 64, kSameMs = 2000 };

struct Event {   // len: the message's own, d: its first kKeep bytes
    long long ms;
    uint16_t src, dst, fkt;
    uint8_t inst, op;
    size_t len;
    uint8_t d[kKeep];
};
struct Log {
    Event last[kOther + 1];
    unsigned count[kOther + 1];
    unsigned msgs;
    int newest;        // the place of the last message, -1 none yet
    Event q[kQueue];   // for the log file, till the main loop takes them
    int qn;
    unsigned lost;     // did not fit into q
    bool changed;      // since the status was last written
};
inline void clear(Log& l) { memset(&l, 0, sizeof(l)); l.newest = -1; l.changed = true; }

inline const char* name(uint16_t fkt) {
    for (int i = 0; i < kNames; ++i) if (kKnown[i].fkt == fkt) return kKnown[i].name;
    return "unknown";
}
inline int placeOf(const Log& l, uint16_t fkt) {
    for (int i = 0; i < kNames; ++i) if (kKnown[i].fkt == fkt) return i;
    for (int i = kNames; i < kOther; ++i) if (!l.count[i] || l.last[i].fkt == fkt) return i;
    return kOther;
}
inline void take(Log& l, uint8_t inst, uint16_t fkt, uint16_t src, uint16_t dst, uint8_t op, const uint8_t* d, size_t len,
                 long long now) {
    const int i = placeOf(l, fkt);
    Event e;
    memset(&e, 0, sizeof(e));
    e.ms = now; e.src = src; e.dst = dst; e.fkt = fkt; e.inst = inst; e.op = op; e.len = len;
    if (len) memcpy(e.d, d, len < (size_t)kKeep ? len : (size_t)kKeep);
    const Event& was = l.last[i];
    const bool same = l.count[i] && was.fkt == fkt && was.inst == inst && was.src == src && was.op == op && was.len == len &&
                      !memcmp(was.d, e.d, kKeep) && now - was.ms < kSameMs;
    l.last[i] = e;
    ++l.count[i];
    ++l.msgs;
    l.newest = i;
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
// the status file: the menu's line first (climate_page.hpp reads only that), then a line per function heard
inline std::string status(const Log& l, long long now) {
    std::string s;
    char b[160];
    int functions = 0;
    for (int i = 0; i < kOther; ++i) if (l.count[i]) ++functions;
    snprintf(b, sizeof(b), "climate msgs=%u functions=%d other=%u age_at=%lld last=", l.msgs, functions, l.count[kOther],
             l.newest < 0 ? 0LL : l.last[l.newest].ms / 1000);
    s = b;
    if (l.newest >= 0) { snprintf(b, sizeof(b), "%03X", l.last[l.newest].fkt); s += b; }
    s += "\n";
    for (int i = 0; i <= kOther; ++i) {
        if (!l.count[i]) continue;
        const Event& e = l.last[i];
        snprintf(b, sizeof(b), "%03X %s%s count=%u age_at=%lld op=%X last=", e.fkt, name(e.fkt), i == kOther ? " (and others)" : "",
                 l.count[i], e.ms / 1000, e.op);
        s += b + hex(e) + "\n";
    }
    snprintf(b, sizeof(b), "up=%lld\n", now / 1000);
    return s + b;
}
// a message's line in the log
inline std::string line(const Event& e) {
    char b[160];
    snprintf(b, sizeof(b), "%lld.%03d %04X->%04X %02X/%02X fkt=%03X %s op=%X len=%u: ", e.ms / 1000, (int)(e.ms % 1000), e.src,
             e.dst, kFBlock, e.inst, e.fkt, name(e.fkt), e.op, (unsigned)e.len);
    return b + hex(e) + "\n";
}
// the log's cap is the day / night log's: 256 KB
inline void append(size_t& size, const std::string& text, std::string& out) {
    daynight::append(size, text, out, "[climate] log full\n");
}

}  // namespace climate
