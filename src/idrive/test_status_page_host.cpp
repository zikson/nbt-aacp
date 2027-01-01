// Host test of status_page.hpp, the lines of iDrive's pages Developer Options > Status and Status > Performance, and of their
// numbers in NbtAndroidAuto.xml.
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -Wall -Wextra -Isrc/idrive src/idrive/test_status_page_host.cpp -o /tmp/tsp && /tmp/tsp src/idrive/NbtAndroidAuto.xml
#include "status_page.hpp"
#include "../android_auto/perf/perf_calc.h"
#include <sys/wait.h>
#include <utime.h>
#include <string>

typedef std::string Str;
static int g_fail = 0, g_n = 0;
static char L[statuspage::kLines][statuspage::kWidth];
static const char* g_what = "";
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static void line(int i, const char* want) {
    ++g_n;
    if (strcmp(L[i], want)) { ++g_fail; printf("FAIL %s, line %d:\n  got      \"%s\"\n  expected \"%s\"\n", g_what, i, L[i], want); }
}
// how wide a line gets on the page: about 61 letters
static void fits() { for (int i = 0; i < statuspage::kLines; ++i) { ++g_n; if (strlen(L[i]) > 61) { ++g_fail; printf("FAIL %s, line %d too long: \"%s\"\n", g_what, i, L[i]); } } }

// the processes that run: 100 .. 199
static bool alive(long pid) { return pid >= 100 && pid < 200; }
static void status(const char* what, const char* state, const char* phone, const char* tls, const char* wifi, const char* picture,
                   const char* sound, const char* first, long long now) {
    const char* file[statuspage::kFiles] = {phone, tls, wifi, picture, sound};
    g_what = what;
    memset(L, 'x', sizeof(L));
    statuspage::status(state, file, alive, "Slot B: 1.2.3", first, now, L);
    fits();
}
static void perf(const char* what, bool ticked, const char* text, long long now) {
    g_what = what;
    memset(L, 'x', sizeof(L));
    statuspage::perf(ticked, text, now, L);
    fits();
}
static void only(const char* first) { line(0, first); for (int i = 1; i < statuspage::kLines; ++i) line(i, ""); }

