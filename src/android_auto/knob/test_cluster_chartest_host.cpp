// Host test of nbt_cluster's character test: the table and the timing (cluster_chartest.hpp), then the whole program with a
// demo file that asks for the test, on the stub of test_cluster_stream_host.cpp (its client, clock and files).
//   g++ -std=gnu++98 -Wall -I. -Iref test_cluster_chartest_host.cpp -o /tmp/tcct -lm && /tmp/tcct
#include <ctype.h>   // everything the two files include, first: they are read inside a namespace, for the stream test's main
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>
static int hostUnlink(const char* p);
#define unlink(p) hostUnlink(p)
namespace stream {
#include "test_cluster_stream_host.cpp"
}
#undef unlink
using namespace stream;
static int hostUnlink(const char* p) { return ::unlink(host::real(p).c_str()); }

// ---- the table --------------------------------------------------------------------------------------------------------
static std::vector<unsigned> decode(const std::vector<uint8_t>& v, bool& ended) {   // characters; ended: its end, once, last
    std::vector<unsigned> o;
    ended = false;
    size_t i = 1;
    if (v[0] == 0) {
        for (; i + 1 < v.size(); i += 2) {
            const unsigned c = (unsigned)v[i] << 8 | v[i + 1];
            if (!c) { ended = i + 2 == v.size(); return o; }
            o.push_back(c);
        }
        return o;
    }
    while (i < v.size()) {
        unsigned c = v[i++];
        if (!c) { ended = i == v.size(); return o; }
        if (v[0] == 2 && c >= 0x80) {
            if ((c & 0xE0) != 0xC0 || i >= v.size() || (v[i] & 0xC0) != 0x80) return std::vector<unsigned>();
            c = (c & 0x1F) << 6 | (v[i++] & 0x3F);
        }
        o.push_back(c);
    }
    return o;
}
static void table() {
    static const struct { char id; int coding; unsigned text[17]; } kWant[] = {   // after the id and the space
        { '1', 1, { 'A', 'B', 'C', ' ', 'a', 'b', 'c', ' ', '1', '2', '3' } },
        { '2', 1, { 0xE9, 0xFC, 0xF6, 0xDF, 0xF1, 0xE8 } },
        { '3', 1, { 0xA6, 0xA8, 0xB4, 0xB8, 0xBC, 0xBD, 0xBE } },
        { '4', 0, { 'A', 'B', 'C', ' ', 0xE9, ' ', 0xFC } },
        { '5', 0, { 0x10D, ' ', 0x107, ' ', 0x161, ' ', 0x17E, ' ', 0x111 } },
        { '6', 0, { 0x10C, ' ', 0x106, ' ', 0x160, ' ', 0x17D, ' ', 0x110 } },
        { '7', 0, { 0x142, ' ', 0x151, ' ', 0x159, ' ', 0x11B, ' ', 0x105, ' ', 0x11F, ' ', 0x131 } },
        { '8', 0, { 0x410, 0x411, 0x412, ' ', 0x430, 0x431, 0x432, ' ', 0x402, 0x409, 0x40A, 0x40B, 0x40F } },
        { '9', 0, { 0x3B1, ' ', 0x3B2, ' ', 0x3B3, ' ', 0x3A9 } },
        { 'A', 2, { 0x10D, ' ', 0x107, ' ', 0x161, ' ', 0x17E, ' ', 0x111 } },
        { 'B', 2, { 0xE9, ' ', 0xFC, ' ', 0xF6 } },
        { 'C', 3, { 0xDB, 0xFB, 0xDC, 0xDD, 0xDE, ' ', 0xCB, 0xEB, 0xCC, 0xCD, 0xCE } },
    };
    check("twelve lines", chartest::kCount == 12 && sizeof(kWant) / sizeof(kWant[0]) == 12);
    for (unsigned i = 0; i < chartest::kCount; ++i) {
        const chartest::Line& l = chartest::kLines[i];
        const std::string who = std::string("line ") + l.id;
        const std::vector<uint8_t> v = chartest::bytes(l);
        check(who + ": id", l.id == kWant[i].id);
        check(who + ": coding", !v.empty() && v[0] == kWant[i].coding);
        if (v.empty()) continue;
        bool ended;
        const std::vector<unsigned> got = decode(v, ended);
        std::vector<unsigned> want;
        want.push_back((unsigned char)l.id); want.push_back(' ');
        for (size_t k = 0; kWant[i].text[k]; ++k) want.push_back(kWant[i].text[k]);
        check(who + ": text", got == want);
        check(who + ": its end", ended);
        check(who + ": 16 characters at most", got.size() <= 16);
    }
}
static void timing() {
    typedef chartest::Pass P;
    check("seconds", chartest::secondsOf("7") == 7 && chartest::secondsOf("4") == 5 && chartest::secondsOf("0") == 5 &&
          chartest::secondsOf("61") == 60 && chartest::secondsOf("-3") == 5 && chartest::secondsOf("") == 20 &&
          chartest::secondsOf("x") == 20);
    P p;
    check("off: nothing", p.step(1000) == P::kNothing);
    p.start(5);
    check("made ready first", p.step(1000) == P::kPrepare && p.step(1999) == P::kNothing);
    bool ok = true;
    long long t = 2000;
    for (unsigned i = 0; i < 12; ++i) {
        ok = ok && p.step(t) == P::kShow && p.line == i && p.step(t + 4999) == P::kNothing;
        ok = ok && p.step(t + 5000) == (i < 11 ? P::kEmpty : P::kEnd) && p.step(t + 5999) == P::kNothing;
        t += 6000;
    }
    check("each line 5 s, 1 s empty before the next", ok);
    check("one pass", !p.on && p.step(t + 100000) == P::kNothing);
    p.start(20); p.step(0); p.step(1000);
    check("the progress line", chartest::running(p) == "state=running line=1 of=12 id=1 seconds=20\n");
    p.step(21000); p.step(22000); p.again();
    check("the cluster lost it: ready again, the same line", p.step(23000) == P::kPrepare && p.step(24000) == P::kShow && p.line == 1);
}

