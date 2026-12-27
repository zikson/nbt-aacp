// Host test of night_lights.hpp, the plugin's headlights file with Suggested Appearance "Automatic (Parking Light)" or
// "Automatic (Light Sensor)" chosen, and of those choices in settings.hpp (the saved values of before keep their meaning).
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//   g++ -Wall -Wextra -Isrc/idrive src/idrive/test_night_lights_host.cpp -o /tmp/tnl && /tmp/tnl
#include "night_lights.hpp"
#include "settings.hpp"
#include <stdlib.h>
#include <string>
#include <string.h>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }
static bool is(const nightlights::Lights& l, const char* want) {
    char b[200];
    const size_t n = nightlights::text(l, b, sizeof(b));
    return n == strlen(want) && !strcmp(b, want);
}
// what the session and nbt_carplay make of the file (car_night / night_wanted): 1 night, 0 day, -1 unknown
static int reader(const nightlights::Lights& l) {
    char b[200];
    nightlights::text(l, b, sizeof(b));
    const char* p = strstr(b, "\"headlights\":");
    if (!p || p[13] < '0' || p[13] > '9') return -1;
    return atoi(p + 13) != 0 ? 1 : 0;
}
static const char* lights(int parking) {
    static char b[96];
    snprintf(b, sizeof(b), "{\"lights\":{\"brights\":0,\"parking\":%d,\"frontFog\":0,\"rearFog\":0}}", parking);
    return b;
}

// Suggested Appearance as the package file has it (0: no file), and as a pick writes it
static std::string g_scheme;
static int saved(const char* text) {
    unlink(g_scheme.c_str());
    if (text) { FILE* f = fopen(g_scheme.c_str(), "wb"); if (f) { fputs(text, f); fclose(f); } }
    return settings::choiceGet(settings::kChoices[settings::kSchemeChoice]);
}
static bool picked(int row, const char* want) {
    char b[32] = "";
    settings::choiceSet(settings::kChoices[settings::kSchemeChoice], row);
    FILE* f = fopen(g_scheme.c_str(), "rb");
    if (!f) return !want;
    b[fread(b, 1, sizeof(b) - 1, f)] = 0;
    fclose(f);
    return want && !strcmp(b, want) && settings::choiceGet(settings::kChoices[settings::kSchemeChoice]) == row;
}
// the file with that choice saved at the plugin's start and the parking lights on, the headlights' own value 0
static nightlights::Lights started(const char* scheme) {
    nightlights::Lights l;
    nightlights::clear(l);
    const bool atStart = settings::schemeCountsParking(saved(scheme));
    nightlights::headlights(l, "{\"headlights\":0}");
    if (atStart) nightlights::parking(l, lights(1));   // its value counts only then
    return l;
}
// another choice picked while it runs; true: the file is written again
static bool changed(nightlights::Lights& l, const char* first, const char* scheme) {
    const bool atStart = settings::schemeCountsParking(saved(first));
    return nightlights::rule(l, atStart, settings::schemeCountsParking(saved(scheme)));
}
static void choice() {
    using namespace settings;
    const Choice& c = kChoices[kSchemeChoice];
    char base[] = "/tmp/nbt-night-XXXXXX";
    const std::string at = mkdtemp(base), pkg = at + "/var/opt/hmi/data/rw/NbtAndroidAutoRT";
    if (system(("mkdir -p " + pkg).c_str()) != 0) { check("a folder to work in", false); return; }
    g_top = at.c_str();
    g_scheme = pkg + "/color-scheme";
    check("the row and its parking option", !strcmp(c.file, "color-scheme") && c.n == 5 && c.def == 0 &&
          c.n == (int)(sizeof(kSchemeValues) / sizeof(kSchemeValues[0])) && c.n == (int)(sizeof(kSchemeShown) / sizeof(kSchemeShown[0])) &&
          c.n == (int)(sizeof(kSchemeTitles) / sizeof(kSchemeTitles[0])) && c.n == (int)(sizeof(kSchemeAbout) / sizeof(kSchemeAbout[0])) &&
          !strcmp(c.values[kSchemeParking], "auto-parking"));
    check("no file, auto, an unknown word: Automatic, as before", !strcmp(c.titles[saved(0)], "Automatic") &&
          !strcmp(c.titles[saved("auto\n")], "Automatic") && !strcmp(c.titles[saved("")], "Automatic") &&
          !strcmp(c.titles[saved("dusk\n")], "Automatic"));
    check("day and night as before", !strcmp(c.titles[saved("day\n")], "Always Light") && !strcmp(c.titles[saved("day")], "Always Light") &&
          !strcmp(c.titles[saved("night\n")], "Always Dark") && !strcmp(c.titles[saved("night\r\n")], "Always Dark"));
    check("the light sensor", !strcmp(c.titles[saved("auto-sensor\n")], "Automatic (Light Sensor)"));
    check("none of them is the parking option, auto-parking is", saved(0) != kSchemeParking && saved("auto\n") != kSchemeParking &&
          saved("day\n") != kSchemeParking && saved("night\n") != kSchemeParking &&
          saved("auto-sensor\n") != kSchemeParking && saved("auto-parking\n") == kSchemeParking);
    check("a pick writes the word, none for Automatic", picked(1, "auto-parking\n") && picked(2, "auto-sensor\n") &&
          picked(3, "day\n") && picked(4, "night\n") && picked(0, 0));
    check("the sensor option's index", !strcmp(c.values[kSchemeSensor], "auto-sensor") && saved("auto-sensor\n") == kSchemeSensor);
    check("the parking lights count with Parking Light and Light Sensor", reader(started("auto-parking\n")) == 1 &&
          reader(started("auto-sensor\n")) == 1);
    check("not with Automatic, Always Light, Always Dark or an unknown word", reader(started(0)) == 0 &&
          reader(started("auto\n")) == 0 && reader(started("day\n")) == 0 && reader(started("night\n")) == 0 &&
          reader(started("dusk\n")) == 0);
    nightlights::Lights l = started("auto-sensor\n");
    check("Light Sensor to Parking Light and back: nothing to write", !changed(l, "auto-sensor\n", "auto-parking\n") &&
          !changed(l, "auto-sensor\n", "auto-sensor\n") && reader(l) == 1);
    check("Light Sensor to Automatic: the headlights only, at once", changed(l, "auto-sensor\n", 0) && reader(l) == 0);
    check("back to Light Sensor: they count again", changed(l, "auto-sensor\n", "auto-sensor\n") && reader(l) == 1);
    check("to Always Light and Always Dark: they do not", changed(l, "auto-sensor\n", "day\n") && reader(l) == 0 &&
          !changed(l, "auto-sensor\n", "night\n") && reader(l) == 0);
    l = started(0);
    check("Automatic at the start, Light Sensor picked: from the next start", !changed(l, 0, "auto-sensor\n") && reader(l) == 0);
    for (int i = 0; i < c.n; ++i) check("the line under an option fits (46 letters: the list in the emulator, 2026-12-26)", strlen(c.about[i]) <= 46);
    check("Reset values: Automatic again", saved("auto-parking\n") == kSchemeParking && (resetAll(), choiceGet(c) == 0));
    g_top = "";
    if (system(("rm -rf " + at).c_str()) != 0) {}
}