static void testStatus() {
    status("nothing at all", "", "", "", "", "", "", "", 30);
    line(0, "Phone: our service does not run");
    line(1, "");
    line(2, "Wi-Fi: not in use");
    line(3, "Picture: none");
    line(4, "Sound: none");
    line(5, "Slot B: 1.2.3");
    line(6, "On for 30 s, no picture yet");
    const char* phone = "120 900 Android Auto, Wi-Fi\n";
    const char* tls = "120 901 TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256\n";
    const char* wifi = "121 800 RTL8812BU, encrypts by itself\n";
    const char* picture = "122 905 1280x720, up to 60/s, hardware decoder\n";
    const char* sound = "120 910 Automatic (f3), 3 x 4096 bytes, 2 channels\n";
    const char* running = "state=running\nphone=1\nsession=2\nreboot=0\nkind=android\n";
    status("a session", running, phone, tls, wifi, picture, sound, "62\n", 2100);
    line(0, "Phone: Android Auto, Wi-Fi, for 20 min");
    line(1, "Encryption: TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256");
    line(2, "Wi-Fi: RTL8812BU, encrypts by itself");
    line(3, "Picture: 1280x720, up to 60/s, hardware decoder");
    line(4, "Sound: Automatic (f3), 3 x 4096 bytes, 2 channels");
    line(6, "On for 35 min, first picture after 62 s");
    status("no encryption's line: hidden", running, phone, "", wifi, picture, sound, "62\n", 900 + 119);
    line(0, "Phone: Android Auto, Wi-Fi, for 119 s");
    line(1, "");
    status("another program's encryption: not this phone's", running, phone, "121 901 AES\n", wifi, picture, sound, "62\n", 2100);
    line(1, "");
    status("programs that are gone", "state=waiting_for_phone\nphone=0\nkind=none\n", "220 900 Android Auto, Wi-Fi\n",
           "220 901 AES\n", "221 800 RTL8812BU, encrypts by itself\n", "222 905 1280x720\n", "220 910 Automatic (f3)\n", "62\n", 9000);
    line(0, "Phone: none connected");
    line(1, "");
    line(2, "Wi-Fi: not in use");
    line(3, "Picture: none");
    line(4, "Sound: none");
    line(6, "On for 2 h 30 min, first picture after 62 s");
    status("encryption without a phone", running, "", tls, wifi, picture, sound, "", 2100);
    line(0, "Phone: Android Auto is starting");
    line(1, "");

    // cut off, damaged, from another version
    static const char* const bad[] = {"\n", " ", "120", "120 ", "120 900", "120 900 ", "120 900 \n", "120 900 Android Auto", "120 900 Android Auto\nx",
                                      "-120 900 x\n", "120 -900 x\n", "120  900 x\n", "120 900 a\tb\n", "120 900 \xc3\xa4\n", "x 900 a\n", "0 900 a\n",
                                      "1 900 a\n", "99999999999999999999 900 a\n", "120 99999999999999999999 a\n", "%s%s%n\n", "120 900 "
                                      "0123456789012345678901234567890123456789012345678901234567890123\n"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        status(bad[i], "", bad[i], bad[i], bad[i], bad[i], bad[i], bad[i], 2100);
        line(0, "Phone: our service does not run");
        line(1, "");
        line(2, "Wi-Fi: not in use");
        line(3, "Picture: none");
        line(4, "Sound: none");
        line(6, "On for 35 min, no picture yet");
    }
    status("a percent sign is a letter", "", "120 900 100 %s %n\n", "", "", "", "", "", 960);
    line(0, "Phone: 100 %s %n, for 60 s");
    status("a line from the future", "", "120 900 CarPlay, cable\n", "", "", "", "", "9999\n", 800);
    line(0, "Phone: CarPlay, cable, for 0 s");
    line(6, "On for 13 min, no picture yet");
    static const char* const first[] = {"0\n", "-5\n", "62", "62 \n", "6x2\n", " 62\n", "99999999999999999999999999\n", "\n"};
    for (size_t i = 0; i < sizeof(first) / sizeof(first[0]); ++i) {
        status(first[i], "", "", "", "", "", "", first[i], 2100);
        line(6, "On for 35 min, no picture yet");
    }
    // the longest a line of ours can be, in every row: nothing past the row
    const Str most = "120 900 " + Str(NBT_STATUS_TEXT - 1, 'w') + "\n";
    const char* file[statuspage::kFiles] = {most.c_str(), most.c_str(), most.c_str(), most.c_str(), most.c_str()};
    statuspage::status(running, file, alive, "", "99999999\n", 99999999999LL, L);
    for (int i = 0; i < statuspage::kLines; ++i) check("the longest line", strlen(L[i]) < statuspage::kWidth);
    check("the longest line: whole", Str(L[1]) == "Encryption: " + Str(NBT_STATUS_TEXT - 1, 'w'));

    static const char* const state[][2] = {
        {"state=waiting_for_phone\nkind=none\n", "none connected"}, {"state=waiting_for_hmi\nphone=1\nkind=android\n", "none connected"},
        {"state=usb_not_enabled\nkind=none\n", "on USB, not enabled"}, {"state=several_devices\nkind=none\n", "several devices on USB"},
        {"state=connecting\nkind=carplay\n", "CarPlay is starting"}, {"state=starting_decoder\nkind=android\n", "Android Auto is starting"},
        {"state=starting_decoder\nkind=none\n", "starting"}, {"state=draining\nkind=android\n", "the connection ends"},
        {"state=replug_required\nkind=android\n", "to be plugged in again"}, {"state=unsupported_device\nkind=none\n", "not supported"},
        {"state=stopped\nkind=none\n", "none connected"}, {"garbage", "our service does not run"}};
    for (size_t i = 0; i < sizeof(state) / sizeof(state[0]); ++i) {
        status(state[i][0], state[i][0], "", "", "", "", "", "", 100);
        line(0, (Str("Phone: ") + state[i][1]).c_str());
    }
}