// ---- the program --------------------------------------------------------------------------------------------------------
static const char* const kDemo = "/fs/ram3/nbt-cluster-demo";
static const char* const kProgress = "/fs/ram3/nbt-cluster-chartest";
static std::string readFile(const std::string& path) {
    std::string s; char b[4096]; size_t n;
    if (FILE* f = fopen(path.c_str(), "r")) { while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n); fclose(f); }
    return s;
}
// what a step does besides nav.state: g_do[label] = the demo file's content, "gone", "foreign" or "/a file=its content"; the progress file before
// it goes into the stream ("@ ...")
static std::map<std::string, std::string> g_do;
static void hook() {
    const std::string l = host::g_script[host::g_next - 1].label;
    const std::string p = readFile(host::real(kProgress));
    fprintf(host::g_out, "@ %s\n", p.empty() ? "none" : p.substr(0, p.find('\n')).c_str());
    const std::map<std::string, std::string>::const_iterator i = g_do.find(l);
    if (i == g_do.end()) return;
    if (i->second == "gone") host::drop(kDemo);
    else if (i->second == "foreign") g_most.foreign();
    else if (i->second[0] == '/') host::put(i->second.substr(0, i->second.find('=')), i->second.substr(i->second.find('=') + 1));
    else host::put(kDemo, i->second);
}
static void add(long len, const std::string& label, const std::string& navText, const std::string& what = "") {
    host::step(len, label, navText);
    host::g_script.back().foreign = true;   // calls hook
    if (!what.empty()) g_do[label] = what;
}
struct Out { std::string stream, log; int code; };
static Out run(const char* setup, const char* before = 0, const char* demoBefore = 0) {
    Out o;
    char out[] = "/tmp/nbt-cluster-ct-XXXXXX", log[] = "/tmp/nbt-cluster-ctl-XXXXXX", root[] = "/tmp/nbt-cluster-ctr-XXXXXX";
    close(mkstemp(out)); close(mkstemp(log));
    if (!mkdtemp(root)) exit(2);
    fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        if (!freopen(log, "w", stdout)) _exit(2);
        for (size_t i = 0; i < host::kSetupCount; ++i) if (!strcmp(setup, host::kSetups[i].name)) host::g_setup = &host::kSetups[i];
        host::g_root = root;
        host::g_foreign = &hook;
        host::mkdirs(host::g_root + "/fs/ram3/nbt-aa-native/x");
        host::mkdirs(host::g_root + host::kPkg + "x");
        host::mkdirs(host::g_root + "/fs/sda0/opt/nav/region/x");
        host::put("/fs/ram3/nbt-aa-state", "state=running\n");
        for (size_t i = 0; host::g_setup->files[i]; ++i) {
            const std::string f = host::g_setup->files[i];
            host::put(host::kPkg + f.substr(0, f.find('=')), f.substr(f.find('=') + 1));
        }
        if (before) host::put(kProgress, before);
        if (demoBefore) host::put(kDemo, demoBefore);
        host::g_out = fopen(out, "w");
        std::vector<char*> argv;
        argv.push_back((char*)"nbt_cluster");
        for (size_t i = 0; host::g_setup->args[i]; ++i) argv.push_back((char*)host::g_setup->args[i]);
        _exit(cluster_main((int)argv.size(), &argv[0]));
    }
    int status = 0;
    waitpid(pid, &status, 0);
    o.code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    o.stream = readFile(out); o.log = readFile(log);
    ::unlink(out); ::unlink(log);
    host::g_script.clear(); host::g_end = 0; g_do.clear();
    return o;
}
static bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
static size_t count(const std::string& s, const std::string& what) {
    size_t n = 0;
    for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + 1)) ++n;
    return n;
}
static std::string part(const std::string& s, const std::string& from, const std::string& to) {   // between two labels
    const size_t a = s.find("# " + from + "\n"), b = s.find("# " + to + "\n");
    return a == std::string::npos || b == std::string::npos ? "" : s.substr(a, b - a);
}

