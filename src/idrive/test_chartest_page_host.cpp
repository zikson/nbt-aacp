// Host test of chartest_page.hpp, the cluster character test's request and its line on iDrive's page.
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/idrive src/idrive/test_chartest_page_host.cpp -o /tmp/tct && /tmp/tct
#include "chartest_page.hpp"

static int g_fail = 0, g_n = 0;
static const char* const kIdle = "Shows 12 numbered lines on the cluster, 20 s each";
static void is(const char* what, const char* status, const char* want) {
    char got[96];
    chartest::label(status, got, sizeof(got));
    ++g_n;
    if (strcmp(got, want) || strlen(got) >= 62) { ++g_fail; printf("FAIL %s:\n  got      \"%s\"\n  expected \"%s\"\n", what, got, want); }
}
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

int main() {
    is("no file", "", kIdle);
    is("the first line", "state=running line=1 of=12 id=1 seconds=20\n", "Line 1 of 12 on the cluster (1)");
    is("the last line", "state=running line=12 of=12 id=C seconds=3\n", "Line 12 of 12 on the cluster (C)");
    is("no line break at the end", "state=running line=7 of=12 id=7 seconds=20", "Line 7 of 12 on the cluster (7)");
    is("done", "state=done\n", "Test finished");
    is("stopped", "state=stopped\n", "Test stopped");
    is("done, no line break", "state=done", "Test finished");
    is("done, more words", "state=done line=12 of=12\n", "Test finished");
    is("line 0", "state=running line=0 of=12 id=1 seconds=20\n", kIdle);
    is("line 13", "state=running line=13 of=12 id=1 seconds=20\n", kIdle);
    is("a long number", "state=running line=11111111111111111111 of=12 id=1 seconds=20\n", kIdle);
    is("a negative number", "state=running line=-1 of=12 id=1 seconds=20\n", kIdle);
    is("another number of lines", "state=running line=1 of=99 id=1 seconds=20\n", kIdle);
    is("a long id", "state=running line=1 of=12 id=12345 seconds=20\n", kIdle);
    is("no id", "state=running line=1 of=12 id= seconds=20\n", kIdle);
    is("an id that is no character", "state=running line=1 of=12 id=\x01 seconds=20\n", kIdle);
    is("an id outside ASCII", "state=running line=1 of=12 id=\xe9 seconds=20\n", kIdle);
    is("cut off after the state", "state=running", kIdle);
    is("cut off in the line", "state=running line=1 o", kIdle);
    is("cut off before the id", "state=running line=1 of=12 id=", kIdle);
    is("cut off in the state", "state=do", kIdle);
    is("a longer state", "state=doneish\n", kIdle);
    is("words of the second line do not count", "x\nstate=done\n", kIdle);
    is("a key inside a word", "xstate=done\n", kIdle);
    is("garbage", "\xff\xfe=%s%n line=\n\n", kIdle);
    char a[64], b[64];
    const int n = chartest::request(123456789012LL, a, sizeof(a));
    check("the request: two lines", !strcmp(a, "mode=chartest\nrun=123456789012\n") && n == (int)strlen(a));
    chartest::request(123456789013LL, b, sizeof(b));
    check("another press, another request", strcmp(a, b) != 0);
    check("the longest number fits", chartest::request(9223372036854775807LL, a, sizeof(a)) < (int)sizeof(a));
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
