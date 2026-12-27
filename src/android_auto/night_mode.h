/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * night_mode.h - Display > "Suggested Appearance": whether the phone is told night or day. One rule for Android Auto
 * (aa_video_capture.cpp, car_night; the colours of its volume look: nbt_decoder.c, vol_day) and CarPlay (cp_airplay.c,
 * night_wanted); nbt_knob writes one of its files. Plain C that is also C++, static inline, no state, no files: the readers pass each file's text (0: no file, or nothing in it).
 *
 *   NBT_NIGHT_SCHEME_FILE          "night" / "day": always; "auto-sensor": by the car's own day / night signal, by the
 *                                  headlights while it has not come; anything else or none: Automatic, the headlights
 *                                  ("auto-parking" too). With auto-parking and auto-sensor the plugin counts the parking
 *                                  lights in the headlights' file
 *   NBT_NIGHT_CAR_FILE             the car's signal, which its displays follow (dark outside and the lights on): "1" day,
 *                                  "2" night; not there before the car has sent it (at a change, or when nbt_knob asks).
 *                                  nbt_knob hears it (NBT_NIGHT_SIGNAL_FILE), the plugin passes it on with auto-sensor
 *   NBT_NIGHT_LIGHTS_FILE          (the HMI plugin, CDS controls.headlights) '{"headlights":N}': 0 day, else night
 * In the last two "day" counts after 2 s with the ignition on (aa_entry_plugin.cpp nightStep): switching it off at night
 * takes the lights with it, and the phone stays dark.
 * Host test: test_night_mode_host.c. */
#ifndef NBT_NIGHT_MODE_H
#define NBT_NIGHT_MODE_H

#include <stdlib.h>
#include <string.h>

#define NBT_NIGHT_SCHEME_FILE "/var/opt/hmi/data/rw/NbtAndroidAutoRT/color-scheme"
#define NBT_NIGHT_LIGHTS_FILE "/fs/ram3/nbt-aa-night"
#define NBT_NIGHT_CAR_FILE "/fs/ram3/nbt-aa-night-car"
#define NBT_NIGHT_SIGNAL_FILE "/fs/ram3/nbt-aa-daynight-car"

/* the scheme goes by the car's signal: only then its file is worth reading */
static inline int nbt_night_by_car(const char* scheme)
{
    return scheme && !strncmp(scheme, "auto-sensor", 11);
}

/* 1 night, 0 day, -1 unknown (no value to go by: the phone keeps what it has). why (or 0): what decided, for the log;
 * left alone with -1 */
static inline int nbt_night_mode(const char* scheme, const char* car, const char* lights, const char** why)
{
    const char* by = "";
    const char* p;
    int night = -1;
    if (scheme && !strncmp(scheme, "night", 5)) {
        by = "Color scheme: Night";
        night = 1;
    } else if (scheme && !strncmp(scheme, "day", 3)) {
        by = "Color scheme: Day";
        night = 0;
    } else if (nbt_night_by_car(scheme) && car && (car[0] == '1' || car[0] == '2') && (!car[1] || car[1] == '\n')) {
        by = "Automatic, the car's day / night signal";
        night = car[0] == '2';
    } else if (lights && (p = strstr(lights, "\"headlights\":")) != 0 && p[13] >= '0' && p[13] <= '9') {
        by = "Automatic, the headlights";
        night = atoi(p + 13) != 0;
    }
    if (night >= 0 && why)
        *why = by;
    return night;
}

#endif