static void testPerf() {
    const Str all = "perf now=500 at=488 secs=60 all=71.4 idle=28.6 ours=96.2 session=61.8 decoder=12.1 wifi=18 service=1.0 knob=1.0 cluster=1.0 "
                    "perf=0.3 map=28.0 nav=3.1 idrive=21.4 thread=30.9 tid=7 pics=58.2 slow=14.2 dry=0 cut=0 gap=71 lost=12 dropped=0 signal=-48 free=212\n";
    perf("measured", true, all.c_str(), 500);
    line(0, "60 s with the picture, 12 s ago: all 71 %, idle 29 %");
    line(1, "Ours 96: session 62 (thread 31), decoder 12, Wi-Fi 18");
    line(2, "BMW: map 28, navigation 3, iDrive 21");
    line(3, "Pictures: 58.2 per second, slowest 14.2 ms");
    line(4, "Sound: ran empty 0 times, longest gap 71 ms");
    line(5, "Wi-Fi: 12 lost, 0 dropped, signal -48 dBm");
    line(6, "Memory: 212 MB free");
    perf("not ticked", false, all.c_str(), 500);
    only("Off: nothing is measured");
    perf("not ticked, no file", false, "", 500);
    only("Off: nothing is measured");
    perf("no file yet", true, "", 500);
    only("Waiting for the measuring program");
    perf("15 s old", true, all.c_str(), 515);
    line(0, "60 s with the picture, 27 s ago: all 71 %, idle 29 %");
    perf("older: it does not run", true, all.c_str(), 516);
    only("Waiting for the measuring program");
    perf("of the start before", true, all.c_str(), 40);
    only("Waiting for the measuring program");
    perf("no data yet", true, "perf now=500 at=0 secs=0 free=212\n", 501);
    only("Drive a minute with the phone's picture");
    perf("cable, no numbers of the sound", true, "perf now=500 at=500 secs=30 all=50.0 idle=50.0 ours=60.0 session=10.0 map=10.0 free=212\n", 500);
    line(0, "30 s with the picture, just now: all 50 %, idle 50 %");
    line(1, "Ours 60: session 10");
    line(2, "BMW: map 10");
    line(3, "");
    line(4, "");
    line(5, "");
    line(6, "Memory: 212 MB free");
    perf("only the seconds", true, "perf now=500 at=100 secs=60\n", 500);
    only("60 s with the picture, 6 min ago");
    perf("the decoder alone", true, "perf now=500 at=500 secs=60 ours=20 decoder=20 thread=9 dry=1 signal=-60\n", 500);
    line(1, "Ours 20: decoder 20");
    line(4, "Sound: ran empty 1 time");
    line(5, "Wi-Fi: signal -60 dBm");
    perf("everything at its most", true, "perf now=500000 at=400000 secs=60 all=100 idle=100 ours=800 session=800 decoder=800 wifi=800 map=800 nav=800 "
         "idrive=800 thread=800 pics=999 slow=99999 dry=1000000 gap=99999 lost=9999999 dropped=9999999 signal=-200 free=99999\n", 500000);
    perf("numbers that cannot be are left out", true, "perf now=500 at=500 secs=60 all=171 idle=29 ours=-4 map=1e9 nav=abc idrive= pics=nan slow=12x dry=.5 "
         "gap=- lost=99999999999999999999 dropped=-1 signal=48 free=--5\n", 500);
    only("60 s with the picture, just now");
    perf("a key inside another word", true, "perf now=500 at=500 secs=60 bitmap=3 xall=4 idle=5\n", 500);
    only("60 s with the picture, just now");

    // cut off anywhere, or not nbt_perf's
    for (size_t n = 0; n < all.size(); ++n) { perf("cut off", true, all.substr(0, n).c_str(), 500); only("Waiting for the measuring program"); }
    static const char* const bad[] = {"\n", "perf\n", "perf \n", "perf now=500\n", "perf now=500 at=1\n", "perf now= at=1 secs=60\n", "per now=500 at=1 secs=60\n",
                                      "perf now=500 at=1 secs=60\nperf\n", "perf now=500 at=1 secs=601\n", "perf now=500 at=-1 secs=60\n", "%s%n%s\n"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) { perf(bad[i], true, bad[i], 500); only("Waiting for the measuring program"); }
    // any byte of it changed: no harm, and never past a row
    for (size_t i = 0; i < all.size(); ++i)
        for (int c = 1; c < 256; c += 7) {
            Str s = all;
            s[i] = (char)c;
            statuspage::perf(true, s.c_str(), 500, L);
            for (int k = 0; k < statuspage::kLines; ++k) if (strlen(L[k]) >= statuspage::kWidth) { check("a changed byte", false); return; }
        }
    check("a changed byte", true);
}