// the plugin's nightStep with the car's values: what the phones are told by each option (night_mode.h: Light Sensor by the
// car's signal once it is known), the ignition as driving.keyPosition says it
struct Car {
    nightlights::Lights l;
    nightlights::Held head, park, car;
    bool running;
    long long power, now;
    Car() : running(true), power(-100000), now(100000) {
        const nightlights::Held none = {-1, -1, 0};
        nightlights::clear(l);
        head = park = car = none;
    }
    void step() {
        nightlights::settle(head, running, power, now);
        nightlights::settle(park, running, power, now);
        nightlights::settle(car, running, power, now);
    }
    void low(int v) {
        char b[32];
        snprintf(b, sizeof(b), "{\"headlights\":%d}", v);
        nightlights::headlights(l, b);
        nightlights::came(head, v, now);
        nightlights::came(park, nightlights::folded(l), now);
        step();
    }
    void parking(int v) {
        if (nightlights::parking(l, lights(v))) nightlights::came(park, nightlights::folded(l), now);
        step();
    }
    void signal(int night) { nightlights::came(car, night, now); step(); }
    void key(bool on) { running = on; power = now; step(); }
    void wait(long long ms) { for (const long long end = now + ms; now < end;) { now += 250; step(); } }
    int parkingLight() const { return park.now >= 0 ? park.said : head.said; }
    int lightSensor() const { return car.said >= 0 ? car.said : parkingLight(); }
    bool are(int automatic, int byParking, int sensor) const {
        return head.said == automatic && parkingLight() == byParking && lightSensor() == sensor;
    }
};
static void phones() {
    Car c;
    check("nothing known yet", c.are(-1, -1, -1));
    c.low(0);
    check("the first value at once, day too", c.are(0, 0, 0));
    c.parking(1);
    check("parking lights on: at once with the two, not with Automatic", c.are(0, 1, 1));
    c.low(1);
    check("low beam: night with all", c.are(1, 1, 1));
    c.signal(0);
    check("the car says day, low beam on: day by the sensor only", c.are(1, 1, 0));
    c.signal(1);
    check("the car says night", c.are(1, 1, 1));
    // the ignition off at night: the lights go before its own message, the car's signal with them
    c.low(0); c.parking(0); c.signal(0);
    check("lights off: still night", c.are(1, 1, 1));
    c.wait(250); c.key(false); c.wait(3600000);
    check("ignition off: night for as long as it is off", c.are(1, 1, 1));
    c.key(true); c.wait(1000);
    check("ignition on, no lights yet: still night", c.are(1, 1, 1));
    c.low(1); c.parking(1); c.signal(1); c.wait(5000);
    check("the lights came back: never day between", c.are(1, 1, 1));
    // ... and the ignition's message first
    c.key(false); c.wait(250); c.low(0); c.parking(0); c.signal(0); c.wait(60000);
    check("ignition off first: night", c.are(1, 1, 1));
    c.key(true); c.wait(1750);
    check("on again by day: night for 2 s", c.are(1, 1, 1));
    c.wait(500);
    check("then day", c.are(0, 0, 0));
    c.signal(1); c.parking(1);
    check("night at once", c.are(0, 1, 1));
    c.signal(0); c.parking(0); c.wait(1750);
    check("off while driving: 2 s", c.are(0, 1, 1));
    c.wait(250);
    check("then day with all", c.are(0, 0, 0));
    c.parking(1); c.key(false);
    c.parking(0); c.wait(10000);
    check("only the parking lights were on, ignition off: a pick of Automatic is day, as if chosen all along", c.are(0, 1, 0));
    c.key(false); c.signal(1); c.low(1);
    check("night with the ignition off: at once", c.are(1, 1, 1));
    Car d;
    d.parking(1);
    check("parking lights before any headlights value", d.are(-1, 1, 1));
    Car e;
    e.low(1); e.running = false; e.low(0); e.wait(5000);
    check("no parking value: all by the headlights, held too", e.are(1, 1, 1));
}

