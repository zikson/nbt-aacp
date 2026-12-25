// Host test of daynight_log.hpp: nbt_knob's log of the car's day / night messages.
//   g++ -std=gnu++98 -Wall -Wextra -I. test_daynight_log_host.cpp -o /tmp/tdn && /tmp/tdn
#include "daynight_log.hpp"

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void eq(const char* what, const std::string& got, const std::string& want) {
    ++g_n;
    if (got == want) return;
    ++g_fail;
    printf("FAIL %s: '%s', wanted '%s'\n", what, got.c_str(), want.c_str());
}
static daynight::Log l;
static void msg(uint16_t fkt, const char* bytes, size_t len, long long ms, uint16_t dst = 0x200C) {
    daynight::take(l, fkt, 0x3002, dst, 0xC, (const uint8_t*)bytes, len, ms);
}

int main() {
    using namespace daynight;
    clear(l);
    check("cleared: a status to write, nothing to log", l.changed && !l.qn && !l.lost);
    eq("status, nothing heard", status(l, 5999), "C31 count=0 age_at=0 last=\n222 count=0 age_at=0 last=\n720 count=0 age_at=0 last=\nup=5\n");
    l.changed = false;
    msg(0xCA1, "\1", 1, 1000);
    check("another function: nothing", !l.changed && !l.qn);
    msg(0xC31, "\2", 1, 123456);
    msg(0xC31, "\2", 1, 123460, 0x2010);                      // the other receiver's copy
    check("a copy counted, not logged", l.count[0] == 2 && l.qn == 1 && l.changed);
    eq("line", line(l.q[0]), "123.456 3002->200C 05/00 fkt=C31 op=C len=1: 02\n");
    msg(0xC31, "\1", 1, 123500);
    msg(0xC31, "\2", 1, 123600);
    check("another value: logged", l.qn == 3);
    msg(0x222, "\2", 1, 123601);
    check("another function's same byte: logged", l.qn == 4);
    msg(0xC31, "\2", 1, 125600);
    check("the same 2 s later: logged", l.qn == 5);
    msg(0xC31, "\2", 1, 127599);
    check("within 2 s of it: not", l.qn == 5);
    msg(0x720, "\0\xAB\x10", 3, 130005);
    msg(0x720, "\0\xAB\x10\0", 4, 130006);
    check("another length: logged", l.qn == 7);
    eq("line, several bytes", line(l.q[5]), "130.005 3002->200C 05/00 fkt=720 op=C len=3: 00ab10\n");
    eq("status", status(l, 131000), "C31 count=6 age_at=127 last=02\n222 count=1 age_at=123 last=02\n720 count=2 age_at=130 last=00ab1000\nup=131\n");
    msg(0x720, "0123456789abcdefXYZ", 19, 140000);
    eq("16 bytes kept, the length its own", line(l.q[7]), "140.000 3002->200C 05/00 fkt=720 op=C len=19: 30313233343536373839616263646566\n");
    msg(0x720, "", 0, 150000);
    eq("empty", line(l.q[8]), "150.000 3002->200C 05/00 fkt=720 op=C len=0: \n");
    check("the uptime whole past 100000 s", status(l, 123456789000LL).find("up=123456789\n") != std::string::npos);
    clear(l);
    for (int i = 0; i < kQueue + 3; ++i) { const char c = (char)i; msg(0x222, &c, 1, i); }
    check("a full queue: the rest counted as lost", l.qn == kQueue && l.lost == 3 && l.count[1] == (unsigned)kQueue + 3);

    // the cap: everything as given, then one last line, then nothing, also after a restart (the size alone)
    size_t size = 0;
    std::string all;
    const std::string one = "140.000 3002->200C 05/00 fkt=720 op=C len=19: 30313233343536373839616263646566\n";
    bool sizes = true;
    for (int i = 0; i < 5000; ++i) { std::string out; append(size, one, out); all += out; sizes = sizes && size == all.size(); }
    check("the size kept", sizes);
    check("under 256 KB", all.size() < 256 * 1024 && all.size() > 255 * 1024);
    check("the last line, once", all.find("[daynight] log full\n") == all.size() - 20);
    std::string out;
    size = 100;
    append(size, one, out);
    append(size, "[daynight] logging off\n", out);
    eq("room: as given", out, one + "[daynight] logging off\n");
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
