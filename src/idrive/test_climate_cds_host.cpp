// Host test of climate_cds.hpp: the plugin's part of "Log the car's climate messages". All values are made up.
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/idrive src/idrive/test_climate_cds_host.cpp -o /tmp/tcc && /tmp/tcc
#include <string>
#include "climate_cds.hpp"
using std::string;
using namespace climate;

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void eq(const char* what, const string& got, const string& want) {
    ++g_n;
    if (got == want) return;
    ++g_fail;
    printf("FAIL %s:\n  got      \"%s\"\n  expected \"%s\"\n", what, got.c_str(), want.c_str());
}
static string text(Feed& f) { const string s(f.buf, f.n); f.n = 0; return s; }

static void guard() {
    Guard g;
    memset(&g, 0, sizeof(g));
    // never ticked: nothing, at any time
    bool quiet = true;
    for (long long t = 0; t < 100000; t += 1000) quiet = quiet && step(g, false, false, t) == kNothing && !subscribed(g);
    check("never ticked: nothing is asked for, no file touched", quiet && g.state == kIdle);
    // ticked while it runs
    check("ticked: ask", step(g, true, false, 200000) == kSubscribe && g.state == kTry && subscribed(g));
    check("while they are being asked for the file stays", step(g, true, true, 900000) == kNothing && g.state == kTry);
    asked(g, 900000);
    check("not yet", step(g, true, true, 900000 + kGuardMs - 1) == kNothing);
    check("then the file goes", step(g, true, true, 900000 + kGuardMs) == kRemoveFile && g.state == kRuns);
    check("once", step(g, true, false, 990000) == kNothing);
    check("unticked: still asked for", step(g, false, false, 991000) == kNothing && subscribed(g));
    check("ticked again: not asked for twice", step(g, true, false, 992000) == kNothing && g.state == kRuns);
    // unticked within the guard's time: the file goes in its time all the same
    memset(&g, 0, sizeof(g));
    check("ticked at the start, no file: ask", step(g, true, false, 5000) == kSubscribe);
    asked(g, 5000);
    check("unticked: the file stays", step(g, false, true, 6000) == kNothing && g.state == kTry);
    check("and goes", step(g, false, true, 5000 + kGuardMs) == kRemoveFile);
    // the last try did not finish
    memset(&g, 0, sizeof(g));
    check("the file at the start: blocked, said once", step(g, true, true, 5000) == kSayBlocked && g.state == kBlocked);
    quiet = true;
    for (long long t = 6000; t < 100000; t += 1000) quiet = quiet && step(g, true, true, t) == kNothing && !subscribed(g);
    check("nothing is asked for while it stays ticked", quiet);
    check("unticked: the file goes", step(g, false, true, 100000) == kRemoveOld && g.state == kIdle);
    check("ticked: ask again", step(g, true, false, 101000) == kSubscribe);
    // the same without unticking it: the next start is blocked again
    memset(&g, 0, sizeof(g));
    check("not ticked at the start, an old file: it goes", step(g, false, true, 5000) == kRemoveOld && g.state == kIdle && !subscribed(g));
    // the file could not be written (the plugin sets the state)
    g.state = kNoFile;
    check("no file, no asking", step(g, true, false, 7000) == kNothing && !subscribed(g));
    check("unticked: nothing to remove", step(g, false, false, 8000) == kNothing && g.state == kIdle);
    check("ticked: tried again", step(g, true, false, 9000) == kSubscribe);
}

