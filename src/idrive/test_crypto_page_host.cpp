// Host test of crypto_page.hpp, the encryption speed test's button and lines on iDrive's page Cluster and car tests, and of
// its ids in the XML. All values are made up. From the repository's folder:
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/idrive src/idrive/test_crypto_page_host.cpp -o /tmp/tcr && /tmp/tcr
#include "crypto_page.hpp"
#include "settings.hpp"
#include <string>
using std::string;

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void is(const char* what, const string& text, const cryptopage::Last& l, long long now, const char* a, const char* b = "") {
    char got[cryptopage::kLines][daynight::kWidth];
    const char* const want[] = {a, b};
    memset(got, 'x', sizeof(got));
    cryptopage::lines(text.c_str(), l, now, got);
    for (int i = 0; i < cryptopage::kLines; ++i) {
        ++g_n;
        if (!memchr(got[i], 0, sizeof(got[i])) || strcmp(got[i], want[i]) || strlen(got[i]) >= 62) {
            ++g_fail;
            printf("FAIL %s, line %d:\n  got      \"%.95s\"\n  expected \"%s\"\n", what, i, got[i], want[i]);
        }
    }
}
static size_t count(const string& text, const string& what) {
    size_t n = 0;
    for (size_t p = text.find(what); p != string::npos; p = text.find(what, p + 1)) ++n;
    return n;
}
static string status(long long at, const char* state, const char* values = "today=3254 table=2601 sse2=2300 aes=920") {
    char b[200];
    snprintf(b, sizeof(b), "crypto at=%lld took=4980 %s state=%s\n", at, values, state);
    return b;
}

