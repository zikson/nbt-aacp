// Host test of diag_page.hpp, the diagnostic read test's button and lines on iDrive's page Cluster and car tests, against
// nbt_knob's own files (diag_read.hpp), and of its ids in the XML. All values are made up. From the repository's folder:
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/idrive -Isrc/android_auto/knob -Isrc/android_auto/knob/ref src/idrive/test_diag_page_host.cpp -o /tmp/tdp && /tmp/tdp
#include "diag_page.hpp"
#include "settings.hpp"
#include "diag_read.hpp"
using std::string;

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void is(const char* what, const string& text, const diagpage::Last& l, long long now, const char* a, const char* b = "") {
    char got[diagpage::kLines][daynight::kWidth];
    const char* const want[] = {a, b};
    memset(got, 'x', sizeof(got));
    diagpage::lines(text.c_str(), l, now, got);
    for (int i = 0; i < diagpage::kLines; ++i) {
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
static string bytes(const char* h) { string s; unsigned x; for (; h[0] && h[1]; h += 2) { sscanf(h, "%2x", &x); s += (char)x; } return s; }

int main() {
    using namespace diagpage;
    // the guard
    check("standing", speed("{\"speedActual\":0}") == kStanding && speed("{\"speedActual\": 0.0 }") == kStanding && speed("{\"speedActual\":0,\"unit\":1}") == kStanding);
    check("moving", speed("{\"speedActual\":1}") == kMoving && speed("{\"speedActual\":0.4}") == kMoving && speed("{\"speedActual\":-1}") == kMoving && speed("{\"speedActual\":120}") == kMoving);
    static const char* const unknown[] = {"", "{\"error\":400}", "0", "{\"speedActual\":}", "{\"speedActual\":null}", "{\"speedActual\":\"0\"}",
                                          "{\"speedActual\":0", "{\"speedActual\":-}", "{\"speedActual\":nan}", "{\"speedDisplay\":0}", "{\"speedActual\":0x}"};
    for (size_t i = 0; i < sizeof(unknown) / sizeof(unknown[0]); ++i) check(unknown[i], speed(unknown[i]) == kUnknown);

    // the press
    const char* const stands = "{\"speedActual\":0}";
    const char* const idle = "Stand still first. Reads once, changes nothing";
    Last l = {kNone, 0, 0};
    is("never pressed", "", l, 100000, idle);
    check("speed never came: nothing written", !press(l, "", 100000) && !l.written);
    is("says so", "", l, 100100, "Not sent: the car's speed is not known");
    check("moving: nothing written", !press(l, "{\"speedActual\":3}", 101000) && !l.written);
    is("says so", "", l, 101100, "Not sent: the car is moving");
    check("standing: the request", press(l, stands, 102000) && l.written == 102000);
    check("again within 10 s: not", !press(l, stands, 111999) && l.written == 102000);
    is("says so", "", l, 112100, "Not sent: wait 10 s between two tests");
    check("10 s later: another", press(l, stands, 112000) && l.written == 112000);
    is("just written", "", l, 112100, "Waiting for nbt_knob");
    is("nobody takes it", "", l, 116000, "No word from nbt_knob, see knob.log");
    l.what = kNotWritten;
    is("not written", "", l, 112100, "Not sent: the request could not be written");
    l.what = kWritten;

    // the request: the press and nothing else, as nbt_knob reads it
    char req[40];
    const int n = request(l.written, req, sizeof(req));
    check("the request", !strcmp(req, "press=112000\n") && n == (int)strlen(req));
    diagread::Exchange e;
    long long at = 0;
    check("nbt_knob takes it", diagread::judge(e, req, 112020, at) == diagread::kGo && at == 112000);
    check("the same files", !strcmp(kStatus, "/fs/ram3/nbt-aa-diagread") && !strcmp(kRequest, "/fs/ram3/nbt-aa-diagread-press"));

    // nbt_knob's status files
    diagread::begin(e, at, 0x2222, 0x1111, 112020);
    is("sent", diagread::status(e), l, 113000, "Sent, waiting for the answer");
    const diagread::Exchange open = e;
    #define ENDS(state, nrc, hex) e = open; e.code = nrc; diagread::finish(e, diagread::state, bytes(hex), 112320)
    ENDS(kAnswer, 0, "f06371010f0b12000662f150010aff");
    is("the answer", diagread::status(e), l, 116000, "Answer after 300 ms, 4 s ago", "62 F1 50 01 0A FF");
    const string good = diagread::status(e);
    ENDS(kAnswer, 0, "f06371010f0b12001062f150000102030405060708090a0b0c");
    is("a longer one", diagread::status(e), l, 116000, "Answer after 300 ms, 4 s ago", "62 F1 50 00 01 02 03 04 05 06 07 08 09 0A .. 16 bytes");
    ENDS(kRefused, 0x22, "f0637f3122");
    is("refused", diagread::status(e), l, 116000, "The gateway refused it, code 22, 4 s ago", "F0 63 7F 31 22");
    ENDS(kNegative, 0x31, "f06371010f0b1200037f2231");
    is("the unit's no", diagread::status(e), l, 116000, "The engine unit refused it, code 31, 4 s ago", "F0 63 71 01 0F 0B 12 00 03 7F 22 31");
    ENDS(kMalformed, 0, "f063");
    is("not understood", diagread::status(e), l, 116000, "Answer not understood, 4 s ago", "F0 63");
    ENDS(kBusError, 0, "05");
    is("a MOST error", diagread::status(e), l, 116000, "Error from the gateway's MOST function, 4 s ago", "05");
    ENDS(kNoAnswer, 0, "");
    is("no answer", diagread::status(e), l, 116000, "Sent, no answer within 2 s, 4 s ago");
    ENDS(kPendingNoAnswer, 0x78, "");
    is("not ready, nothing", diagread::status(e), l, 116000, "Not ready, then no answer within 5 s, 4 s ago");
    ENDS(kNoRoute, 0, "");
    is("no route", diagread::status(e), l, 116000, "Not sent: no route to the gateway, 4 s ago");
    ENDS(kSendFailed, 0, "");
    is("send failed", diagread::status(e), l, 116000, "Not sent: the send failed, 4 s ago");
    e = open; e.state = diagread::kPending;
    is("not ready", diagread::status(e), l, 113000, "The unit is not ready yet, waiting");
    for (int s = diagread::kNoRoute; s < diagread::kStates; ++s) {   // no state without words of its own
        char got[kLines][daynight::kWidth];
        e = open; e.state = (diagread::State)s;
        if (s == diagread::kAnswer) e.bytes = string(12, 'a');
        lines(diagread::status(e).c_str(), l, 113000, got);
        check(diagread::word(s), strcmp(got[0], "Status not understood") != 0 && got[0][0]);
    }

    Last none = {kNone, 0, 0};   // iDrive started again: the last outcome stays
    is("a press before iDrive's start", good, none, 3600000 + 112320, "Answer after 300 ms, 1 h ago", "62 F1 50 01 0A FF");
    press(l, "{\"speedActual\":5}", 130000);
    is("a press that was not allowed is shown, not the old answer", good, l, 130100, "Not sent: the car is moving");
    press(l, stands, 131000);
    is("a new press, the old status", good, l, 131500, "Waiting for nbt_knob");
    is("not taken by nbt_knob, too soon", "diag press=112000 ignored=131000 code=0 took=1 len=0 age_at=112 state=no-answer answer=\n", l, 131500,
       "Not sent: wait 10 s between two tests");
    for (size_t i = 0; i < good.size(); ++i) is("cut off", good.substr(0, i), none, 113000, idle);
    is("garbage", "\xff\xfe%s%n\ndiag \n", none, 113000, idle);
    is("another state", "diag press=1 ignored=0 code=0 took=1 len=0 age_at=1 state=other answer=\n", none, 113000, "Status not understood");
    is("the longest", "diag press=1 ignored=0 code=0 took=9999999999 len=4096 age_at=1 state=answer answer=" + string(128, 'f') + "\n", none, 3600000,
       "Answer after 9999999999 ms, 59 min ago", "FF FF FF FF FF FF FF FF FF FF FF FF FF FF .. 4096 bytes");

    // the ids: each once in the XML, none of a box
    string xml;
    if (FILE* f = fopen("src/idrive/NbtAndroidAuto.xml", "r")) {
        char b[4096];
        for (size_t k; (k = fread(b, 1, sizeof(b), f)) > 0;) xml.append(b, k);
        fclose(f);
    }
    static const char* const ids[] = {"4490", "4491", "5027", "5028", "6077", "6087", "6088"};
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        check(ids[i], count(xml, string(" id=\"") + ids[i] + "\"") == 1);
        for (int k = 0; k < settings::kBoxCount; ++k)
            check("no box has it", settings::kBoxes[k].action != (unsigned)atoi(ids[i]) && settings::kBoxes[k].model != (unsigned)atoi(ids[i]));
    }
    check("the button", count(xml, "<button id=\"4490\" action=\"4491\" model=\"6077\"") == 1 && count(xml, "<raAction id=\"4491\"/>") == 1);
    check("the lines", count(xml, "<label id=\"5027\" model=\"6087\"") == 1 && count(xml, "<label id=\"5028\" model=\"6088\"") == 1);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