// the line as nbt_perf writes it: its names and its units
static void testMade() {
    static struct perf f;
    char text[PERF_LINE];
    perf_init(&f, 0);
    perf_page(&f, 100000, 0, text);
    perf("nbt_perf's line, no data yet", true, text, 100);
    only("Drive a minute with the phone's picture");
    struct perf_sum* const s = f.ring;
    f.ring_n = 1;
    s->from = 40000;
    s->to = 100000;
    s->ms = s->idle_ms = s->thread_ms = 60000;
    s->cpus = 2;
    s->idle = 36000000000ULL;   // of 120 s
    for (int i = 0; i < PERF_PROGRAMS; ++i) { s->program_ms[i] = 60000; s->program[i] = (i + 1) * 600000000ULL; }
    s->threads = 1;
    s->thread[0].tid = 3;
    s->thread[0].ns = 300000000ULL;
    static const double value[PERF_NUMBERS] = {3492, 14.23, 2, 0, 71, 12, 3, -48};
    for (int i = 0; i < PERF_NUMBERS; ++i) {
        struct perf_numbers* const n = f.kept[PERF_NUMBER[i].source];
        n->at = 100000;
        n->ms = 60000;
        n->have[i] = 1;
        n->value[i] = value[i];
        f.kept_n[PERF_NUMBER[i].source] = 1;
    }
    perf_page(&f, 112000, 212LL << 20, text);
    perf("nbt_perf's line", true, text, 112);
    line(0, "60 s with the picture, 12 s ago: all 70 %, idle 30 %");
    line(1, "Ours 28: session 1 (thread 0), decoder 2, Wi-Fi 3");
    line(2, "BMW: map 8, navigation 9, iDrive 10");
    line(3, "Pictures: 58.2 per second, slowest 14.2 ms");
    line(4, "Sound: ran empty 2 times, longest gap 71 ms");
    line(5, "Wi-Fi: 12 lost, 3 dropped, signal -48 dBm");
    line(6, "Memory: 212 MB free");
}

static void put(const Str& path, const Str& text) {
    FILE* f = fopen(path.c_str(), "w");
    if (f) { fwrite(text.data(), 1, text.size(), f); fclose(f); }
    check("the test's file", f != 0);
}
static Str num(long long v) { char t[32]; snprintf(t, sizeof(t), "%lld", v); return t; }
static void testFiles() {
    char at[] = "/tmp/nbt-status-page-XXXXXX";
    const Str top = mkdtemp(at), ram = top + "/fs/ram3", dir = ram + "/nbt-aa-status", pkg = top + settings::kPkgDir;
    settings::g_top = top.c_str();
    g_what = "no folder";
    statuspage::statusLines(0, L);
    line(0, "Phone: our service does not run");
    line(5, "");
    statuspage::perfLines(L);
    only("Off: nothing is measured");
    if (system(("mkdir -p " + dir + " " + pkg + "slot-b").c_str())) {}
    put(pkg + "slot-b/version", "1.2.3\n");
    put(pkg + "slot-b/" + settings::kSlotMain, "");
    put(ram + "/nbt-aa-state", "state=waiting_for_phone\nphone=0\nsession=0\nreboot=0\nkind=none\n");
    const long long now = statuspage::uptime();
    // this process runs; the child's pid is free again
    const pid_t gone = fork();
    if (!gone) _exit(0);
    waitpid(gone, 0, 0);
    put(dir + "/phone", num(getpid()) + " " + num(now) + " CarPlay, cable\n");
    put(dir + "/wifi", num(gone) + " " + num(now) + " RTL8812BU, encrypts by itself\n");
    put(dir + "/picture", Str(100000, 'x'));   // not one of ours
    if (mkdir((dir + "/sound").c_str(), 0755)) {}
    g_what = "the files";
    statuspage::statusLines('b', L);
    check("the phone's line", !strncmp(L[0], "Phone: CarPlay, cable, for ", 27));
    line(2, "Wi-Fi: not in use");
    line(3, "Picture: none");
    line(4, "Sound: none");
    check("the slot's line", strstr(L[5], "1.2.3") != 0);
    unlink((dir + "/phone").c_str());
    statuspage::statusLines('b', L);
    line(0, "Phone: none connected");
    struct utimbuf old = {time(0) - 60, time(0) - 60};
    utime((ram + "/nbt-aa-state").c_str(), &old);
    statuspage::statusLines('b', L);
    line(0, "Phone: our service does not run");
    // the box and its file
    int box = -1;
    for (int i = 0; i < settings::kBoxCount; ++i) if (settings::kBoxes[i].flag == settings::kFlagMeasure) box = i;
    check("the box", box >= 0 && settings::kBoxes[box].action == 4532 && settings::kBoxes[box].model == 6131);
    if (box < 0) return;
    check("off as delivered", !settings::flagSet(settings::kFlagMeasure));
    settings::boxSet(box, true);
    check("ticked: measure-perf", access((pkg + "measure-perf").c_str(), F_OK) == 0);
    statuspage::perfLines(L);
    only("Waiting for the measuring program");
    put(dir + "/perf", "perf now=" + num(now) + " at=" + num(now) + " secs=30 free=212\n");
    statuspage::perfLines(L);
    line(0, "30 s with the picture, just now");
    line(6, "Memory: 212 MB free");
    settings::boxSet(box, false);
    check("unticked", access((pkg + "measure-perf").c_str(), F_OK) != 0);
    statuspage::perfLines(L);
    only("Off: nothing is measured");
    if (system(("rm -rf " + top).c_str())) {}
    settings::g_top = "";
}