int main() {
    using namespace cryptopage;
    const char* const idle = "Best parked, without a phone. Takes about 5 s";
    const char* const wait = "Wait 10 s between two tests";
    const char* const none = "No word from the test program";
    const char* const bad = "Status not understood";
    const char* const l1 = "Now 325.4, table 260.1, SSE2 230.0";

    // the states, without a press (iDrive started again)
    const Last fresh = {kNone, 0, 0};
    is("never pressed", "", fresh, 100000, idle);
    is("running", status(100, "running"), fresh, 101000, "Running");
    is("running, 30 s old", status(100, "running"), fresh, 130999, "Running");
    is("running, older", status(100, "running"), fresh, 131000, none);
    is("done", status(100, "done"), fresh, 100500, l1, "cycles per byte, AES alone 92.0, just now");
    is("done, later", status(100, "done"), fresh, 220000, l1, "cycles per byte, AES alone 92.0, 2 min ago");
    is("small values", status(100, "done", "today=5 table=0 sse2=10 aes=1"), fresh, 104000,
       "Now 0.5, table 0.0, SSE2 1.0", "cycles per byte, AES alone 0.1, 4 s ago");
    is("wrong", status(100, "wrong"), fresh, 101000, "A version decrypted wrongly, see crypto-test.log");
    is("failed", status(100, "failed"), fresh, 101000, "The test failed, see crypto-test.log");
    is("another state", status(100, "other"), fresh, 101000, bad);
    is("the longest", status(1, "done", "today=9999999999 table=9999999999 sse2=9999999999 aes=9999999999"), fresh, 3500000,
       "Now 999999999.9, table 999999999.9, SSE2 999999999.9", "cycles per byte, AES alone 999999999.9, 58 min ago");
    is("the oldest", status(0, "done"), fresh, 9999999999000LL, l1, "cycles per byte, AES alone 92.0, 2777777 h ago");

    // broken and cut lines
    const string good = status(100, "done");
    for (size_t i = 1; i < good.size(); ++i) is("cut off", good.substr(0, i), fresh, 101000, bad);
    is("garbage", "\xff\xfe%s%n\ncrypto \n", fresh, 101000, bad);
    is("11 digits", status(100, "done", "today=10000000000 table=1 sse2=1 aes=1"), fresh, 101000, bad);
    is("a negative value", status(100, "done", "today=-1 table=1 sse2=1 aes=1"), fresh, 101000, bad);
    is("a fraction", status(100, "done", "today=1.5 table=1 sse2=1 aes=1"), fresh, 101000, bad);
    is("no state", status(100, ""), fresh, 101000, bad);
    is("a long state", status(100, "runningrunning"), fresh, 101000, bad);
    is("a key missing", status(100, "done", "today=1 table=1 sse2=1"), fresh, 101000, bad);
    is("something after the state", status(100, "done x=1"), fresh, 101000, bad);

    // the press and the guard
    Last l = {kNone, 0, 0};
    check("the first press", press(l, "", 200500) && l.started == 200500);
    is("just pressed", "", l, 200600, "Starting");
    is("the run before's line", good, l, 204499, "Starting");
    is("nothing after 4 s", "", l, 204500, none);
    is("only the old line after 4 s", good, l, 204500, none);
    is("a line not understood", "nonsense\n", l, 200600, "Starting");
    is("still not after 4 s", "nonsense\n", l, 204500, bad);
    is("written in the press's own second", status(200, "running"), l, 200900, "Running");
    is("its outcome", status(205, "done"), l, 205100, l1, "cycles per byte, AES alone 92.0, just now");
    check("again within 10 s: not", !press(l, "", 210499) && l.started == 200500 && l.what == kSoon);
    is("says so", status(205, "done"), l, 210600, wait);
    is("for 5 s", status(205, "done"), l, 215498, wait);
    is("then the outcome again", status(205, "done"), l, 215499, l1, "cycles per byte, AES alone 92.0, 10 s ago");
    check("10 s later: another", press(l, status(205, "done").c_str(), 215600) && l.started == 215600);
    check("none while one runs", !press(l, status(216, "running").c_str(), 216000) && l.what == kBusy && l.started == 215600);
    is("shows that it runs", status(216, "running"), l, 216100, "Running");
    check("none while it runs, later", !press(l, status(216, "running").c_str(), 246999) && l.what == kBusy);
    check("a running line older than 30 s blocks nothing", press(l, status(216, "running").c_str(), 247000) && l.started == 247000);
    Last other = {kNone, 0, 0};
    check("a run from before iDrive's start blocks too", !press(other, status(300, "running").c_str(), 301000) && !other.started);
    check("a damaged line blocks nothing", press(other, "crypto at=300 state=running\n", 301000));

    // nothing started
    Last m = {kNone, 0, 0};
    check("allowed", press(m, "", 400000));
    notStarted(m, kMissing);
    is("not there", "", m, 400100, "Not in this package");
    is("stays", good, m, 500000, "Not in this package");
    check("no wait after it", press(m, "", 400500));
    notStarted(m, kNotStarted);
    is("could not be started", "", m, 400600, "The test program could not be started");

    check("the files", !strcmp(kStatus, "/fs/ram3/nbt-aa-cryptotest") && !strcmp(kLog, "/fs/ram3/nbt-cryptotest.log") &&
                       !strcmp(kProgram, "nbt_cryptotest"));

    // the ids: each once in the XML, none of a box
    string xml;
    if (FILE* f = fopen("src/idrive/NbtAndroidAuto.xml", "r")) {
        char b[4096];
        for (size_t k; (k = fread(b, 1, sizeof(b), f)) > 0;) xml.append(b, k);
        fclose(f);
    }
    static const char* const ids[] = {"4510", "4511", "5036", "5037", "6096", "6098", "6102"};
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        check(ids[i], count(xml, string(" id=\"") + ids[i] + "\"") == 1);
        for (int k = 0; k < settings::kBoxCount; ++k)
            check("no box has it", settings::kBoxes[k].action != (unsigned)atoi(ids[i]) && settings::kBoxes[k].model != (unsigned)atoi(ids[i]));
    }
    check("the button", count(xml, "<button id=\"4510\" action=\"4511\" model=\"6096\"") == 1 && count(xml, "<raAction id=\"4511\"/>") == 1);
    check("its text", count(xml, "<textIdModel id=\"6096\" textId=\"312\"") == 1 && count(xml, "textId=\"312\"") == 1);
    check("the lines", count(xml, "<label id=\"5036\" model=\"6098\"") == 1 && count(xml, "<label id=\"5037\" model=\"6102\"") == 1);
    check("the lines' models", count(xml, "<raDataModel id=\"6098\"/>") == 1 && count(xml, "<raDataModel id=\"6102\"/>") == 1);
    check("the first line's text before the plugin's", count(xml, string("model=\"6098\" text=\"") + idle + "\"") == 1);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
