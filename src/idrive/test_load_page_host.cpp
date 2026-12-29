// Host test of load_page.hpp, the two CPU load buttons and their lines on iDrive's page Cluster and car tests, and of their
// ids in the XML. All values are made up. From the repository's folder:
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/idrive src/idrive/test_load_page_host.cpp -o /tmp/tlo && /tmp/tlo
#include "load_page.hpp"
#include "settings.hpp"
#include <string>
using std::string;

static int g_fail = 0, g_n = 0;
static void check(const string& what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what.c_str()); } }
static void is(const char* what, const string& text, const loadpage::Last& l, long long now, const char* a, const char* b = "") {
    char got[loadpage::kLines][daynight::kWidth];
    const char* const want[] = {a, b};
    memset(got, 'x', sizeof(got));
    loadpage::lines(text.c_str(), l, now, got);
    for (int i = 0; i < loadpage::kLines; ++i) {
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
static string status(long long at, int want, const char* state, const char* values = "took=1003 threads=2 busy=95") {
    char b[200];
    snprintf(b, sizeof(b), "load at=%lld want=%d %s state=%s\n", at, want, values, state);
    return b;
}
static const char* const kStands = "{\"speedActual\":0}";
static const char* const kPark = "{\"gear\":3}\n";
static const char* const kOff = "{\"PDCStatus\":2}\n";
static loadpage::Car car(const char* speed = kStands, const char* gear = kPark, const char* pdc = kOff, bool camera = false, int call = 0) {
    const loadpage::Car c = {speed, gear, pdc, camera, call};
    return c;
}

// one press with everything else allowed, with want 1 and 5: refused with this text, nothing started, the text for 5 s
static void refuses(const char* what, const loadpage::Car& c, int why, const char* text, const string& st = "") {
    for (int want = 1; want <= 5; want += 4) {
        loadpage::Last l = {loadpage::kNone, 0, 0, true};
        check(what, !loadpage::press(l, want, c, st.c_str(), 500000) && l.what == why && !l.started && l.at == 500000);
        is(what, st, l, 500000, text);
        is(what, st, l, 504999, text);
        char got[loadpage::kLines][daynight::kWidth];
        loadpage::lines(st.c_str(), l, 505000, got);
        check(string(what) + ": then not any more", strcmp(got[0], text) != 0);
        // and the press after it, with nothing in its way, starts
        check(string(what) + ": no wait after it", loadpage::press(l, want, car(), "", 500400) && l.started == 500400);
    }
}

int main() {
    using namespace loadpage;
    const char* const idle = "Car parked, music on: does it stutter? 1 s first";
    const char* const none = "No word from the load program";
    const char* const bad = "Status not understood";
    const char* const d2 = "2 threads, 95 % busy. Times in load-test.log";
    const char* const gone = "Gear or parking assistant changed, or not known";

    // the states, without a press (iDrive started again)
    const Last fresh = {kNone, 0, 0, false};
    is("never pressed", "", fresh, 100000, idle);
    is("running", status(100, 1, "running", "took=0 threads=0 busy=0"), fresh, 100200, "CPU load 1 s is running");
    is("running, 3 s old", status(100, 1, "running"), fresh, 103999, "CPU load 1 s is running");
    is("running, older", status(100, 1, "running"), fresh, 104000, none);
    is("5 running, 7 s old", status(100, 5, "running"), fresh, 107999, "CPU load 5 s is running");
    is("5 running, older", status(100, 5, "running"), fresh, 108000, none);
    is("done", status(100, 1, "done"), fresh, 100500, "CPU load 1 s: done, just now", d2);
    is("5 done", status(100, 5, "done"), fresh, 130000, "CPU load 5 s: done, 30 s ago", d2);
    is("done, one thread", status(100, 5, "done", "took=5000 threads=1 busy=7"), fresh, 220000, "CPU load 5 s: done, 2 min ago",
       "1 threads, 7 % busy. Times in load-test.log");
    is("done, its processor time not known", status(100, 1, "done", "took=1000 threads=2 busy=0"), fresh, 101000,
       "CPU load 1 s: done, 1 s ago", "Times in load-test.log");
    is("stopped", status(100, 5, "stopped", "took=2390 threads=2 busy=95"), fresh, 101000,
       "CPU load 5 s: ended after 2.3 s, 1 s ago", gone);
    is("stopped at the start", status(100, 1, "stopped", "took=0 threads=0 busy=0"), fresh, 100000,
       "CPU load 1 s: ended after 0.0 s, just now", gone);
    is("failed", status(100, 1, "failed"), fresh, 101000, "CPU load 1 s: failed, 1 s ago", "See load-test.log");
    is("another state", status(100, 1, "other"), fresh, 101000, bad);
    is("the longest", status(1, 5, "stopped", "took=9999999999 threads=9999999999 busy=9999999999"), fresh, 3500000,
       "CPU load 5 s: ended after 9999999.9 s, 58 min ago", gone);
    is("the longest done", status(0, 5, "done", "took=1 threads=99 busy=100"), fresh, 9999999999000LL,
       "CPU load 5 s: done, 2777777 h ago", "99 threads, 100 % busy. Times in load-test.log");
    is("a time still to come", status(200, 1, "done"), fresh, 100000, "CPU load 1 s: done, just now", d2);

    // broken and cut lines: not understood, and nothing is started on them
    const string good = status(100, 1, "done");
    std::string broken[] = {"\xff\xfe%s%n\nload \n", status(10000000000LL, 1, "done"), status(100, 2, "done"), status(100, 0, "done"),
        status(100, 1, "done", "took=-1 threads=2 busy=95"), status(100, 1, "done", "took=1.5 threads=2 busy=95"), status(100, 1, ""),
        status(100, 1, "runningrunning"), status(100, 1, "done", "took=1 threads=2"), status(100, 1, "done x=1"), " " + good,
        "crypto at=100 took=1 today=1 table=1 sse2=1 aes=1 state=done\n", "\n"};
    for (size_t i = 1; i < good.size() + sizeof(broken) / sizeof(broken[0]); ++i) {
        const string b = i < good.size() ? good.substr(0, i) : broken[i - good.size()];
        is("damaged", b, fresh, 101000, bad);
        for (int want = 1; want <= 5; want += 4) {
            Last l = {kNone, 0, 0, true};
            check("damaged: none started", !press(l, want, car(), b.c_str(), 900000) && l.what == kOdd && !l.started);
        }
    }
    is("a run's line too, five as one", status(100, 5, "done"), fresh, 100500, "CPU load 5 s: done, just now", d2);

    // every refusal, with both buttons
    const char* const speed = "Not started: the car's speed is not known";
    const char* const stand = "Only with the car standing";
    const char* const gear0 = "Not started: the gear is not known";
    const char* const pdc0 = "Not started: parking assistant on or off is not known";
    const char* const cam = "Not with the parking assistant or a camera on";
    refuses("no speed yet", car(""), kNoSpeed, speed);
    refuses("iDrive's error for the speed", car("{\"error\":400}"), kNoSpeed, speed);
    refuses("the speed not a number", car("{\"speedActual\":null}"), kNoSpeed, speed);
    refuses("a damaged 0", car("{\"speedActual\":0"), kNoSpeed, speed);
    refuses("slowly", car("{\"speedActual\":0.4}"), kDriving, stand);
    refuses("driving", car("{\"speedActual\":57}"), kDriving, stand);
    refuses("backwards", car("{\"speedActual\":-1}"), kDriving, stand);
    refuses("no gear yet", car(kStands, ""), kNoGear, gear0);
    refuses("a manual gearbox's 15", car(kStands, "{\"gear\":15}\n"), kNoGear, gear0);
    refuses("gear 0", car(kStands, "{\"gear\":0}\n"), kNoGear, gear0);
    refuses("gear 4", car(kStands, "{\"gear\":4}\n"), kNoGear, gear0);
    refuses("iDrive's error for the gear", car(kStands, "{\"error\":2}\n"), kNoGear, gear0);
    refuses("a gear without a number", car(kStands, "{\"gear\":}\n"), kNoGear, gear0);
    static const int gears[] = {1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};   // N, R, D
    for (size_t i = 0; i < sizeof(gears) / sizeof(gears[0]); ++i) {
        char g[32];
        snprintf(g, sizeof(g), "{\"gear\":%d}\n", gears[i]);
        refuses(g, car(kStands, g), kNotPark, "Only in P");
    }
    refuses("rolling in D: the speed's text", car("{\"speedActual\":3}", "{\"gear\":5}\n"), kDriving, stand);
    refuses("in D with the parking assistant on: the gear's text", car(kStands, "{\"gear\":5}\n", "{\"PDCStatus\":1}\n"), kNotPark, "Only in P");
    refuses("the parking assistant not known", car(kStands, kPark, ""), kNoPdc, pdc0);
    refuses("iDrive's error for it", car(kStands, kPark, "{\"error\":2}\n"), kNoPdc, pdc0);
    refuses("a value of it never seen", car(kStands, kPark, "{\"PDCStatus\":0}\n"), kNoPdc, pdc0);
    refuses("the parking assistant on", car(kStands, kPark, "{\"PDCStatus\":1}\n"), kPdc, cam);
    refuses("the side cameras", car(kStands, kPark, "{\"PDCStatus\":100}\n"), kPdc, cam);
    refuses("a camera display opened, the value not yet", car(kStands, kPark, kOff, true), kPdc, cam);
    refuses("a call", car(kStands, kPark, kOff, false, 1), kCall, "Not during a call");
    refuses("a call not known", car(kStands, kPark, kOff, false, -1), kNoCall, "Not started: whether a call is on is not known");
    refuses("damaged status", car(), kOdd, "Not started: status not understood", "load at=1\n");
    refuses("one runs, iDrive started since", car(), kBusy, "Not started: one is running", status(499, 1, "running"));
    refuses("the last one just over, iDrive started since", car(), kSoon, "Wait 10 s between two runs", status(491, 1, "done"));
    check("the car comes before all else", refusal(fresh, 5, car("", "", "", true, 1), "x", 0) == kNoSpeed);

    // the presses: 1 s first, 10 s between two
    Last l = fresh;
    check("5 s first: not", !press(l, 5, car(), "", 200000) && l.what == kFirst && !l.started);
    is("says so", "", l, 200100, "First the 1 s run");
    is("for 5 s", "", l, 205000, idle);
    check("1 s", press(l, 1, car(), "", 200500) && l.started == 200500 && l.what == kStarted);
    is("just pressed", "", l, 200600, "Starting");
    is("nothing after 4 s", "", l, 204500, none);
    is("a line not understood", "nonsense\n", l, 200600, "Starting");
    is("still not after 4 s", "nonsense\n", l, 204500, bad);
    is("written in the press's own second", status(200, 1, "running"), l, 200900, "CPU load 1 s is running");
    check("none while one runs", !press(l, 1, car(), status(200, 1, "running").c_str(), 201000) && l.what == kBusy && l.started == 200500);
    check("nor 5 s", !press(l, 5, car(), status(200, 1, "running").c_str(), 201400) && l.what == kBusy);
    is("its outcome", status(201, 1, "done"), l, 206400, "CPU load 1 s: done, 5 s ago", d2);
    check("again too soon", !press(l, 1, car(), status(201, 1, "done").c_str(), 210499) && l.what == kSoon && l.started == 200500);
    is("says it", status(201, 1, "done"), l, 210600, "Wait 10 s between two runs");
    is("then the outcome again", status(201, 1, "done"), l, 215499, "CPU load 1 s: done, 14 s ago", d2);
    check("10 s after the start, not yet after its end", !press(l, 5, car(), status(201, 1, "done").c_str(), 210999) && l.what == kSoon);
    check("10 s after its end: 5 s", press(l, 5, car(), status(201, 1, "done").c_str(), 211000) && l.started == 211000 && l.one);
    is("the run before's line", status(201, 1, "done"), l, 211100, "Starting");
    is("only the old line after 4 s", status(201, 1, "done"), l, 215000, none);
    check("5 s over: 10 s from then on", !press(l, 5, car(), status(216, 5, "done").c_str(), 225999) && l.what == kSoon);
    check("another 5 s, though its line is all there is", press(l, 5, car(), status(216, 5, "done").c_str(), 226000));
    check("stopped: the 1 s run still counts", press(l, 5, car(), status(228, 5, "stopped").c_str(), 240000));
    check("nothing came of it: another", press(l, 5, car(), "", 250000));
    check("one that was killed blocks for 10 s", !press(l, 1, car(), status(250, 5, "running").c_str(), 259999) && l.what == kSoon);
    check("no longer", press(l, 1, car(), status(250, 5, "running").c_str(), 260000));

    // which end of a "1 s" opens "5 s"
    static const struct { int want; const char* state; bool opens; } ends[] = {{1, "done", true}, {1, "stopped", false}, {1, "failed", false},
        {1, "running", false}, {5, "done", false}, {5, "stopped", false}, {1, "other", false}};
    for (size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); ++i) {
        Last m = fresh;   // iDrive started again: only the file is left
        const bool ok = press(m, 5, car(), status(100, ends[i].want, ends[i].state).c_str(), 300000);
        check(string("5 s after ") + ends[i].state, ok == ends[i].opens && m.one == ends[i].opens && (ok || m.what == kFirst));
    }
    {   // a refused press remembers it too
        Last m = fresh;
        check("moving", !press(m, 5, car("{\"speedActual\":9}"), status(100, 1, "done").c_str(), 300000) && m.what == kDriving && m.one);
    }

    // clock edges
    Last e = fresh;
    check("uptime 0", press(e, 1, car(), "", 1) && e.started == 1);
    check("9.999 s", !press(e, 1, car(), "", 10000));
    check("10 s", press(e, 1, car(), "", 10001));
    Last f = fresh;
    check("a line's time still to come: not", !press(f, 1, car(), status(400, 1, "done").c_str(), 300000) && f.what == kSoon);
    check("a running one's too", !press(f, 1, car(), status(400, 1, "running").c_str(), 300000) && f.what == kBusy);

    // nothing started
    Last m = fresh;
    check("allowed", press(m, 1, car(), "", 400000));
    notStarted(m, kMissing);
    is("not there", "", m, 400100, "Not in this package");
    is("stays", good, m, 500000, "Not in this package");
    check("no wait after it", press(m, 1, car(), "", 400500));
    notStarted(m, kNotStarted);
    is("could not be started", "", m, 400600, "The load program could not be started");

    check("the files", !strcmp(kStatus, "/fs/ram3/nbt-aa-loadtest") && !strcmp(kLog, "/fs/ram3/nbt-loadtest.log") &&
                       !strcmp(kProgram, "nbt_loadtest") && !strcmp(kGear, "/fs/ram3/nbt-aa-gear"));

    // the ids: each once in the XML, none of a box
    string xml;
    if (FILE* x = fopen("src/idrive/NbtAndroidAuto.xml", "r")) {
        char b[4096];
        for (size_t k; (k = fread(b, 1, sizeof(b), x)) > 0;) xml.append(b, k);
        fclose(x);
    }
    static const char* const ids[] = {"4519", "4520", "4521", "4522", "5038", "5039", "6103", "6104", "6105", "6106"};
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        check(ids[i], count(xml, string(" id=\"") + ids[i] + "\"") == 1);
        for (int k = 0; k < settings::kBoxCount; ++k)
            check("no box has it", settings::kBoxes[k].action != (unsigned)atoi(ids[i]) && settings::kBoxes[k].model != (unsigned)atoi(ids[i]));
    }
    check("the 1 s button", count(xml, "<button id=\"4519\" action=\"4520\" model=\"6103\"") == 1 && count(xml, "<raAction id=\"4520\"/>") == 1);
    check("the 5 s button", count(xml, "<button id=\"4521\" action=\"4522\" model=\"6104\"") == 1 && count(xml, "<raAction id=\"4522\"/>") == 1);
    check("their texts", count(xml, "<textIdModel id=\"6103\" textId=\"315\"") == 1 && count(xml, "textId=\"315\"") == 1 &&
                         count(xml, "<textIdModel id=\"6104\" textId=\"316\"") == 1 && count(xml, "textId=\"316\"") == 1);
    check("the lines", count(xml, "<label id=\"5038\" model=\"6105\"") == 1 && count(xml, "<label id=\"5039\" model=\"6106\"") == 1);
    check("the lines' models", count(xml, "<raDataModel id=\"6105\"/>") == 1 && count(xml, "<raDataModel id=\"6106\"/>") == 1);
    check("the first line's text before the plugin's", count(xml, string("model=\"6105\" text=\"") + idle + "\"") == 1);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