int main() {
    choice();
    phones();
    nightlights::Lights l;
    nightlights::clear(l);
    check("nothing yet: an empty line, as before", is(l, "\n") && reader(l) == -1);

    // without a parking value: the headlights' text as it came, byte for byte
    nightlights::headlights(l, "{\"headlights\":0}");
    check("headlights 0 as it came", is(l, "{\"headlights\":0}\n") && reader(l) == 0);
    nightlights::headlights(l, "{\"headlights\":1}");
    check("headlights 1 as it came", is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    nightlights::headlights(l, "{\"error\":400}");
    check("an error answer as it came: unknown", is(l, "{\"error\":400}\n") && reader(l) == -1);
    check("a value without parking changes nothing", !nightlights::parking(l, "{\"error\":400}") && l.parking == -1 &&
          !nightlights::parking(l, "{\"lights\":{\"brights\":1}}") && !nightlights::parking(l, "") &&
          !nightlights::parking(l, 0) && !nightlights::parking(l, "{\"parking\":x}") && is(l, "{\"error\":400}\n"));

    // headlights first, then the lights
    nightlights::clear(l);
    nightlights::headlights(l, "{\"headlights\":0}");
    check("parking lights on: night", nightlights::parking(l, lights(1)) && is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    check("the same parking again: no write", !nightlights::parking(l, lights(1)));
    nightlights::headlights(l, "{\"headlights\":1}");
    check("low beam on as well", is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    nightlights::headlights(l, "{\"headlights\":0}");
    check("back to the parking lights", is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    check("all off: day", nightlights::parking(l, lights(0)) && is(l, "{\"headlights\":0}\n") && reader(l) == 0);
    nightlights::headlights(l, "{\"headlights\":1}");
    check("headlights alone still night", is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    check("a lights value without parking keeps the last", !nightlights::parking(l, "{\"error\":400}") && l.parking == 0);

    // the lights first, no headlights value yet
    nightlights::clear(l);
    check("parking lights first: night", nightlights::parking(l, lights(1)) && is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    check("then off: day again", nightlights::parking(l, lights(0)) && is(l, "{\"headlights\":0}\n") && reader(l) == 0);
    nightlights::headlights(l, "{\"headlights\":0}");
    check("then the headlights", is(l, "{\"headlights\":0}\n") && reader(l) == 0);

    // an error answer for the headlights with the parking value known
    nightlights::clear(l);
    nightlights::headlights(l, "{\"error\":400}");
    nightlights::parking(l, lights(1));
    check("error answer, parking lights on: night", is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    nightlights::parking(l, lights(0));
    check("error answer, parking off: day", is(l, "{\"headlights\":0}\n") && reader(l) == 0);

    // chosen at the start, then another option picked (the menu, or the web menu read again with a value)
    nightlights::clear(l);
    check("a new start: the rule on, nothing written yet", l.on && !nightlights::written(l) &&
          !nightlights::rule(l, true, true));
    nightlights::headlights(l, "{\"headlights\":0}");
    nightlights::parking(l, lights(1));
    check("parking lights on: night", is(l, "{\"headlights\":1}\n") && reader(l) == 1 && nightlights::written(l));
    check("switched away: one change, at once", nightlights::rule(l, true, false) && !l.on && !nightlights::rule(l, true, false));
    check("switched away: the headlights' own text, day", is(l, "{\"headlights\":0}\n") && reader(l) == 0);
    nightlights::headlights(l, "{\"error\":400}");
    check("switched away: an error answer as it came", is(l, "{\"error\":400}\n") && reader(l) == -1);
    nightlights::headlights(l, "{\"headlights\":0}");
    check("switched away: the parking value is kept, not used", nightlights::parking(l, lights(0)) && l.parking == 0 &&
          nightlights::parking(l, lights(1)) && l.parking == 1 && is(l, "{\"headlights\":0}\n") && reader(l) == 0);
    check("switched back: one change, at once", nightlights::rule(l, true, true) && l.on && !nightlights::rule(l, true, true));
    check("switched back: the last parking value folded in again", is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    nightlights::rule(l, true, false);
    nightlights::headlights(l, "{\"headlights\":1}");
    check("switched away: the low beam still night", is(l, "{\"headlights\":1}\n") && reader(l) == 1);
    nightlights::clear(l);
    nightlights::parking(l, lights(1));
    check("switched away before any headlights value: an empty line, unknown",
          nightlights::rule(l, true, false) && nightlights::written(l) && is(l, "\n") && reader(l) == -1);

    // not chosen at the start (controls.lights not subscribed): a pick changes nothing until the next start
    nightlights::clear(l);
    nightlights::headlights(l, "{\"headlights\":0}");
    check("never chosen at the start: no change either way", !nightlights::rule(l, false, false) &&
          !nightlights::rule(l, false, true) && l.on && is(l, "{\"headlights\":0}\n") && reader(l) == 0);

    // parsing
    check("field: the key's number, not the first", nightlights::field(lights(1), "parking") == 1 &&
          nightlights::field("{\"lights\":{\"brights\":1,\"parking\":0}}", "parking") == 0);
    check("field: a space after the colon", nightlights::field("{\"parking\": 2}", "parking") == 2);
    check("field: missing or not a number", nightlights::field("{\"lights\":{}}", "parking") == -1 &&
          nightlights::field("{\"parking\":-1}", "parking") == -1 && nightlights::field("{\"parking\":", "parking") == -1 &&
          nightlights::field("{\"parkingX\":1}", "parking") == -1);
    check("field: no overflow", nightlights::field("{\"parking\":99999999999999999999}", "parking") > 0);
    char big[400];
    memset(big, 'a', sizeof(big));
    big[sizeof(big) - 1] = 0;
    nightlights::clear(l);
    nightlights::headlights(l, big);
    char out[8];
    check("a long value is cut, never overrun", strlen(l.raw) == sizeof(l.raw) - 1 && nightlights::text(l, out, sizeof(out)) == sizeof(out) - 1 &&
          out[sizeof(out) - 1] == 0);
    nightlights::headlights(l, 0);
    check("no text: an empty line, as before", !l.raw[0] && l.headlights == -1 && is(l, "\n") && reader(l) == -1);

    printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_n, g_fail);
    return g_fail ? 1 : 0;
}
