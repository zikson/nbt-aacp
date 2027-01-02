/* aa_track.h: the car's position for Android Auto from its GPS receiver, and from wheels and yaw rate without one.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * iDrive's navigation.GPSPosition is where BMW's navigation takes the car to be, already moved onto a street of its map:
 * on an F10 with NBT_H14174A (2026-12-31) 28 m off in the middle and 587 m at most while driving, where the receiver
 * itself was 4 m and 13 m off, against the phone's GPS. nbt_knob has the receiver's own position sent (motion_feed.hpp, the
 * record "n" of nbt-aa-motion). nbt_carplay's dead reckoning (cp_dr.c) learns the wheels and the yaw rate from it and goes
 * on from its last position in a tunnel or a garage.
 * Pure: no files, no clock, no log; plain C that compiles as C++ too. Host test: test_aa_track_host.cpp.
 */
#ifndef NBT_AA_TRACK_H
#define NBT_AA_TRACK_H

#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "../carplay/cp_location.h"
#ifdef __cplusplus
}
#endif

enum {
    AT_LAG_MS = 500,       /* how old the receiver's position is when it comes, against the phone's GPS */
    AT_FRESH_MS = 3500,    /* it comes once a second */
    AT_STUCK_TICKS = 1000, /* 10 to 20 m */
    AT_WAIT_MS = 600       /* a position waits this long for the wheels' records (cp_location.c, DR_WAIT_MS) */
};
#define AT_M_PER_DEG 111194.93
#define AT_RAD 0.017453292519943295

struct aa_track {
    struct loc car;        /* fix, fix_at: the receiver's last position */
    long long seen;        /* the last record "n" */
    double accuracy;       /* of that position, metres */
    double ticks;          /* the wheels' (cp_dr.h) when that position first came */
    unsigned fixes;
};

struct at_out { double lat, lon, course, speed, accuracy; };   /* degrees, m/s, metres */
enum at_from { AT_NEVER, AT_LOST, AT_GPS, AT_WHEELS };

static inline void aa_track_init(struct aa_track* t)
{
    struct dr_config cfg = DR_DEFAULTS;
    cfg.steady_mps = 5;    /* the delay is known (at_receiver): it need not be the same at both ends */
    cfg.min_ratios = 5;
    cfg.cal_path_m = 60;    /* a town drive has few long even stretches */
    memset(t, 0, sizeof(*t));
    loc_init(&t->car, &cfg);
}

static inline void at_receiver(struct aa_track* t, const char* line)
{
    struct loc* l = &t->car;
    long long at;
    int lat, lon, speed, heading, dop;
    if (sscanf(line, "n %lld %d %d %d %d %d", &at, &lat, &lon, &speed, &heading, &dop) != 6 || at <= t->seen)
        return;
    t->seen = at;
    at -= AT_LAG_MS;
    if (lat < -900000000 || lat > 900000000 || lon < -1800000000 || lon > 1800000000 || (!lat && !lon))
        return;
    if (!t->fixes || lat != l->fix.lat_e7 || lon != l->fix.lon_e7)
        t->ticks = l->dr.ticks;
    else if (l->dr.ticks - t->ticks > AT_STUCK_TICKS)
        return;   /* the car drove on and it did not (standing or creeping it stays the same): not a new position */
    if (l->dr_fix.at)
        loc_update(l, l->dr_fix.at + AT_WAIT_MS);   /* the one before still waits */
    l->fix.lat_e7 = lat;
    l->fix.lon_e7 = lon;
    l->fix.speed = speed / 100.0;
    l->fix.course = l->course = fmod(360 - heading * 360.0 / 256, 360);   /* counter-clockwise */
    l->fix_at = l->dr_fix.at = at;
    l->dr_fix.f = l->fix;
    l->fix_known = 1;
    t->accuracy = dop > 10 ? 0.5 * dop : 5;
    ++t->fixes;
}

/* the text of nbt-aa-motion or nbt-aa-vehicle */
static inline void aa_track_records(struct aa_track* t, const char* text)
{
    const char* p;
    loc_records(&t->car, text);   /* skips the records it does not know */
    for (p = text; p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : 0)
        if (*p == 'n')
            at_receiver(t, p);
}

/* where the car is; AT_NEVER: the receiver never gave a position, AT_LOST: it did, but where the car went since is not
 * known; *o only for the other two */
static inline enum at_from aa_track_out(struct aa_track* t, long long now, struct at_out* o)
{
    struct loc* l = &t->car;
    const long long age = now - l->fix_at;
    const enum loc_state state = loc_update(l, now);
    if (!t->fixes)
        return AT_NEVER;
    o->accuracy = t->accuracy;
    if (dr_ready(&l->dr, now, 0)) {
        struct dr_out p;
        dr_position(&l->dr, now, &p);
        o->lat = p.lat;
        o->lon = p.lon;
        o->course = p.course;
        o->speed = p.speed;
        if (age <= AT_FRESH_MS)
            return AT_GPS;
        o->accuracy += 0.03 * l->dr.since_m;
        return AT_WHEELS;
    }
    if (age > AT_FRESH_MS && state != LOC_HELD)
        return AT_LOST;
    o->lat = l->fix.lat_e7 * 1e-7;
    o->lon = l->fix.lon_e7 * 1e-7;
    o->course = l->fix.course;
    o->speed = age <= AT_FRESH_MS ? l->fix.speed : 0;
    if (o->speed > 1) {   /* where it is by now */
        const double m = o->speed * (double)age / 1000.0;
        o->lat += m * cos(o->course * AT_RAD) / AT_M_PER_DEG;
        o->lon += m * sin(o->course * AT_RAD) / (AT_M_PER_DEG * cos(o->lat * AT_RAD));
    }
    return AT_GPS;
}

#endif
