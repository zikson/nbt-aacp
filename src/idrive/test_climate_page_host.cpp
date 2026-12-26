// Host test of climate_page.hpp, the climate log's lines on iDrive's page Cluster and car tests, and of its box in
// settings.hpp. All values are made up. NbtAndroidAuto.xml is read from the folder of this file, as the compiler was given it.
// SPDX-License-Identifier: GPL-3.0-only
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/idrive src/idrive/test_climate_page_host.cpp -o /tmp/tcp && /tmp/tcp
#include <string>
#include "climate_page.hpp"
#include "settings.hpp"
using std::string;

static int g_fail = 0, g_n = 0;
static const char* const kWait = "Climate bus: waiting for the first message";
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static const char* const kNone1 = "A/C -, recirculation -, max cool -, defrost -, rear -";
static const char* const kNone2 = "Set - / -, blower auto - / -, program - / -";
static const char* const kNone3 = "Inside -, outside -, seat heat - / -";
static void five(const char* what, const string& text, long long now, int state, const climate::Feed& f, const char* outside,
                 const char* const want[climate::kLines]) {
    char got[climate::kLines][daynight::kWidth];
    memset(got, 'x', sizeof(got));
    climate::lines(text.c_str(), now, state, f, outside, got);
    for (int i = 0; i < climate::kLines; ++i) {
        ++g_n;
        if (!memchr(got[i], 0, sizeof(got[i])) || strcmp(got[i], want[i]) || strlen(got[i]) >= 62) {
            ++g_fail;
            printf("FAIL %s, line %d:\n  got      \"%.95s\"\n  expected \"%s\"\n", what, i, got[i], want[i]);
        }
    }
}
// the counts' lines, with no value heard: asked for, the value lines are all "-", else there are none; c: the note
static void is(const char* what, const string& text, long long now, int state, int names, unsigned values, const char* a, const char* b, const char* c) {
    static climate::Feed f;
    memset(&f, 0, sizeof(f));
    f.heard = (1u << names) - 1;
    f.values = values;
    const bool asked = state == climate::kTry || state == climate::kRuns;
    const char* const want[] = {a, b, asked ? kNone1 : c, asked ? kNone2 : "", asked ? kNone3 : ""};
    five(what, text, now, state, f, "", want);
}

