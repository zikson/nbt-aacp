// Host test of daynight_page.hpp, the day / night messages' lines on iDrive's page Cluster and car tests.
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/idrive src/idrive/test_daynight_page_host.cpp -o /tmp/tdn && /tmp/tdn
#include <string>
#include "daynight_page.hpp"
using std::string;

static int g_fail = 0, g_n = 0;
static const char* const kWait = "waiting for the first message";
static void is(const char* what, const string& text, long long now, const char* a, const char* b, const char* c) {
    char got[daynight::kLines][daynight::kWidth];
    const char* const want[] = {a, b, c};
    memset(got, 'x', sizeof(got));
    daynight::lines(text.c_str(), now, got);
    for (int i = 0; i < daynight::kLines; ++i) {
        ++g_n;
        if (!memchr(got[i], 0, sizeof(got[i])) || strcmp(got[i], want[i]) || strlen(got[i]) >= 62) {
            ++g_fail;
            printf("FAIL %s, line %d:\n  got      \"%.95s\"\n  expected \"%s\"\n", what, i, got[i], want[i]);
        }
    }
}
// the day / night line alone, the other two without a message
static void day(const char* what, const string& rest, long long now, const char* want) {
    is(what, "C31 " + rest + "\n222 count=0 age_at=0 last=\n720 count=0 age_at=0 last=\nup=1\n", now, want, "Dimmer: no message yet", "Lights: no message yet");
}

int main() {
    is("no file", "", 100, kWait, kWait, kWait);
    is("no message yet", "C31 count=0 age_at=0 last=\n222 count=0 age_at=0 last=\n720 count=0 age_at=0 last=\nup=50\n", 100,
       "Day / night: no message yet", "Dimmer: no message yet", "Lights: no message yet");
    const string all = "C31 count=3 age_at=97 last=01\n222 count=12 age_at=40 last=7f\n720 count=250 age_at=99 last=0011223344556677\nup=99\n";
    is("all three", all, 100, "Day / night: day, 3 msg, 3 s ago", "Dimmer: 0x7f, 12 msg, 1 min ago", "Lights: 0x0011223344556677, 250 msg, 1 s ago");
    day("night", "count=1 age_at=10 last=02", 12, "Day / night: night, 1 msg, 2 s ago");
    day("no change", "count=1 age_at=10 last=00", 12, "Day / night: no change, 1 msg, 2 s ago");
    day("another value", "count=1 age_at=10 last=ff", 12, "Day / night: 0xff, 1 msg, 2 s ago");
    day("the first byte decides", "count=1 age_at=10 last=02ff01", 12, "Day / night: night, 1 msg, 2 s ago");
    day("another value, more bytes", "count=1 age_at=10 last=a1b2", 12, "Day / night: 0xa1, 1 msg, 2 s ago");
    day("a message without data", "count=2 age_at=10 last=", 12, "Day / night: empty, 2 msg, 2 s ago");
    day("59 s", "count=1 age_at=41 last=01", 100, "Day / night: day, 1 msg, 59 s ago");
    day("60 s", "count=1 age_at=40 last=01", 100, "Day / night: day, 1 msg, 1 min ago");
    day("4 min", "count=1 age_at=0 last=01", 299, "Day / night: day, 1 msg, 4 min ago");
    day("59 min", "count=1 age_at=1 last=01", 3600, "Day / night: day, 1 msg, 59 min ago");
    day("2 h", "count=1 age_at=1 last=01", 7201, "Day / night: day, 1 msg, 2 h ago");
    day("this second", "count=1 age_at=100 last=01", 100, "Day / night: day, 1 msg, just now");
    day("a time still to come", "count=1 age_at=5000 last=01", 100, "Day / night: day, 1 msg, just now");
    day("counts above 9999", "count=123456 age_at=90 last=01", 100, "Day / night: day, 123456 msg, 10 s ago");
    day("the longest count", "count=9999999999 age_at=90 last=01", 100, "Day / night: day, 9999999999 msg, 10 s ago");
    day("a count too long", "count=99999999999 age_at=90 last=01", 100, kWait);
    day("no count", "count= age_at=90 last=01", 100, kWait);
    day("a negative count", "count=-1 age_at=90 last=01", 100, kWait);
    day("half a byte", "count=1 age_at=90 last=0", 100, kWait);
    day("not hex", "count=1 age_at=90 last=0g", 100, kWait);
    day("upper case is not this file's", "count=1 age_at=90 last=FF", 100, kWait);
    is("more than 8 bytes: the first 8", "C31 count=1 age_at=90 last=" + string(400, '1') + "\n222 count=1 age_at=90 last=" + string(400, 'a') +
       "\n720 count=1 age_at=90 last=" + string(400, 'b') + "\n", 100, "Day / night: 0x11, 1 msg, 10 s ago", "Dimmer: 0xaaaaaaaaaaaaaaaa, 1 msg, 10 s ago",
       "Lights: 0xbbbbbbbbbbbbbbbb, 1 msg, 10 s ago");
    is("the longest lines fit", "C31 count=9999999999 age_at=1 last=00\n222 count=9999999999 age_at=1 last=0011223344556677\n720 count=9999999999 age_at=1 last=0011223344556677\n",
       3000000, "Day / night: no change, 9999999999 msg, 833 h ago", "Dimmer: 0x0011223344556677, 9999999999 msg, 833 h ago", "Lights: 0x0011223344556677, 9999999999 msg, 833 h ago");
    is("garbage", "\xff\xfe\n%s%n%s\nC31\n222count=1\n720 last=01 count=1 age_at=1\n", 100, kWait, kWait, kWait);
    is("another order", "up=9\n720 count=1 age_at=90 last=01\nC31 count=1 age_at=90 last=01\n", 100, "Day / night: day, 1 msg, 10 s ago", kWait, "Lights: 0x01, 1 msg, 10 s ago");
    // cut off anywhere: whole lines as in the whole file, the others wait
    const char* const whole[] = {"Day / night: day, 3 msg, 3 s ago", "Dimmer: 0x7f, 12 msg, 1 min ago", "Lights: 0x0011223344556677, 250 msg, 1 s ago"};
    const size_t end1 = all.find('\n') + 1, end2 = all.find('\n', end1) + 1, end3 = all.find('\n', end2) + 1;
    for (size_t n = 0; n <= all.size(); ++n)
        is("cut off", all.substr(0, n), 100, n >= end1 ? whole[0] : kWait, n >= end2 ? whole[1] : kWait, n >= end3 ? whole[2] : kWait);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
