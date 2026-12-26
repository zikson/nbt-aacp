// Host test of climate_log.hpp: nbt_knob's log of the climate function block's messages. All bytes are made up.
//   g++ -std=gnu++98 -Wall -Wextra -I. test_climate_log_host.cpp -o /tmp/tcl && /tmp/tcl
#include "climate_log.hpp"

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void eq(const char* what, const std::string& got, const std::string& want) {
    ++g_n;
    if (got == want) return;
    ++g_fail;
    printf("FAIL %s: '%s', wanted '%s'\n", what, got.c_str(), want.c_str());
}
static climate::Log l;
static void msg(uint16_t fkt, const char* bytes, size_t len, long long ms, uint16_t dst = 0x1111, uint8_t op = 0xC, uint8_t inst = 1,
                uint16_t src = 0x2222) {
    climate::take(l, inst, fkt, src, dst, op, (const uint8_t*)bytes, len, ms);
}

int main() {
    using namespace climate;
    check("32 places: the 19 known and 13 more", kNames == 19 && kOther == 32);
    clear(l);
    check("cleared: a status to write, nothing to log", l.changed && !l.qn && !l.lost);
    eq("status, nothing heard", status(l, 5999), "climate msgs=0 functions=0 other=0 age_at=0 last=\nup=5\n");
    l.changed = false;
    msg(0x222, "\1\2\3", 3, 123456);
    msg(0x222, "\1\2\3", 3, 123460, 0x3333);                       // the other receiver's copy
    check("a copy counted, not logged", l.count[4] == 2 && l.msgs == 2 && l.qn == 1 && l.changed);
    eq("line", line(l.q[0]), "123.456 2222->1111 71/01 fkt=222 AirConditionDRStatus op=C len=3: 010203\n");
    msg(0x222, "\1\2\4", 3, 123500);
    msg(0x222, "\1\2\3", 3, 123600);
    check("another value: logged", l.qn == 3);
    msg(0x223, "\1\2\3", 3, 123601);
    check("another function's same bytes: logged", l.qn == 4);
    msg(0x222, "\1\2\3", 3, 125600);
    check("the same 2 s later: logged", l.qn == 5);
    msg(0x222, "\1\2\3", 3, 127599);
    check("within 2 s of it: not", l.qn == 5);
    msg(0x222, "\1\2\3", 3, 127600, 0x1111, 0xC, 2);
    check("another instance: logged", l.qn == 6);
    eq("its line", line(l.q[5]), "127.600 2222->1111 71/02 fkt=222 AirConditionDRStatus op=C len=3: 010203\n");
    msg(0x222, "", 0, 127700, 0x2222, 0x1, 1, 0x4444);
    eq("a Get of the car's menu", line(l.q[6]), "127.700 4444->2222 71/01 fkt=222 AirConditionDRStatus op=1 len=0: \n");
    msg(0x222, "", 0, 127701, 0x2222, 0x1, 1, 0x5555);
    check("another sender's: logged", l.qn == 8);
    msg(0x222, "\x20", 1, 127702, 0x1111, 0xF);
    eq("an error", line(l.q[8]), "127.702 2222->1111 71/01 fkt=222 AirConditionDRStatus op=F len=1: 20\n");
    msg(0xC04, "\0\xAB", 2, 130005);
    msg(0x2AB, "\7", 1, 131005);
    eq("a function not in the list", line(l.q[10]), "131.005 2222->1111 71/01 fkt=2AB unknown op=C len=1: 07\n");
    eq("status", status(l, 132000), "climate msgs=13 functions=4 other=0 age_at=131 last=2AB\n"
       "222 AirConditionDRStatus count=10 age_at=127 op=F last=20\n223 AirConditionPSStatus count=1 age_at=123 op=C last=010203\n"
       "C04 ActualValuePowerACCompressor count=1 age_at=130 op=C last=00ab\n2AB unknown count=1 age_at=131 op=C last=07\nup=132\n");

    // unknown functions: 13 places, the rest together, still logged
    clear(l);
    for (int i = 0; i < 16; ++i) msg((uint16_t)(0x300 + i), "\1", 1, 1000 + i);
    check("13 unknown ones have a place, 3 are the others", l.count[kNames] == 1 && l.count[kOther - 1] == 1 && l.count[kOther] == 3 && l.qn == 16);
    msg(0x30F, "\1", 1, 1100);
    msg(0x30E, "\1", 1, 1101);
    check("an other one's copy: not logged, another function: logged", l.count[kOther] == 5 && l.qn == 17);
    msg(0x300, "\1", 1, 1102);
    check("a place stays its function's", l.count[kNames] == 2 && l.qn == 17);
    msg(0x200, "\1", 1, 1103);
    check("a known one still has its place", l.count[0] == 1 && l.qn == 18);
    check("the status says so", status(l, 2000).find("climate msgs=20 functions=14 other=5 age_at=1 last=200\n") == 0 &&
                                    status(l, 2000).find("\n30E unknown (and others) count=5 ") != std::string::npos);

    clear(l);
    const std::string big(100, 'a');
    msg(0xC03, big.data(), big.size(), 123456789000LL);
    const std::string longest = line(l.q[0]);
    check("48 bytes kept, the length its own", longest.find(" len=100: ") != std::string::npos && longest.size() - longest.find(": ") == 2 + 96 + 1);
    check("the longest line fits into what the cap leaves", longest.size() + 20 < 256);

    clear(l);
    for (int i = 0; i < kQueue + 3; ++i) { const char c = (char)i; msg(0x240, &c, 1, i); }
    check("a full queue: the rest counted as lost", l.qn == kQueue && l.lost == 3 && l.msgs == (unsigned)kQueue + 3);

    // the cap: the day / night log's, with its own last line
    size_t size = 0;
    std::string all;
    for (int i = 0; i < 5000; ++i) { std::string out; append(size, longest, out); all += out; }
    check("under 256 KB", size == all.size() && all.size() < 256 * 1024 && all.size() > 255 * 1024);
    check("the last line, once", all.find("[climate] log full\n") == all.size() - 19 && all.find("daynight") == std::string::npos);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