// ---- the values
static void num(const char* what, const string& text, const char* key, bool temperature, const char* want) {
    // on the heap at its own length, so that the address checker sees a read past the end
    char* t = new char[text.size() + 1];
    memcpy(t, text.c_str(), text.size() + 1);
    char out[climate::kNum];
    memset(out, 'x', sizeof(out));
    climate::number(t, key, temperature, out);
    delete[] t;
    ++g_n;
    if (memchr(out, 0, sizeof(out)) && !strcmp(out, want)) return;
    ++g_fail;
    printf("FAIL %s: \"%s\" key %s: got \"%.7s\", expected \"%s\"\n", what, text.c_str(), key, out, want);
}
static void set(climate::Feed& f, int i, const char* text) { climate::take(f, i, text, true, 1000); }
static void numbers() {
    num("integer", "{\"ACCompressor\":1}", "ACCompressor", false, "1");
    num("negative", "{\"a\":-3}", "a", false, "-3");
    num("six characters", "{\"a\":123456}", "a", false, "123456");
    num("temperature", "{\"t\":21.5}", "t", true, "21.5");
    num("whole temperature", "{\"t\":21}", "t", true, "21");
    num("below zero", "{\"t\":-12.5}", "t", true, "-12.5");
    num("seven characters", "{\"t\":-1234.5}", "t", true, "-1234.5");
    num("spaces", "{ \"a\" : 4 , \"b\" : 5 } ", "a", false, "4");
    num("in an object", "{\"o\":{\"maxCool\":0,\"defrost\":7}}", "defrost", false, "7");
    num("after a longer key", "{\"defrostRear\":1,\"defrost\":2}", "defrost", false, "2");
    num("the longer key", "{\"defrostRear\":1,\"defrost\":2}", "defrostRear", false, "1");
    num("the key as a value before it", "{\"x\":\"a\",\"a\":3}", "a", false, "3");
    num("a brace in a string", "{\"x\":\"}[\",\"a\":3}", "a", false, "3");
    // every one of these gives "-" for the key a
    static const char* const bad[] = {
        "", "{", "}", "{}", "\"a\":1", "{\"a\":1", "{\"a\":", "{\"a\"", "{\"a", "{\"", "\"a\":1}", "{a:1}", "{\"a:1}", "{a\":1}",
        "{\"a\"1}", "{\"a\"::1}", "{\"a\":}", "{\"a\":-}", "{\"a\":--1}", "{\"a\":+1}", "{\"a\":.5}", "{\"a\":1e5}", "{\"a\":1E-5}",
        "{\"a\":0x10}", "{\"a\":nan}", "{\"a\":true}", "{\"a\":null}", "{\"a\":\"1\"}", "{\"a\":{\"b\":1}}", "{\"a\":[1]}",
        "{\"a\":1 2}", "{\"a\":1x}", "{\"a\":1234567}", "{\"a\":-123456}", "{\"a\":99999999999999999999999999999}", "{\"a\":1}}",
        "{\"a\":1}x", "{\"a\":1}{\"a\":1}", "{{\"a\":1}", "{\"aa\":1}", "{\"xa\":1}", "{\"A\":1}", "{\"a \":1}", "{\"x\":\"a\"}",
        "{\"x\":\"\\\"a\\\":1\"}", "{\"x\":\"\\", "{\"a\":1,\"x\":\"}", "{\"a\":1,\"a\":2}", "{\"error\":400}",
        "{\"a\":1,\"error\":400}", "{\"o\":{\"a\":1,\"error\":1}}", "error", "{\"a\":1?" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        num("nasty", bad[i], "a", false, "-");
        num("nasty, as a temperature", bad[i], "a", true, !strcmp(bad[i], "{\"a\":-123456}") ? "-123456" : !strcmp(bad[i], "{\"a\":1234567}") ? "1234567" : "-");
    }
    num("a dot in an integer", "{\"a\":1.5}", "a", false, "-");
    num("a dot and nothing", "{\"t\":21.}", "t", true, "-");
    num("two dots", "{\"t\":2.1.5}", "t", true, "-");
    num("eight characters", "{\"t\":12345.67}", "t", true, "-");
    num("very long", "{\"a\":" + string(240, '1') + "}", "a", false, "-");
    // the longest text the plugin keeps, and every cut of a whole one
    const string longest = "{\"x\":\"" + string(climate::kText - 1 - 14, 'y') + "\",\"a\":9}";
    check("the longest text is as long as said", longest.size() == climate::kText - 1);
    num("the longest text", longest, "a", false, "9");
    const string whole = "{\"driverSettings\":{\"desiredTemperature\":21.5,\"program\":5}}";
    for (size_t n = 0; n < whole.size(); ++n) num("cut off", whole.substr(0, n), "desiredTemperature", true, "-");
    for (size_t n = 0; n < whole.size(); ++n) num("cut at the front", whole.substr(n + 1), "program", false, "-");
    // no end within kText: nothing past it is read
    char* open = new char[climate::kText];
    memset(open, 'y', climate::kText);
    memcpy(open, "{\"a\":1,\"", 8);
    char out[climate::kNum];
    climate::number(open, "a", false, out);
    check("no end in a string", !strcmp(out, "-"));
    memset(open, ' ', climate::kText);
    memcpy(open, "{\"a\":1}", 7);
    climate::number(open, "a", false, out);
    check("no end after the object", !strcmp(out, "-"));
    delete[] open;
}
static void values(const string& bus4) {
    static climate::Feed f;
    memset(&f, 0, sizeof(f));
    set(f, 0, "{\"seatHeatDriver\":2}");
    set(f, 1, "{\"seatHeatPassenger\":0}");
    set(f, 2, "{\"driverSettings\":{\"desiredTemperature\":21.5,\"program\":5,\"automaticBlower\":1}}");
    set(f, 3, "{\"passengerSettings\":{\"desiredTemperature\":19.0,\"program\":3,\"automaticBlower\":0}}");
    set(f, 4, "{\"ACCompressor\":1}");
    set(f, 5, "{\"ACMode\":{\"maxCool\":0,\"recirculation\":1,\"defrost\":0}}");
    set(f, 9, "{\"defrostRear\":0}");
    set(f, 10, "{\"temperatureInterior\":21.3}");
    const char* const b = "Climate bus: 12 msg, 5 functions, last 222, 4 s ago";
    const char* const all[] = {b, "Car data: 8 of 11 names, 8 values", "A/C 1, recirculation 1, max cool 0, defrost 0, rear 0",
                               "Set 21.5 / 19.0, blower auto 1 / 0, program 5 / 3", "Inside 21.3, outside 3.5, seat heat 2 / 0"};
    const char* const ext = "{\"temperatureExterior\":3.5}";
    five("all values", bus4, 100, climate::kRuns, f, ext, all);
    five("all values, the guard's file still there", bus4, 100, climate::kTry, f, ext, all);
    const char* const blocked[] = {b, "Car data: off, the last try did not finish", "Untick and tick the box to try again", "", ""};
    five("blocked: no values", bus4, 100, climate::kBlocked, f, ext, blocked);
    const char* const noFile[] = {b, "Car data: off, its guard file could not be written", "Untick and tick the box to try again", "", ""};
    five("no guard file: no values", bus4, 100, climate::kNoFile, f, ext, noFile);
    const char* const soon[] = {b, "Car data: starts in a moment", "", "", ""};
    five("before the names are asked for: no values", bus4, 100, climate::kStart, f, ext, soon);
    five("just ticked: no values", bus4, 100, climate::kIdle, f, ext, soon);
    // some missing, an error answer, broken texts: each "-" by itself; a later value replaces the earlier one
    set(f, 0, "{\"error\":400}");
    set(f, 2, "{\"driverSettings\":{\"desiredTemperature\":21.5,\"prog");
    set(f, 3, "{\"passengerSettings\":{\"desiredTemperature\":2e1,\"program\":-1}}");
    set(f, 5, "{\"ACMode\":{\"recirculation\":0}}");
    f.last[9][0] = 0;
    set(f, 10, "not json");
    const char* const part[] = {b, "Car data: 8 of 11 names, 12 values", "A/C 1, recirculation 0, max cool -, defrost -, rear -",
                                "Set - / -, blower auto - / -, program - / -1", "Inside -, outside -, seat heat - / 0"};
    five("partly missing", bus4, 100, climate::kRuns, f, "{\"error\":400}", part);
    for (int i = 0; i < climate::kNames; ++i) set(f, i, "{\"error\":400}");
    char got[climate::kLines][daynight::kWidth];
    climate::lines(bus4.c_str(), 100, climate::kRuns, f, "", got);
    check("error answers: all -", !strcmp(got[2], kNone1) && !strcmp(got[3], kNone2) && !strcmp(got[4], kNone3));
    // the longest numbers: longer than the screen shows, but whole within a line's buffer
    set(f, 2, "{\"desiredTemperature\":-1234.5,\"program\":123456,\"automaticBlower\":123456}");
    set(f, 3, "{\"desiredTemperature\":-1234.5,\"program\":123456,\"automaticBlower\":123456}");
    set(f, 4, "{\"ACCompressor\":123456}");
    set(f, 5, "{\"maxCool\":123456,\"recirculation\":123456,\"defrost\":123456}");
    set(f, 9, "{\"defrostRear\":123456}");
    climate::lines(bus4.c_str(), 100, climate::kRuns, f, "", got);
    check("longest: line 1", !strcmp(got[2], "A/C 123456, recirculation 123456, max cool 123456, defrost 123456, rear 123456"));
    check("longest: line 2", !strcmp(got[3], "Set -1234.5 / -1234.5, blower auto 123456 / 123456, program 123456 / 123456"));
}

