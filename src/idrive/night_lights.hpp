// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
// night_lights.hpp - Suggested Appearance "Automatic (Parking Light)" and "Automatic (Light Sensor)" (Display, color-scheme
// "auto-parking" / "auto-sensor", settings.hpp schemeCountsParking): the plugin's /fs/ram3/nbt-aa-headlights and, for the
// phones, /fs/ram3/nbt-aa-night, which the Automatic options follow, Light Sensor only until the car's day / night signal is known
// (aa_video_capture.cpp car_night, cp_airplay.c night_wanted: they take "auto-parking" as Automatic; '"headlights":'
// and a digit, 0 = day, anything else = night; nbt_cluster draws again when the first one changes), with CDS
// controls.lights' "parking" folded in, so the readers stay as they are and a forced Always Light / Always Dark
// still wins. Some cars keep controls.headlights 0 with the parking lights on;
// controls.lights '{"lights":{"brights":0,"parking":P,"frontFog":0,"rearFog":0}}' had P 1 with the parking lights and
// with the low beam on one F10 (switch off 0 / parking lights 0 / low beam 1 for headlights, 0 / 1 / 1 for parking).
// The rule car-tested on one F10 (2026-12-19, then a checkbox of its own); with Automatic, the default, the
// plugin writes both without this (aa_entry_plugin.cpp nightStep). controls.lights is followed with every choice, so the
// rule goes on and off as the option is picked (rule()): off, the parking value is kept but not used.
//   parking not known yet (no value, or none with a readable "parking"), or the rule off: the headlights' text as it
//                         came and its '\n', as without the option (only written when a headlights value comes)
//   parking known:        '{"headlights":N}', N = the headlights' number when it is not 0, else 1 with the parking
//                         lights on, else 0 (also when the headlights' value is missing or an error answer)
// Either value may come first. That text is nbt-aa-headlights'. The phones get the numbers through a Held each: "off" has to
// stand for 2 s with the ignition on. Pure, host-tested (test_night_lights_host.cpp).
#ifndef NBT_NIGHT_LIGHTS_HPP
#define NBT_NIGHT_LIGHTS_HPP

#include <stdio.h>
#include <string.h>

namespace nightlights {

struct Lights {
    char raw[160];    // the last controls.headlights text ("" none yet)
    int headlights;   // its number, -1 none or not readable
    int parking;      // controls.lights' "parking", -1 not known yet
    bool came;        // a controls.headlights value came (raw is it)
    bool on;          // the rule in effect: the choice is still one that counts the parking lights
};

inline void clear(Lights& l) { l.raw[0] = 0; l.headlights = -1; l.parking = -1; l.came = false; l.on = true; }
// the number after "key": in a CDS value ('{"lights":{"brights":0,"parking":1,...}}'), -1 if there is none
inline int field(const char* text, const char* key) {
    if (!text || !key) return -1;
    char k[32];
    const int kn = snprintf(k, sizeof(k), "\"%s\":", key);
    if (kn <= 0 || kn >= (int)sizeof(k)) return -1;
    const char* p = strstr(text, k);
    if (!p) return -1;
    p += kn;
    while (*p == ' ') ++p;
    if (*p < '0' || *p > '9') return -1;
    int n = 0;
    while (*p >= '0' && *p <= '9' && n < 100000) n = n * 10 + (*p++ - '0');
    return n;
}
// a controls.headlights value
inline void headlights(Lights& l, const char* text) {
    snprintf(l.raw, sizeof(l.raw), "%s", text ? text : "");
    l.headlights = field(l.raw, "headlights");
    l.came = true;
}
// a controls.lights value; false: no readable "parking" (nothing changed) or the same as before
inline bool parking(Lights& l, const char* text) {
    const int p = field(text, "parking");
    if (p < 0 || p == l.parking) return false;
    l.parking = p;
    return true;
}
// the choice now (on: still one that counts the parking lights); true: the rule changed, the file is due again (written()).
// atStart false (controls.lights not subscribed at the start): nothing changes; the plugin always subscribes it
inline bool rule(Lights& l, bool atStart, bool on) {
    if (!atStart || on == l.on) return false;
    l.on = on;
    return true;
}
// a value came since clear(): there is a file to write again; none, the readers have no file of this start yet
inline bool written(const Lights& l) { return l.came || l.parking >= 0; }
// what goes into the file, with its '\n'
inline size_t text(const Lights& l, char* out, size_t size) {
    int n;
    out[0] = 0;
    if (!l.on || l.parking < 0)
        n = snprintf(out, size, "%s\n", l.raw);
    else
        n = snprintf(out, size, "{\"headlights\":%d}\n", l.headlights > 0 ? l.headlights : l.parking > 0 ? 1 : 0);
    if (n <= 0) return 0;
    return (size_t)n < size ? (size_t)n : size - 1;
}
// the same as a number for the phones, whatever is chosen: 0 day, else night, -1 parking not known yet
inline int folded(const Lights& l) { return l.parking < 0 ? -1 : l.headlights > 0 ? l.headlights : l.parking > 0 ? 1 : 0; }

// A value for the phones (0 day, above 0 night, -1 none yet) and what they are told of it. The plugin has one for each thing
// a choice goes by (the headlights, the parking lights with them, the car's day / night signal) and keeps all of them, so an
// option picked says at once what it would say had it been chosen all along, also with the ignition off.
struct Held {
    int now, said;
    long long ms;     // when now came (CLOCK_MONOTONIC)
};
inline void came(Held& h, int v, long long now) { h.now = v; h.ms = now; }
// "off" counts only after 2 s with the ignition on (why: aa_entry_plugin.cpp, nightStep), all else at once.
// running: the ignition is on; powerMs: the key's or the display's last change
inline void settle(Held& h, bool running, long long powerMs, long long now) {
    if (h.said > 0 && !h.now && (!running || now - h.ms < 2000 || now - powerMs < 2000)) return;
    h.said = h.now;
}

}   // namespace nightlights

#endif