int main() {
    guard();
    static Feed f;
    memset(&f, 0, sizeof(f));
    check("eleven names, each once, not the trip values' own", kNames == 11 && !strcmp(kName[10], "sensors.temperatureInterior"));
    bool twice = false;
    for (int i = 0; i < kNames; ++i) for (int j = 0; j < i; ++j) twice = twice || !strcmp(kName[i], kName[j]);
    check("no name twice", !twice);
    begin(f, "2001-02-03 04:05:06", 5007);
    eq("ticked", text(f), "[climate] car data on, 2001-02-03 04:05:06, up 5.007\n");
    take(f, 4, "{\"ACCompressor\":1}", true, 6012);
    eq("a value", text(f), "6.012 CDS climate.ACCompressor = '{\"ACCompressor\":1}'\n");
    take(f, 4, "{\"ACCompressor\":1}", true, 7000);
    check("the same again: counted, not logged", !f.n && f.values == 2 && names(f) == 1);
    take(f, 4, "{\"ACCompressor\":0}", true, 8000);
    take(f, 4, "{\"ACCompressor\":1}", true, 9000);
    eq("another, and back", text(f), "8.000 CDS climate.ACCompressor = '{\"ACCompressor\":0}'\n9.000 CDS climate.ACCompressor = '{\"ACCompressor\":1}'\n");
    take(f, 9, "{\"error\":400}", true, 9100);
    eq("a name iDrive does not have: logged", text(f), "9.100 CDS controls.defrostRear = '{\"error\":400}'\n");
    check("not counted", names(f) == 1 && f.values == 4);
    take(f, 0, "a\nb\x80'\t", true, 9200);
    eq("control and other characters", text(f), "9.200 CDS climate.seatHeatDriver = 'a?b?'?'\n");
    take(f, 0, "", true, 9300);
    eq("empty", text(f), "9.300 CDS climate.seatHeatDriver = ''\n");
    take(f, 0, "x", false, 10000);
    take(f, 1, "y", false, 10001);
    check("unticked: nothing logged or counted", !f.n && f.values == 6 && names(f) == 2);
    begin(f, "d", 11000);
    eq("ticked again: what is known first", text(f), "[climate] car data on, d, up 11.000\n11.000 CDS climate.seatHeatDriver = 'x'\n"
       "11.000 CDS climate.seatHeatPassenger = 'y'\n11.000 CDS climate.ACCompressor = '{\"ACCompressor\":1}'\n11.000 CDS controls.defrostRear = '{\"error\":400}'\n");
    check("counted from there", f.values == 3 && names(f) == 3);
    take(f, 2, string(1000, 'z').c_str(), true, 12000);
    eq("a long value is cut", text(f), "12.000 CDS climate.driverSettings = '" + string(kText - 1, 'z') + "'\n");

    // one name that never stands still: its share, then silence; the others go on
    memset(&f, 0, sizeof(f));
    string all;
    char v[40];
    for (int i = 0; i < 5000; ++i) { snprintf(v, sizeof(v), "{\"n\":%d}", i); take(f, 8, v, true, 1000 + i); all += text(f); }
    check("its share", all.size() >= kPerName && all.size() < kPerName + 200);
    check("said so, last and once", all.find("[climate] climate.airConditionerCompressor: enough of it, no more lines\n") == all.size() - 72);
    check("still counted", f.values == 5000);
    take(f, 7, "1", true, 9000);
    check("the others go on", text(f).find("climate.residualHeat = '1'") != string::npos);
    // more at once than buf holds, then the file's cap
    memset(&f, 0, sizeof(f));
    const string w(200, 'w');
    for (int i = 0; i < 40; ++i) take(f, i % kNames, (w + (char)('a' + i % 26)).c_str(), true, i);
    check("a full buffer: the rest lost", f.n <= kBuf && f.n > kBuf - 400 && f.lost > 0);
    check("packed", pack(f, 0) && f.n < sizeof(f.buf) && !f.lost);
    all = text(f);
    check("says how many", all.find(" lines not written: too many at once\n") != string::npos);
    check("nothing to write", !pack(f, 100));
    long long size = 0;
    unsigned rounds = 0;
    string end;
    for (int i = 0; i < 3000; ++i) {
        memset(f.took, 0, sizeof(f.took));   // as over many starts of iDrive
        for (int k = 0; k < 30; ++k) take(f, k % kNames, (w + (char)('a' + (i + k) % 26)).c_str(), true, i);
        if (!pack(f, size)) continue;
        ++rounds;
        end = text(f);
        size += (long long)end.size();
    }
    check("the file under 256 KB, nearly full", size < kCap && size > kCap - 2 * kBuf - 2 * kSpare && rounds > 10);
    check("its last line", end.size() > 19 && end.substr(end.size() - 19) == "[climate] log full\n");
    check("full: the buffer is emptied", !f.n && !f.lost);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