// ---- the page's XML
static int times(const string& s, const string& what) {
    int n = 0;
    for (size_t at = s.find(what); at != string::npos; at = s.find(what, at + 1)) ++n;
    return n;
}
static void page() {
    string path = __FILE__;
    path.erase(path.find_last_of('/') + 1);
    path += "NbtAndroidAuto.xml";
    FILE* const in = fopen(path.c_str(), "rb");
    check("the page's XML opens", in != 0);
    if (!in) return;
    string xml;
    char b[4096];
    for (size_t n; (n = fread(b, 1, sizeof(b), in)) > 0;) xml.append(b, n);
    fclose(in);
    static const char* const label[climate::kLines] = {"5024", "5025", "5026", "5029", "5030"};
    static const char* const model[climate::kLines] = {"6084", "6085", "6086", "6089", "6090"};
    size_t at = xml.find("<checkbox id=\"4487\"");
    check("the climate box is in the XML", at != string::npos);
    for (int i = 0; i < climate::kLines; ++i) {
        const string l = string("<label id=\"") + label[i] + "\" model=\"" + model[i] + "\" text=\"\">";
        const size_t next = xml.find(l);
        check("its lines follow in order", next != string::npos && at != string::npos && next > at);
        at = next;
        check("a label id used once", times(xml, string(" id=\"") + label[i] + "\"") == 1);
        check("a model id used once", times(xml, string(" id=\"") + model[i] + "\"") == 1);
        check("its model declared and used once", times(xml, string("<raDataModel id=\"") + model[i] + "\"/>") == 1 &&
                                                  times(xml, string("model=\"") + model[i] + "\"") == 1);
    }
}
static void bus(const char* what, const string& text, long long now, const char* want) {
    is(what, text, now, climate::kRuns, 7, 31, want, "Car data: 7 of 11 names, 31 values", "");
}

