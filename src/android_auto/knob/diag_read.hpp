// diag_read.hpp - nbt_knob's part of "Diagnostic read test" (System > Developer Options > Cluster and car tests): ONE fixed
// identification read, UDS 22 F1 50 to the engine control unit (12), through the MOST diagnostic tunnel, at one press of
// the button. The request is the constant kRequest: nothing here takes a target, a service or a byte from outside.
// Format of the request and of the answer as read in https://github.com/Kammelleon/myNBT-iD4-Apps (apps/fault-codes/reader,
// commit 578e5c7, GPL-3.0-only; only its description of the format is used, this code is our own). Not confirmed on a car.
//   request  FBlock 06 instance F0 function 050 op 0 to the device the MOST registry lists for
//            06F0; data: from (the head unit's diagnostic address), to F0, 31 01 0F 0B (start routine), the unit, 00, the
//            length, the UDS bytes
//   answer   op C from that device to ours, same FBlock / instance / function; data: F0, the head unit's address,
//            71 01 0F 0B, the unit, the length in two bytes (high first), the UDS answer. Or 7F 31 xx after the two
//            addresses: the routine was refused. It may come in segments. 7F xx 78: not ready yet, wait
// Times are CLOCK_MONOTONIC ms. Pure, host-tested (test_diag_read_host.cpp).
#pragma once
#include "most/msg.hpp"
#include "most/ids.hpp"
#include <stdio.h>
#include <string>

