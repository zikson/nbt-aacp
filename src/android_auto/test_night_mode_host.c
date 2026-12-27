/* Host test of night_mode.h: what the phone is told for every text of the three files.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *   gcc -std=gnu99 -Wall -Wextra -Isrc/android_auto src/android_auto/test_night_mode_host.c -o /tmp/tnm && /tmp/tnm
 * and as C++: g++ -x c++ -std=gnu++98 (the rest the same) */
#include "night_mode.h"
#include <stdio.h>

static int g_fail, g_n;
static void check(const char* what, const char* text, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_fail;
        printf("FAIL %s: %s\n", what, text ? text : "(no file)");
    }
}

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
/* every scheme but auto-sensor, every text of the car's file, every one of the headlights' and what they say */
static const char* const kAuto[] = {0, "", "\n", "auto\n", "auto", "auto-parking\n", "sensor\n", "auto-sens\n", "1\n", "2\n", "Night\n"};
static const char* const kNoSignal[] = {0, "", "\n", "0\n", "0", "3\n", "12\n", "21\n", "1 \n", "x2\n", " 2\n", "night\n", "-1\n"};
static const struct { const char* text; int night; } kLights[] = {
    {"{\"headlights\":0}\n", 0}, {"{\"headlights\":1}\n", 1}, {"{\"headlights\":2}\n", 1}, {"{\"headlights\":10}", 1},
    {0, -1}, {"", -1}, {"{\"error\":400}\n", -1}, {"{\"headlights\":}\n", -1}, {"{\"headlights\":-1}\n", -1}, {"1\n", -1}};

int main(void)
{
    static const char* const car[] = {0, "", "0\n", "1\n", "2\n", "1", "2", "x\n"};
    static const char* const sensor[] = {"auto-sensor\n", "auto-sensor"};
    const char* why;
    int i, j, k;
    for (k = 0; k < COUNT(kAuto); ++k)
        check("not by the car", kAuto[k], !nbt_night_by_car(kAuto[k]));
    check("by the car", sensor[0], nbt_night_by_car(sensor[0]) && nbt_night_by_car(sensor[1]) &&
                                   !nbt_night_by_car("day\n") && !nbt_night_by_car("night\n"));
    for (i = 0; i < COUNT(kLights); ++i) {
        const char* const lights = kLights[i].text;
        for (j = 0; j < COUNT(car); ++j) {
            /* always: whatever the car says */
            why = "-";
            check("Always Dark", car[j], nbt_night_mode("night\n", car[j], lights, &why) == 1 && !strcmp(why, "Color scheme: Night"));
            check("Always Light", car[j], nbt_night_mode("day\n", car[j], lights, &why) == 0 && !strcmp(why, "Color scheme: Day"));
            /* Automatic, an unknown word, none: the headlights, the car's signal changes nothing */
            for (k = 0; k < COUNT(kAuto); ++k) {
                why = "-";
                check("Automatic", kAuto[k], nbt_night_mode(kAuto[k], car[j], lights, &why) == kLights[i].night &&
                                             !strcmp(why, kLights[i].night < 0 ? "-" : "Automatic, the headlights"));
            }
        }
        for (k = 0; k < COUNT(sensor); ++k) {
            /* the car's signal, whatever the headlights say */
            why = "-";
            check("the car: day", lights, nbt_night_mode(sensor[k], "1\n", lights, &why) == 0 && !strcmp(why, "Automatic, the car's day / night signal"));
            check("the car: night", lights, nbt_night_mode(sensor[k], "2\n", lights, &why) == 1 && !strcmp(why, "Automatic, the car's day / night signal"));
            check("no line end", lights, nbt_night_mode(sensor[k], "1", lights, 0) == 0 && nbt_night_mode(sensor[k], "2", lights, 0) == 1);
            /* no signal, or not a valid one: as Automatic */
            for (j = 0; j < COUNT(kNoSignal); ++j) {
                why = "-";
                check("no signal", kNoSignal[j], nbt_night_mode(sensor[k], kNoSignal[j], lights, &why) == kLights[i].night &&
                                                 !strcmp(why, kLights[i].night < 0 ? "-" : "Automatic, the headlights"));
            }
        }
    }
    check("the car's signal: the plugin's copy, not what nbt_knob hears", NBT_NIGHT_CAR_FILE,
          strcmp(NBT_NIGHT_CAR_FILE, NBT_NIGHT_SIGNAL_FILE) != 0);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
