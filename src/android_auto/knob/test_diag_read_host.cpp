// Host test of diag_read.hpp: nbt_knob's one diagnostic read, its bytes, the answer, the time limits and the one press.
// All addresses and bytes are made up but the request's own.
//   g++ -std=gnu++98 -Wall -Wextra -I. -Iref test_diag_read_host.cpp -o /tmp/tdr && /tmp/tdr
#include "diag_read.hpp"

using namespace diagread;
typedef std::vector<uint8_t> Bytes;
static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void eq(const char* what, const std::string& got, const std::string& want) {
    ++g_n;
    if (got == want) return;
    ++g_fail;
    printf("FAIL %s: '%s', wanted '%s'\n", what, got.c_str(), want.c_str());
}
static Bytes B(const char* h) {
    Bytes v;
    unsigned x;
    for (; h[0] && h[1]; h += 2) { sscanf(h, "%2x", &x); v.push_back((uint8_t)x); }
    return v;
}
enum { kUs = 0x1111, kGw = 0x2222 };
static Exchange e;
static void msg(const char* h, long long now, most::MsgClass c = most::kNormal, unsigned src = kGw, unsigned dst = kUs, unsigned op = 0xC,
                unsigned tag = 7, unsigned inst = 0xF0, unsigned fkt = 0x050, unsigned fblock = 6) {
    const Bytes b = B(h);
    const most::View v = { 0, 2, 0, (uint16_t)dst, (uint16_t)src, (uint8_t)fblock, (uint8_t)inst, (uint16_t)fkt, (uint8_t)op, tag,
                           b.empty() ? NULL : &b[0], b.size(), 0 };
    take(e, v, c, now);
}
static void go(long long now) { e = Exchange(); begin(e, now, kGw, kUs, now); sent(e, true, now); }
static State p(const char* h, unsigned* code = NULL) {
    const Bytes b = B(h);
    unsigned c;
    const State s = parse(b.empty() ? NULL : &b[0], b.size(), c);
    if (code) *code = c;
    return s;
}
static unsigned reg(const char* h) { const Bytes b = B(h); return routeOf(b.empty() ? NULL : &b[0], b.size()); }
static std::string file(long long press) { char b[40]; snprintf(b, sizeof(b), "press=%lld\n", press); return b; }

#define HEAD "f06371010f0b12"
static const char* const kGood = HEAD "0006" "62f150010203";