namespace diagread {
namespace most = nbt::most;

const uint8_t kFBlock = 0x06, kInst = 0xF0;
const uint16_t kFkt = 0x050, kKey = 0x06F0;
const uint8_t kHead = 0x63, kUnit = 0x12;
const uint8_t kRequest[] = { kHead, kInst, 0x31, 0x01, 0x0F, 0x0B, kUnit, 0x00, 0x03, 0x22, 0xF1, 0x50 };

enum { kReplyMs = 2000,      // for the first answer
       kPendingMs = 5000,    // once, from the first "not ready yet"
       kBetweenMs = 10000,   // between two presses
       kFreshMs = 3000,      // a request file older than this is not sent any more
       kMaxReply = 4096, kSeen = 16, kKeep = 48, kShow = 64 };

// the one message there is
inline most::Msg request(unsigned route, unsigned own) {
    most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;   // the client puts its own id there, as for all of ours
    m.dst = (uint16_t)route; m.src = (uint16_t)own;
    m.fblock = kFBlock; m.inst = kInst; m.fkt = kFkt; m.opType = most::kOpSet;
    m.data.assign(kRequest, kRequest + sizeof(kRequest));
    return m;
}

// the device of 06F0 in the MOST server's registry (information 0xC0000001: u32 count, then u16 device, u16 key); 0: none,
// two different ones, or a registry that is cut off
inline unsigned routeOf(const uint8_t* p, size_t len) {
    if (!p || len < 4) return 0;
    const uint32_t n = most::rdLe32(p);
    if (n > (len - 4) / 4) return 0;
    unsigned route = 0;
    for (uint32_t i = 0; i < n; ++i) {
        if (most::rdLe16(p + 6 + i * 4) != kKey) continue;
        const unsigned dev = most::rdLe16(p + 4 + i * 4);
        if (!dev || dev == 0xFFFF || (route && dev != route)) return 0;
        route = dev;
    }
    return route;
}

enum State { kIdle, kNoRoute, kSendFailed, kWaiting, kPending, kAnswer, kRefused, kNegative, kMalformed, kBusError, kNoAnswer,
             kPendingNoAnswer, kStates };
inline const char* word(int s) {   // in the status file (src/idrive/diag_page.hpp has the same list) and the log
    static const char* const w[kStates] = { "idle", "no-route", "send-failed", "waiting", "pending", "answer", "refused",
                                            "negative", "malformed", "bus-error", "no-answer", "pending-no-answer" };
    return s >= 0 && s < kStates ? w[s] : "?";
}

// what a whole answer says: kAnswer, kRefused / kNegative with their code, kPending or kMalformed
inline State parse(const uint8_t* p, size_t n, unsigned& code) {
    code = 0;
    if (n < 2 || p[0] != kInst || p[1] != kHead) return kMalformed;
    if (n == 5 && p[2] == 0x7F && p[3] == 0x31) { code = p[4]; return code == 0x78 ? kPending : kRefused; }
    if (n < 9 || p[2] != 0x71 || p[3] != 0x01 || p[4] != 0x0F || p[5] != 0x0B || p[6] != kUnit) return kMalformed;
    const uint8_t* const u = p + 9;
    const size_t len = (size_t)(p[7] << 8 | p[8]);
    if (n - 9 != len) return kMalformed;
    if (len == 3 && u[0] == 0x7F && u[1] == 0x22) { code = u[2]; return code == 0x78 ? kPending : kNegative; }
    return len > 3 && u[0] == 0x62 && u[1] == 0xF1 && u[2] == 0x50 ? kAnswer : kMalformed;
}

// a message of the tunnel's function that was there while a request was in flight, for the log only
struct Seen {
    long long ms;
    unsigned txType, varTag, varVal, tag;
    uint16_t src, dst;
    uint8_t inst, op;
    size_t len;
    uint8_t d[kKeep];
};
struct Exchange {
    Exchange() : state(kIdle), any(false), press(0), ignored(0), began(0), due(0), ended(0), route(0), own(0), code(0),
                 granted(false), joining(false), tag(0), qn(0), lost(0) {}
    State state;
    bool any;                // a press was taken since the start
    long long press;         // its number (the plugin's time of the press)
    long long ignored;       // the last press that was not taken: one in flight, or too soon
    long long began, due, ended;
    unsigned route, own, code;
    bool granted;            // the longer time after a "not ready yet" was given
    std::string bytes;       // the answer's data as they came (the first one not understood, until a good one comes)
    bool joining;            // segments: the first one is there
    uint32_t tag;
    std::string part;
    Seen q[kSeen];           // for the log file, till the main loop takes them
    int qn;
    unsigned lost;
};
inline bool inFlight(const Exchange& e) { return e.state == kWaiting || e.state == kPending; }

// the request file's text, "press=<ms>": what to do with it
enum Take { kGo, kTooSoon, kOld, kNoPress };
inline Take judge(Exchange& e, const char* text, long long now, long long& press) {
    press = 0;
    if (strncmp(text, "press=", 6)) return kNoPress;
    const char* s = text + 6;
    int digits = 0;
    for (; *s >= '0' && *s <= '9' && digits < 16; ++s, ++digits) press = press * 10 + (*s - '0');
    if (!digits || strcmp(s, "\n")) return kNoPress;
    if (press > now || now - press > kFreshMs) return kOld;
    if (inFlight(e) || (e.any && press - e.press < kBetweenMs)) { e.ignored = press; return kTooSoon; }
    return kGo;
}
// a press taken; true: request(route, own) is to be sent now, once
inline bool begin(Exchange& e, long long press, unsigned route, unsigned own, long long now) {
    const long long ignored = e.ignored;
    e = Exchange();
    e.any = true; e.press = press; e.ignored = ignored; e.began = now; e.route = route; e.own = own;
    if (!route || !own || route == own) { e.state = kNoRoute; e.ended = now; return false; }
    e.state = kWaiting;
    e.due = now + kReplyMs;
    return true;
}
// the send has returned; the answer may have been there before
inline void sent(Exchange& e, bool ok, long long now) {
    if (e.state != kWaiting) return;
    if (ok) e.due = now + kReplyMs;
    else { e.state = kSendFailed; e.ended = now; }
}
inline void finish(Exchange& e, State s, const std::string& bytes, long long now) {
    e.state = s; e.bytes = bytes; e.ended = now;
    e.joining = false; e.part.clear();
}
inline void whole(Exchange& e, const std::string& b, long long now) {
    unsigned code;
    const State s = parse((const uint8_t*)b.data(), b.size(), code);
    if (s == kMalformed) { if (e.bytes.empty()) e.bytes = b; return; }   // a good one may still come: decided at the end
    e.code = code;
    if (s != kPending) { finish(e, s, b, now); return; }
    e.state = kPending;
    if (!e.granted) { e.granted = true; e.due = now + kPendingMs; }
}
// every message the tap sees while a request is in flight
inline void take(Exchange& e, const most::View& m, most::MsgClass c, long long now) {
    if (!inFlight(e) || m.fblock != kFBlock || m.fkt != kFkt) return;
    if (e.qn < kSeen) {
        Seen& s = e.q[e.qn++];
        memset(&s, 0, sizeof(s));
        s.ms = now; s.txType = m.txType; s.varTag = m.varTag; s.varVal = m.varVal; s.tag = m.hdrTag;
        s.src = m.src; s.dst = m.dst; s.inst = m.inst; s.op = m.op; s.len = m.len;
        if (m.len) memcpy(s.d, m.data, m.len < (size_t)kKeep ? m.len : (size_t)kKeep);
    }
    else ++e.lost;
    if (now >= e.due || c == most::kTxStatus || m.inst != kInst || m.src != e.route || m.dst != e.own) return;
    const std::string b(m.len ? (const char*)m.data : "", m.len);
    if (m.op == most::kOpError || m.op == most::kOpErrorAck) { finish(e, kBusError, b.substr(0, kMaxReply), now); return; }
    if (m.op != most::kOpStatus) return;
    if (c == most::kNormal || c == most::kNoInfo) {
        if (m.len > (size_t)kMaxReply) finish(e, kMalformed, b.substr(0, kMaxReply), now);
        else whole(e, b, now);
        return;
    }
    if (c == most::kSegFirst) { e.joining = true; e.tag = m.hdrTag; e.part.clear(); }   // in place of an unfinished one
    else if (!e.joining || m.hdrTag != e.tag) return;
    if (e.part.size() + m.len > (size_t)kMaxReply) {
        const std::string part = (e.part + b).substr(0, kMaxReply);
        finish(e, kMalformed, part, now);
        return;
    }
    e.part += b;
    if (c != most::kSegLast) return;
    const std::string all = e.part;
    e.joining = false; e.part.clear();
    whole(e, all, now);
}
// the time is over
inline void expire(Exchange& e, long long now) {
    if (!inFlight(e) || now < e.due) return;
    if (e.joining) { const std::string part = e.part; finish(e, kMalformed, part, now); }   // cut off
    else if (!e.bytes.empty()) { const std::string b = e.bytes; finish(e, kMalformed, b, now); }
    else finish(e, e.state == kPending ? kPendingNoAnswer : kNoAnswer, std::string(), now);
}

inline std::string hex(const uint8_t* p, size_t n) {
    std::string s;
    char b[3];
    for (size_t i = 0; i < n; ++i) { snprintf(b, sizeof(b), "%02x", p[i]); s += b; }
    return s;
}
inline std::string hex(const std::string& b) { return hex((const uint8_t*)b.data(), b.size()); }

// the status file for the menu (diag_page.hpp): one line; of an answer its UDS bytes, else what came, kShow bytes at most
inline std::string status(const Exchange& e) {
    const std::string b = e.state == kAnswer ? e.bytes.substr(9) : inFlight(e) ? std::string() : e.bytes;
    const long long at = e.ended ? e.ended : e.began;
    char t[256];
    snprintf(t, sizeof(t), "diag press=%lld ignored=%lld code=%u took=%lld len=%u age_at=%lld state=%s answer=", e.press, e.ignored,
             e.code, at - e.began, (unsigned)b.size(), at / 1000, word(e.state));
    return t + hex(b.substr(0, kShow)) + "\n";
}

// the lines of the log
inline std::string stamp(long long ms) { char b[40]; snprintf(b, sizeof(b), "%lld.%03d ", ms / 1000, (int)(ms % 1000)); return b; }
inline std::string beginLine(const Exchange& e, const char* date) {
    char b[200];
    snprintf(b, sizeof(b), "[diag-read] %s, press %lld: %04X->%04X %02X/%02X fkt=%03X op=0 len=%u: ", date, e.press, e.own, e.route,
             kFBlock, kInst, kFkt, (unsigned)sizeof(kRequest));
    return stamp(e.began) + b + hex(kRequest, sizeof(kRequest)) + (e.state == kNoRoute ? " NOT sent\n" : "\n");
}
inline std::string seenLine(const Seen& s) {
    char b[160];
    snprintf(b, sizeof(b), "seen %04X->%04X %02X/%02X fkt=%03X op=%X tx=%u var=%u/%u tag=%u len=%u: ", s.src, s.dst, kFBlock, s.inst,
             kFkt, s.op, s.txType, s.varTag, s.varVal, s.tag, (unsigned)s.len);
    return stamp(s.ms) + b + hex(s.d, s.len < (size_t)kKeep ? s.len : (size_t)kKeep) + "\n";
}
inline std::string endLine(const Exchange& e) {
    char b[120];
    snprintf(b, sizeof(b), "[diag-read] %s, code %02X, after %lld ms, %u bytes: ", word(e.state), e.code, e.ended - e.began,
             (unsigned)e.bytes.size());
    return stamp(e.ended) + b + hex(e.bytes) + "\n";
}

// The log stays under kCap: what does not fit is cut off and followed by the last line. By the file's size alone, so a
// restarted nbt_knob goes on rightly.
const size_t kCap = 64 * 1024, kFullAt = kCap - 64;
inline void append(size_t& size, const std::string& text, std::string& out) {   // size: the file's with out written
    if (size >= kFullAt) return;
    std::string t = text;
    if (size + t.size() >= kFullAt) t = t.substr(0, kFullAt - size) + "\n[diag-read] log full\n";
    out += t;
    size += t.size();
}

}  // namespace diagread