int main() {
    const string rest = "222 AirConditionDRStatus count=12 age_at=96 op=C last=01\nup=97\n";
    const string first = "climate msgs=12 functions=5 other=0 age_at=96 last=222\n";
    bus("as nbt_knob writes it", first + rest, 100, "Climate bus: 12 msg, 5 functions, last 222, 4 s ago");
    bus("one function", "climate msgs=1 functions=1 other=0 age_at=100 last=C01\n", 100, "Climate bus: 1 msg, 1 function, last C01, just now");
    bus("nothing heard", "climate msgs=0 functions=0 other=0 age_at=0 last=\nup=5\n", 100, "Climate bus: no message yet");
    bus("no file", "", 100, kWait);
    bus("minutes", "climate msgs=9 functions=2 other=0 age_at=40 last=25A\n", 100, "Climate bus: 9 msg, 2 functions, last 25A, 1 min ago");
    bus("another file", "C31 count=1 age_at=90 last=01\n", 100, kWait);
    bus("no last function", "climate msgs=3 functions=1 other=0 age_at=1 last=\n", 100, kWait);
    bus("not hex", "climate msgs=3 functions=1 other=0 age_at=1 last=2Z2\n", 100, kWait);
    bus("a longer one", "climate msgs=3 functions=1 other=0 age_at=1 last=2222\n", 100, kWait);
    bus("garbage", "\xff\xfe%s%n%s\nclimate \n", 100, kWait);
    for (size_t n = 0; n < first.size(); ++n) bus("cut off", first.substr(0, n), 100, kWait);
    bus("the longest", "climate msgs=9999999 functions=32 other=4294967295 age_at=1 last=FFF\n", 3000000,
        "Climate bus: 9999999 msg, 32 functions, last FFF, 833 h ago");
    numbers();
    values(first);
    page();
    const char* const b = "Climate bus: 12 msg, 5 functions, last 222, 4 s ago";
    is("before the names are asked for", first, 100, climate::kStart, 0, 0, b, "Car data: starts in a moment", "");
    is("just ticked", first, 100, climate::kIdle, 0, 0, b, "Car data: starts in a moment", "");
    is("asked for", first, 100, climate::kTry, 0, 0, b, "Car data: 0 of 11 names, 0 values", "");
    is("one value", first, 100, climate::kTry, 1, 1, b, "Car data: 1 of 11 names, 1 value", "");
    is("the last try did not finish", first, 100, climate::kBlocked, 0, 0, b, "Car data: off, the last try did not finish", "Untick and tick the box to try again");
    is("no guard file", first, 100, climate::kNoFile, 0, 0, b, "Car data: off, its guard file could not be written", "Untick and tick the box to try again");

    // the box: its file, its ids, no id used twice
    using namespace settings;
    int box = -1;
    bool twice = false;
    for (int i = 0; i < kBoxCount; ++i) {
        if (kBoxes[i].flag == kFlagClimateLog) box = i;
        for (int j = 0; j < i; ++j)
            twice = twice || kBoxes[i].action == kBoxes[j].action || kBoxes[i].model == kBoxes[j].model || kBoxes[i].action == kBoxes[j].model || kBoxes[i].model == kBoxes[j].action;
    }
    check("the box", box >= 0 && kBoxes[box].action == 4488 && kBoxes[box].model == 4489 && kBoxes[box].tickedWhenSet && !twice);
    check("its file", !strcmp(kFlagFile[kFlagClimateLog], "climate-log") && !strcmp(kFlagFile[kFlagDayNightLog], "daynight-log"));
    char top[] = "/tmp/tcpXXXXXX";
    if (!mkdtemp(top)) return 1;
    g_top = top;
    const string pkg = string(top) + kPkgDir;
    if (system(("mkdir -p " + pkg).c_str())) return 1;
    check("off without the file", !boxTicked(box));
    flagWrite(kFlagClimateLog, true);
    check("ticked: the file", boxTicked(box) && !access((pkg + "climate-log").c_str(), F_OK) && !flagSet(kFlagDayNightLog));
    resetAll();
    check("Reset values: off", !boxTicked(box) && access((pkg + "climate-log").c_str(), F_OK));
    if (system((string("rm -r ") + top).c_str())) return 1;
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