int main() {
    // the request: every byte of it, as it goes to the MOST server after the client id
    const most::Msg m = request(kGw, kUs);
    eq("the data", hex(&m.data[0], m.data.size()), "63f031010f0b12000322f150");
    const std::vector<uint8_t> w = most::buildMessage(m);
    eq("the message", hex(&w[0], w.size()), "00000000" "01000000" "00000000" "2222" "1111" "06" "f0" "5000" "00" "000000" "ffff0000"
                                            "0c000000" "63f031010f0b12000322f150");
    check("the UDS part: a read, no write, clear or session", kRequest[9] == 0x22 && kRequest[8] == 3 && sizeof(kRequest) == 12);

    // the registry
    check("route", reg("03000000" "3333" "0005" "2222" "f006" "4444" "00cf") == 0x2222);
    check("route listed twice, the same", reg("02000000" "2222" "f006" "2222" "f006") == 0x2222);
    check("two different: none", !reg("02000000" "2222" "f006" "3333" "f006"));
    check("none listed", !reg("01000000" "3333" "0005") && !reg("00000000") && !reg("") && !reg("0000"));
    check("another instance", !reg("01000000" "2222" "f106"));
    check("device 0 or ffff", !reg("01000000" "0000" "f006") && !reg("01000000" "ffff" "f006"));
    check("cut off", !reg("02000000" "2222" "f006") && !reg("ffffffff" "2222" "f006"));

    // a whole answer
    unsigned code;
    check("answer", p(kGood) == kAnswer);
    check("refused", p("f0637f3122", &code) == kRefused && code == 0x22);
    check("routine not ready", p("f0637f3178") == kPending);
    check("the unit says no", p(HEAD "00037f2231", &code) == kNegative && code == 0x31);
    check("the unit is not ready", p(HEAD "00037f2278") == kPending);
    static const char* const bad[] = { "", "f0", "f063", "63f071010f0b12000662f150010203", "f06471010f0b12000662f150010203",
        "f06371010f0b13000662f150010203", "f06371010f0c12000662f150010203", "f06371030f0b12000662f150010203", HEAD "0007" "62f150010203",
        HEAD "0005" "62f150010203", HEAD "0106" "62f150010203", HEAD "0000", HEAD "00", HEAD "0003" "62f150", HEAD "0004" "62f19001",
        HEAD "0004" "6ef15001", HEAD "0003" "7f1931", HEAD "0002" "7f22", HEAD "0004" "7f223100", "f0637f31", "f0637f312200", "f0637f2231" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) check(bad[i], p(bad[i]) == kMalformed);

    // the press
    long long n = 0;
    e = Exchange();
    check("a fresh press", judge(e, file(50000).c_str(), 50020, n) == kGo && n == 50000);
    check("3 s old: still", judge(e, file(50000).c_str(), 53000, n) == kGo);
    check("older: not", judge(e, file(50000).c_str(), 53001, n) == kOld);
    check("from the future: not", judge(e, file(50000).c_str(), 49999, n) == kOld);
    static const char* const no[] = { "", "press=", "press=\n", "press=5", "press=-5\n", "press=50000 14ffffff\n", "press=50000\nunit=40\n",
                                      "22f150", "press=99999999999999999999\n", " press=50000\n" };
    for (size_t i = 0; i < sizeof(no) / sizeof(no[0]); ++i) check(no[i], judge(e, no[i], 50020, n) == kNoPress);
    check("begin: to be sent", begin(e, 50000, kGw, kUs, 50020) && inFlight(e));
    check("in flight: not", judge(e, file(50500).c_str(), 50520, n) == kTooSoon && e.ignored == 50500 && inFlight(e));
    sent(e, true, 50030);
    msg(kGood, 50100);
    check("within 10 s: not", e.state == kAnswer && judge(e, file(59999).c_str(), 60100, n) == kTooSoon && e.ignored == 59999 && e.press == 50000);
    check("10 s later", judge(e, file(60000).c_str(), 60010, n) == kGo);
    begin(e, 60000, 0, kUs, 60010);
    check("a press that sent nothing counts too", judge(e, file(60300).c_str(), 60310, n) == kTooSoon);

    // nothing is sent without a route, our own address, or to ourselves
    e = Exchange(); check("no route", !begin(e, 1, 0, kUs, 5) && e.state == kNoRoute && !inFlight(e));
    e = Exchange(); check("no own device", !begin(e, 1, kGw, 0, 5) && e.state == kNoRoute);
    e = Exchange(); check("the route is ourselves", !begin(e, 1, kUs, kUs, 5) && e.state == kNoRoute);
    e = Exchange(); begin(e, 1, kGw, kUs, 5); sent(e, false, 9); check("send failed", e.state == kSendFailed && !inFlight(e));
    msg(kGood, 20); check("an answer after that: not looked at", e.state == kSendFailed && !e.qn);
    e = Exchange(); msg(kGood, 20); check("never pressed: nothing noted", e.state == kIdle && !e.qn && !e.lost);
    e = Exchange(); begin(e, 1, kGw, kUs, 5); msg(kGood, 8); sent(e, true, 9); check("faster than the send's return", e.state == kAnswer);
    e = Exchange(); begin(e, 1, kGw, kUs, 5); sent(e, true, 1005); check("2 s from the send's return", e.due == 3005);

    // the time limits
    go(1000); expire(e, 2999); check("2 s not over", e.state == kWaiting); expire(e, 3000); check("no answer", e.state == kNoAnswer && e.ended == 3000);
    go(1000); msg(kGood, 3000); check("too late", e.state == kWaiting && e.qn == 1);
    go(1000); msg(HEAD "00037f2278", 2900); check("not ready: 5 s more", e.state == kPending && e.due == 7900);
    msg("f0637f3178", 7000); check("again: no more", e.state == kPending && e.due == 7900);
    expire(e, 7899); check("still", inFlight(e)); expire(e, 7900); check("and nothing", e.state == kPendingNoAnswer);
    go(1000); msg(HEAD "00037f2278", 2900); msg(kGood, 7800); check("and then the answer", e.state == kAnswer);
    go(1000); msg(HEAD "00037f2278", 1100); msg(HEAD "00037f2231", 1200); check("and then no", e.state == kNegative && e.code == 0x31);
    go(1000); msg("f0637f3122", 1100); check("refused ends it", e.state == kRefused && e.code == 0x22);
    msg(kGood, 1200); check("one answer", e.state == kRefused && e.qn == 1);

    // whose message it is
    go(1000);
    msg(kGood, 1100, most::kNormal, 0x3333); msg(kGood, 1100, most::kNormal, kGw, 0x3333); msg(kGood, 1100, most::kNormal, kGw, kUs, 0xD);
    msg(kGood, 1100, most::kNormal, kGw, kUs, 0xC, 7, 0x63); msg(kGood, 1100, most::kTxStatus); msg("63f0", 1100, most::kNoInfo, kUs, kGw, 0);
    check("others: seen, not the answer", e.state == kWaiting && e.qn == 6);
    msg(kGood, 1100, most::kNormal, kGw, kUs, 0xC, 7, 0xF0, 0x051); msg(kGood, 1100, most::kNormal, kGw, kUs, 0xC, 7, 0xF0, 0x050, 5);
    check("another function or block: not even seen", e.qn == 6);
    msg(kGood, 1200, most::kNoInfo); check("without transmission info: the answer", e.state == kAnswer);
    go(1000); msg("05", 1100, most::kNormal, kGw, kUs, 0xF); check("a MOST error", e.state == kBusError && hex(e.bytes) == "05");
    go(1000); msg("", 1100, most::kNormal, kGw, kUs, 0xF); check("an empty one", e.state == kBusError && e.bytes.empty());

    // not understood
    go(1000); msg("f063aa", 1100); msg("f063bb", 1200); check("goes on waiting", e.state == kWaiting);
    expire(e, 3000); check("the first of them kept", e.state == kMalformed && hex(e.bytes) == "f063aa");
    go(1000); msg("f063aa", 1100); msg(kGood, 1200); check("a good one after it", e.state == kAnswer && hex(e.bytes) == kGood);
    go(1000); msg("", 1100); expire(e, 3000); check("an empty one is no answer", e.state == kNoAnswer);

    // segments
    go(1000); msg("f06371010f", 1100, most::kSegFirst); msg("0b120006", 1110, most::kSegMiddle); msg("62f150010203", 1120, most::kSegLast);
    check("three segments", e.state == kAnswer && hex(e.bytes) == kGood);
    go(1000); msg(HEAD "0006", 1100, most::kSegFirst); msg("ffffff", 1105, most::kSegMiddle, kGw, kUs, 0xC, 8);
    msg("62f150010203", 1110, most::kSegLast); check("another tag is left out", e.state == kAnswer);
    go(1000); msg("62f150010203", 1100, most::kSegLast); check("a last one alone", e.state == kWaiting && e.part.empty());
    go(1000); msg("aaaa", 1100, most::kSegFirst); msg(HEAD "0006", 1110, most::kSegFirst); msg("62f150010203", 1120, most::kSegLast);
    check("a first one begins anew", e.state == kAnswer);
    go(1000); msg(HEAD "0006", 1100, most::kSegFirst); expire(e, 3000); check("cut off", e.state == kMalformed && hex(e.bytes) == HEAD "0006");
    go(1000); msg(HEAD "0003", 1100, most::kSegFirst); msg("7f2278", 1110, most::kSegLast); check("not ready, in segments", e.state == kPending);
    const std::string k1000(2000, 'a');
    go(1000); msg(k1000.c_str(), 1100, most::kSegFirst);
    for (int i = 0; i < 3; ++i) msg(k1000.c_str(), 1100, most::kSegMiddle);
    check("4000 bytes: still", inFlight(e)); msg(k1000.c_str(), 1100, most::kSegMiddle);
    check("over 4 KiB: ends", e.state == kMalformed && e.bytes.size() == 4096);
    go(1000); msg(std::string(2 * 4097, 'a').c_str(), 1100); check("in one message too", e.state == kMalformed && e.bytes.size() == 4096);

    // status and log
    e = Exchange(); begin(e, 50000, kGw, kUs, 50020);
    eq("status, waiting", status(e), "diag press=50000 ignored=0 code=0 took=0 len=0 age_at=50 state=waiting answer=\n");
    eq("log, sent", beginLine(e, "D"), "50.020 [diag-read] D, press 50000: 1111->2222 06/F0 fkt=050 op=0 len=12: 63f031010f0b12000322f150\n");
    msg(kGood, 51120);
    eq("status, answer: its UDS bytes", status(e), "diag press=50000 ignored=0 code=0 took=1100 len=6 age_at=51 state=answer answer=62f150010203\n");
    eq("log, answer: all of it", endLine(e), std::string("51.120 [diag-read] answer, code 00, after 1100 ms, 15 bytes: ") + kGood + "\n");
    eq("log, seen", seenLine(e.q[0]), std::string("51.120 seen 2222->1111 06/F0 fkt=050 op=C tx=0 var=2/0 tag=7 len=15: ") + kGood + "\n");
    e = Exchange(); begin(e, 50000, 0, kUs, 50020);
    check("log, not sent", beginLine(e, "D").find(" NOT sent\n") != std::string::npos);
    go(1000); for (int i = 0; i < 20; ++i) msg("aa", 1100, most::kNormal, 0x3333); check("the log's queue is full", e.qn == 16 && e.lost == 4);
    go(1000); msg(std::string(2 * 4097, 'a').c_str(), 1100); check("a long one: 64 bytes in the status", status(e).size() < 300);
    size_t size = 0;
    std::string log;
    for (int i = 0; i < 20; ++i) append(size, endLine(e), log);
    const std::string full = "\n[diag-read] log full\n";
    check("the log: at most 64 KB, one last line", size == log.size() && size <= kCap && log.find(full) == log.size() - full.size());
    const std::string was = log;
    size_t again = log.size();
    append(again, "x\n", log);
    check("and nothing after it", log == was && again == size);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