// the pages' numbers: in the XML once each, the lines within their page
static void testXml(const char* path) {
    Str x;
    char b[4096];
    size_t n;
    FILE* f = fopen(path, "rb");
    while (f && (n = fread(b, 1, sizeof(b), f)) > 0) x.append(b, n);
    if (f) fclose(f);
    check("the XML", !x.empty());
    const size_t s = x.find("<hmiState id=\"90\" parentId=\"77\""), p = x.find("<hmiState id=\"91\" parentId=\"90\""), e = p == Str::npos ? p : x.find("</hmiState>", p);
    check("the two pages", s != Str::npos && p != Str::npos && s < p && e != Str::npos);
    if (s == Str::npos || p == Str::npos || e == Str::npos) return;
    for (int i = 0; i < statuspage::kLines; ++i)
        for (int page = 0; page < 2; ++page) {
            const Str id = num((page ? statuspage::kPerfLine : statuspage::kLine) + i), model = num((page ? statuspage::kPerfModel : statuspage::kModel) + i);
            const size_t l = x.find("<label id=\"" + id + "\" model=\"" + model + "\" text=\"\">");
            check(("the line " + id).c_str(), l != Str::npos && (page ? l > p && l < e : l > s && l < p) && x.find(" id=\"" + id + "\"", l + 8) == Str::npos);
            const size_t m = x.find("<raDataModel id=\"" + model + "\"/>");
            check(("its text " + model).c_str(), m != Str::npos && m < s && x.find(" id=\"" + model + "\"", m + 14) == Str::npos);
        }
    check("the row, its page and the button's", x.find("<button id=\"5208\" action=\"4531\" model=\"6128\"") != Str::npos && x.find("<hmiAction id=\"4531\" target=\"90\"/>") != Str::npos &&
                                                x.find("<button id=\"5209\" action=\"4530\" model=\"6129\"") != Str::npos && x.find("<hmiAction id=\"4530\" target=\"91\"/>") != Str::npos);
    check("the box in the XML", x.find("<checkbox id=\"5210\" action=\"4532\" model=\"6131\"") > p && x.find("<raAction id=\"4532\"/>") != Str::npos && x.find("<raBoolModel id=\"6131\"/>") != Str::npos);
    // "Larger sound packages": its row on Developer Options (page 77), its numbers once each, its file
    const size_t d = x.find("<hmiState id=\"77\""), c = x.find("<checkbox id=\"5218\" action=\"4533\" model=\"6139\"");
    check("larger sound packages: the row", d != Str::npos && c != Str::npos && c > d && c < x.find("</hmiState>", d) && x.find(" id=\"5218\"", c + 14) == Str::npos &&
                                                x.find("<raAction id=\"4533\"/>") != Str::npos && x.find("<raBoolModel id=\"6139\"/>") != Str::npos);
    int box = -1;
    for (int i = 0; i < settings::kBoxCount; ++i) if (settings::kBoxes[i].action == 4533) box = i;
    check("larger sound packages: the box", box >= 0 && settings::kBoxes[box].model == 6139 && settings::kBoxes[box].tickedWhenSet &&
                                                !strcmp(settings::kFlagFile[settings::kBoxes[box].flag], "audio-large-packages"));
}

int main(int argc, char** argv) {
    testStatus();
    testPerf();
    testMade();
    testFiles();
    if (argc > 1) testXml(argv[1]);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