static const char* const kAsk = "mode=chartest\nseconds=5\nrun=1\n";
static void program(const char* setup, const char* inst, const char* area) {
    const std::string who = setup;
    const std::string street = std::string("210 op6 tx0 0101 82/00: 00 ") + inst + " ";
    const std::string areaOn = std::string("204 op6 tx0 0101 82/00: 00 ") + area + " 01\n",
                      areaOff = std::string("204 op6 tx0 0101 82/00: 00 ") + area + " 00\n";
    add(40, "guiding", host::nav(8, 300));
    add(400, "test", host::nav(8, 290), kAsk);
    add(400, "half", host::nav(8, 280));
    add(60, "over", host::nav(8, 270));
    add(60, "again", host::nav(8, 260), "mode=chartest\nseconds=5\nrun=2\n");
    add(60, "stopped", host::nav(8, 250), "gone");
    add(30, "after", host::nav(8, 240));
    add(10, "end", host::nav(8, 240));
    const Out o = run(setup);
    check(who + ": ended by itself", o.code == 0);
    size_t at = 0; bool lines = true, logged = true;
    for (unsigned i = 0; i < chartest::kCount; ++i) {   // in order, to the cluster
        const std::string hex = hexb::text(chartest::bytes(chartest::kLines[i])), id(1, chartest::kLines[i].id);
        at = o.stream.find(street + hex + "\n", at);
        if (at == std::string::npos) { lines = false; break; }
        logged = logged && has(o.log, "[chartest] line " + id + ": " + hex + "\n") && has(o.log, "[chartest] answer " + id + ": op D\n");
    }
    check(who + ": the twelve texts in order into the street field", lines);
    check(who + ": each line and its answer in the log, one each", logged &&
          count(o.log, "[chartest] answer ") == count(o.log, "[chartest] line "));
    const std::string first = part(o.stream, "test", "half"), rest = part(o.stream, "half", "over");
    const std::string during = first.substr(first.find("01 31 20 41"));   // from line 1 on
    size_t cluster = count(during, " 82/00:");
    check(who + ": while lines show, the cluster gets nothing but them", cluster > 10 && cluster == count(during, street));
    const std::string all = first + rest;
    bool hud = false;
    for (unsigned i = 0; i < chartest::kCount; ++i)
        hud = hud || has(all, std::string("82/02: 00 ") + inst + " " + hexb::text(chartest::bytes(chartest::kLines[i])));
    check(who + ": no test text to the HUD", !hud);
    check(who + ": the area shown for the test, off after it", has(first, areaOn) && has(rest, areaOff));
    check(who + ": progress none, running, done, stopped", has(o.stream, "# test\n@ none\n") &&
          has(o.stream, "# half\n@ state=running line=7 of=12 id=7 seconds=5\n") && has(o.stream, "# again\n@ state=done\n") &&
          has(o.stream, "# stopped\n@ state=running line=1 of=12 id=1 seconds=5\n") && has(o.stream, "# after\n@ state=stopped\n"));
    // the guidance's street again: on the cluster, or on the HUD where the mode leaves the cluster free
    const std::string iso = "48 61 75 70 74 73 74 72", wide = "00 48 00 61 00 75 00 70";
    const std::string over = rest.substr(rest.rfind(areaOff)) + part(o.stream, "over", "again"), after = part(o.stream, "stopped", "after");
    check(who + ": the phone's guidance whole again after it", has(over, iso) || has(over, wide));
    check(who + ": and after a stop", has(after, areaOff) && (has(after, iso) || has(after, wide)));
    check(who + ": one pass per content", count(o.log, "[cluster] show (") == 3 && count(o.log, "[chartest] line 1:") == 2 &&
          count(o.log, "[chartest] done") == 1 && count(o.log, "[chartest] stopped") == 1);
}
int main() {
    table();
    timing();
    program("6wb", "1A", "17");
    program("6wb-hud", "1A", "17");
    program("6wb-hud-auto", "1A", "17");
    program("6wa", "02", "01");
    program("6wa-f15", "0C", "01");
    program("6wa-hud05", "02", "01");
    {   // no phone session, the file there from the start; the program ends in the middle
        add(60, "alone", "-");
        add(10, "end", "-");
        const Out o = run("6wb", 0, kAsk);
        check("no phone: runs", o.code == 0 && has(o.log, "[chartest] line 1:"));
        check("its end in the middle: the area off", has(o.log, "[chartest] stopped: the program ends") &&
              has(part(o.stream + "# x\n", "end", "x"), "204 op6 tx0 0101 82/00: 00 17 00\n"));
    }
    {   // restarted with the old test's file: not again, the progress file gone; new content: again, said at once
        add(60, "restarted", "-");
        add(22, "seen", "-", "mode=chartest\nseconds=5\nrun=2\n");
        add(10, "end", "-");
        const Out o = run("6wb", "state=done\n", kAsk);
        check("restarted: the test done is not run again", has(o.stream, "# seen\n@ none\n"));
        check("new content: a new pass, said within 2 s", has(o.stream, "# end\n@ state=running line=1 of=12 id=1 seconds=5\n"));
    }
    {   // the iDrive navigation draws: left to it at once
        add(60, "test", "-", kAsk);
        add(60, "foreign", "-", "foreign");
        add(10, "end", "-");
        const Out o = run("6wb");
        check("iDrive's navigation draws: stopped, nothing sent", has(o.stream, "# end\n@ state=stopped\n") &&
              count(part(o.stream, "foreign", "end"), " 82/00:") == 0);
    }
    // Suggested Appearance: everything drawn again when the lights' file changes, with Light Sensor also when the
    // car's day / night signal says another thing, and with no other choice
    for (int k = 0; k < 3; ++k) {
        static const char* const scheme[] = {"auto-sensor\n", "auto-parking\n", "day\n"};
        add(30, "guiding", host::nav(8, 300));
        add(30, "scheme", host::nav(8, 300), std::string(NBT_NIGHT_SCHEME_FILE) + "=" + scheme[k]);
        add(30, "lights", host::nav(8, 300), "/fs/ram3/nbt-aa-headlights={\"headlights\":1}\n");
        add(30, "day", host::nav(8, 300), std::string(NBT_NIGHT_SIGNAL_FILE) + "=1\n");
        add(30, "night", host::nav(8, 300), std::string(NBT_NIGHT_SIGNAL_FILE) + "=2\n");
        add(30, "same", host::nav(8, 300), std::string(NBT_NIGHT_SIGNAL_FILE) + "=2\n");
        add(10, "end", host::nav(8, 300));
        const Out o = run("6wb");
        const std::string who = std::string("night by ") + std::string(scheme[k], strlen(scheme[k]) - 1);
        check(who + ": ended by itself", o.code == 0);
        check(who + ": drawn again", count(o.log, "everything drawn again") == (k ? 1u : 3u));
        check(who + ": at the lights", !part(o.stream, "lights", "day").empty() && has(part(o.stream, "lights", "day"), " 82/00:"));
        const std::string street = "48 61 75 70 74 73 74 72";
        check(who + ": at the car's day and night", has(part(o.stream, "day", "night"), street) == !k &&
              has(part(o.stream, "night", "same"), street) == !k && !has(part(o.stream, "same", "end"), street));
    }
    printf("%d checks, %d failed\n", g_n, g_bad);
    return g_bad ? 1 : 0;
}
