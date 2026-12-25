/* aa_heading.h: the car's heading, read the way the car counts it: for nbt_carplay (cp_location.c) and the Android Auto
 * session (aa_video_capture.cpp).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * The plugin's line (/fs/ram3/nbt-aa-gps, aa_entry_plugin.cpp gpsLine) takes the car's heading number as degrees
 * counter-clockwise, and stays so. Here the number is taken back out of it and read as 0..255 counter-clockwise
 * (iDrive 4, cp_location.h) until another way of counting fits the way driven clearly better, checked on straight pieces
 * (25 m forwards within 10 s, the number steady) and after 3 of them; when none fits, the way driven itself is the
 * heading. nbt_carplay keeps the state in its struct loc and calls aa_heading_read; the session has a struct aa_heading
 * and calls aa_heading_line. Both send the last heading known when a line has none, and none before the first.
 * Pure: no files, no clock, no log; plain C that compiles as C++ too. Host test: test_aa_heading_host.cpp.
 */
#ifndef NBT_AA_HEADING_H
#define NBT_AA_HEADING_H

#include <math.h>
#include <stdio.h>
#include <string.h>

/* the ways of counting, in the order of cp_location.h's LOC_H_*; AH_WAY: none fits, the way driven is the heading */
enum { AH_256, AH_DEG, AH_256_CW, AH_DEG_CW, AH_WAY };
enum {
    AH_LEG_M = 25,       /* a straight piece of the way to check the heading against, driven within AH_LEG_MS */
    AH_LEG_MS = 10000,
    AH_CHECKS = 3        /* pieces before another way of counting is taken */
};

struct aa_heading {
    double course;                 /* the last one sent, degrees clockwise; < 0 none */
    int heading;                   /* AH_* in use */
    int degrees;                   /* a number above 255 came: not 0..255 */
    double way;                    /* the direction driven, from the positions; < 0 not known */
    double off[4], weight;         /* each way of counting: how far off the way driven, recent ones more */
    unsigned checks;
    struct { int on; long long at; int lat_e7, lon_e7; double raw; } leg;
};

static inline void aa_heading_init(struct aa_heading* h)
{
    memset(h, 0, sizeof(*h));
    h->course = h->way = -1;
    h->heading = AH_256;
}

static inline double ah_apart(double a, double b)   /* 0..180 */
{
    const double d = fabs(fmod(a - b, 360.0));
    return d > 180 ? 360 - d : d;
}

/* the car's number as a course, clockwise from north */
static inline double ah_as(double raw, int how)
{
    const double turn = how == AH_256 || how == AH_256_CW ? raw * 1.40625 : raw;
    return fmod(how == AH_256 || how == AH_DEG ? 720.0 - turn : turn, 360.0);
}

static inline void ah_use(struct aa_heading* h, int how)
{
    if (h->heading == how)
        return;
    h->heading = how;
    h->course = -1;
}

/* a straight piece driven forwards: where the positions went against each way of counting the heading */
static inline void ah_check(struct aa_heading* h, long long at, int lat_e7, int lon_e7, double speed, double raw,
                            int reverse)
{
    const double y = ((double)lat_e7 - h->leg.lat_e7) * 1e-7 * 111194.93,
                 x = ((double)lon_e7 - h->leg.lon_e7) * 1e-7 * 111194.93 * cos(lat_e7 * 1e-7 * 0.017453292519943295);
    int i, best = -1;
    if (reverse || (speed >= 0 && speed < 2)) {
        h->leg.on = 0;
        return;
    }
    if (h->leg.on && at - h->leg.at <= AH_LEG_MS && (raw < 0 || ah_apart(raw * 1.40625, h->leg.raw * 1.40625) <= 8)) {
        if (x * x + y * y < (double)AH_LEG_M * AH_LEG_M)
            return;
        h->way = fmod(atan2(x, y) * 57.29577951308232 + 360.0, 360.0);
        if (raw >= 0) {
            h->weight = h->weight * 0.9 + 1;
            ++h->checks;
            for (i = 0; i < 4; ++i) {
                h->off[i] = h->off[i] * 0.9 + ah_apart(ah_as((raw + h->leg.raw) / 2, i), h->way);
                if (!(h->degrees && (i == AH_256 || i == AH_256_CW)) && (best < 0 || h->off[i] < h->off[best]))
                    best = i;
            }
            if (h->checks >= AH_CHECKS) {
                if (h->off[best] > 30 * h->weight)
                    ah_use(h, AH_WAY);
                else if (h->heading == AH_WAY || h->off[best] + 10 * h->weight < h->off[h->heading])
                    ah_use(h, best);   /* clearly better: near north and south several fit */
            }
        }
    }
    h->leg.on = 1;
    h->leg.at = at;
    h->leg.lat_e7 = lat_e7;
    h->leg.lon_e7 = lon_e7;
    h->leg.raw = raw;
}

/* the bearing to send now (also between lines): 1 with it in *bearing_e6, 0 = none known */
static inline int aa_heading_bearing(const struct aa_heading* h, int* bearing_e6)
{
    *bearing_e6 = h->course >= 0 ? (int)(floor(h->course * 1e6 + 0.5)) % 360000000 : 0;
    return h->course >= 0;
}

/* A new line of the plugin's at "at" (monotonic ms): speed in m/s (< 0 not known), course the line's own in degrees
 * clockwise (< 0 none); reverse: the car drives backwards. Returns this line's course, < 0 none (the last one known is
 * h->course). */
static inline double aa_heading_read(struct aa_heading* h, long long at, int lat_e7, int lon_e7, double speed,
                                     double course, int reverse)
{
    const double raw = course < 0 ? -1 : course > 0 ? 360.0 - course : 0;   /* the car's own number */
    if (raw > 255.5 && !h->degrees) {
        h->degrees = 1;
        if (h->heading == AH_256)
            ah_use(h, AH_DEG);
    }
    ah_check(h, at, lat_e7, lon_e7, speed, raw, reverse);
    if (h->heading == AH_WAY)
        course = h->way;
    else if (raw >= 0)
        course = ah_as(raw, h->heading);
    if (course >= 0)
        h->course = course;
    return course;
}

/* The same for Android Auto, from the line's seven numbers (latE7 lonE7 mm/s bearingE6 hasBearing cm hasAltitude).
 * Returns 1 with the bearing to send in *bearing_e6 (degrees clockwise x 1e6), 0 = none known. */
static inline int aa_heading_line(struct aa_heading* h, long long at, const int v[7], int reverse, int* bearing_e6)
{
    aa_heading_read(h, at, v[0], v[1], v[2] < 0 ? -1 : v[2] / 1000.0,
                    v[4] == 1 && v[3] >= 0 && v[3] <= 360000000 ? v[3] / 1e6 : -1, reverse);   /* as loc_parse_fix */
    return aa_heading_bearing(h, bearing_e6);
}

/* the gear from the plugin's /fs/ram3/nbt-aa-vehicle ("g <ms> <letter>"): 1 = R. A gear not known ("?", a manual
 * gearbox) counts as forwards, as nbt_carplay has it without the wheels' direction from the MOST bus. */
static inline int aa_heading_reverse(const char* vehicle)
{
    const char* p = vehicle;
    long long ms;
    char g;
    while (p && *p) {
        if (p[0] == 'g' && sscanf(p, "g %lld %c", &ms, &g) == 2)
            return g == 'R';
        if ((p = strchr(p, '\n')) != 0)
            ++p;
    }
    return 0;
}

/* A standing car: the plugin writes its line only when the car's GPS values change, so a car that stands gets no new
 * line and the last one goes old after 30 s. The plugin's /fs/ram3/nbt-aa-vehicle (vehicle_feed.hpp) says whether it
 * stands: "p <ms>" when the line was written, "s <ms> <mm/s>" the last AH_FEED_SPEEDS changes of the car's speed, the
 * oldest first, written at each change only (so the newest can be hours old in a parked car), times CLOCK_MONOTONIC ms
 * as now_ms() here (the file is in RAM: this boot's). The car stands where the line put it when the newest speed is 0
 * and the speeds since the line was written add up to less than AH_HOLD_M (the end of braking; not a stop after the GPS
 * was lost while driving). */
enum {
    AH_HOLD_M = 25,            /* driven since the line, at most */
    AH_HOLD_MS = 3600000,      /* nothing new in the vehicle file for this long: not trusted any more */
    AH_FEED_SPEEDS = 16,       /* vehicle_feed.hpp kSpeeds */
    AH_FEED_LINES = 40
};
enum { AH_STANDS, AH_MOVES, AH_NOT_KNOWN, AH_QUIET };

struct ah_feed {
    long long line_at, newest, ms[AH_FEED_LINES];   /* line_at: "p", < 0 none; newest: the newest record of any kind */
    long mm[AH_FEED_LINES];
    unsigned n;
};

/* the vehicle file's text: 1 = in its format (whole lines, the speeds in order), 0 = not */
static inline int ah_feed_read(const char* vehicle, struct ah_feed* f)
{
    const char* p = vehicle;
    const char* e;
    long long at = -1;
    long speed;
    char g;
    f->line_at = f->newest = -1;
    f->n = 0;
    for (; p && *p; p = e + 1) {
        if ((e = strchr(p, '\n')) == 0)
            return 0;   /* cut short: the plugin writes whole lines */
        if (e == p)
            continue;
        if (*p == 'p' && sscanf(p, "p %lld", &at) == 1)
            f->line_at = at;
        else if (*p == 's' && sscanf(p, "s %lld %ld", &at, &speed) == 2 && f->n < AH_FEED_LINES && speed >= 0 &&
                 (f->n == 0 || at > f->ms[f->n - 1])) {
            f->ms[f->n] = at;
            f->mm[f->n++] = speed;
        } else if (!(*p == 'g' && sscanf(p, "g %lld %c", &at, &g) == 2))
            return 0;
        if (at > f->newest)
            f->newest = at;
    }
    return 1;
}

/* vehicle: the file's text ("" none); now: monotonic ms; line_mm_s: the line's own speed (mm/s, < 0 not known), the
 * speed when it was written. AH_STANDS, AH_MOVES, AH_NOT_KNOWN (no file, no "p", no speeds, not our format, more changes
 * since the line than the file keeps, a time ahead of now) or AH_QUIET (no record for AH_HOLD_MS). */
static inline int aa_heading_stands(const char* vehicle, long long now, int line_mm_s)
{
    struct ah_feed f;
    unsigned i, j;
    long long at;
    long speed;
    double driven = 0;
    if (!ah_feed_read(vehicle, &f) || f.line_at < 0 || f.n == 0)
        return AH_NOT_KNOWN;
    if (f.mm[f.n - 1] != 0)
        return AH_MOVES;
    if (f.newest > now + 2000)
        return AH_NOT_KNOWN;   /* not this clock */
    if (now - f.newest > AH_HOLD_MS)
        return AH_QUIET;
    for (i = 0; i < f.n && f.ms[i] <= f.line_at; ++i)
        ;
    if (i == 0 && f.n >= AH_FEED_SPEEDS)
        return AH_NOT_KNOWN;   /* the speed when the line was written: not in the file */
    if (i == 0 && line_mm_s < 0) {
        /* the line came before the car's first speed (at the start): every speed since 0, the car stands */
        for (j = 0; j < f.n; ++j)
            if (f.mm[j] != 0)
                return AH_NOT_KNOWN;
        return AH_STANDS;
    }
    speed = i ? f.mm[i - 1] : line_mm_s;
    for (at = f.line_at; i < f.n; ++i) {
        driven += (double)speed * (double)(f.ms[i] - at) / 1000.0;   /* mm */
        speed = f.mm[i];
        at = f.ms[i];
    }
    return driven < AH_HOLD_M * 1000.0 ? AH_STANDS : AH_MOVES;
}

/* the speed to send with the line (mm/s): the car's newest from the vehicle file when it changed after the line was
 * written (a car that stopped is not sent at the line's speed), else the line's own */
static inline int aa_heading_speed(const char* vehicle, int line_mm_s)
{
    struct ah_feed f;
    return ah_feed_read(vehicle, &f) && f.line_at >= 0 && f.n && f.ms[f.n - 1] > f.line_at ? (int)f.mm[f.n - 1] :
                                                                                             line_mm_s;
}

/* the session's car position: the line taken last, and whether it goes out held */
struct aa_position {
    struct aa_heading h;
    long long mtime;           /* the line taken last: its file time and text; "" none in this session */
    char line[128];
    int held;
};

static inline void aa_position_init(struct aa_position* s)
{
    memset(s, 0, sizeof(*s));
    aa_heading_init(&s->h);
}

/* Once a second. text: the plugin's line ("" none), mtime its file time, fresh: at most 30 s old; vehicle: the
 * vehicle file's text ("" none); now: monotonic ms. Returns 1 with the seven numbers to send in v and the bearing in
 * *bearing_e6 / *has, 0 = nothing to send. A new line goes to aa_heading_line (with its own numbers), once; the line
 * taken goes out again while in time (the bearing as between lines), with the car's newer speed (aa_heading_speed);
 * once old only while the car stands (aa_heading_stands), held, with speed 0. A line found old (at the session's start)
 * is taken only so. *log: a line for the log when the hold starts or ends, else 0; never a value. */
static inline int aa_position_step(struct aa_position* s, const char* text, long long mtime, int fresh,
                                   const char* vehicle, long long now, int v[7], int* bearing_e6, int* has,
                                   const char** log)
{
    static const char* const why[] = {"", "the held position ends: the car moves",
                                      "the held position ends: the car's speed is not known",
                                      "the held position ends: nothing new from the car for an hour"};
    const int ok = sscanf(text, "%d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) == 7;
    const int same = ok && mtime == s->mtime && !strcmp(text, s->line);
    int r;
    *log = 0;
    *has = 0;
    *bearing_e6 = 0;
    if (s->held && (!same || fresh)) {
        s->held = 0;
        *log = !ok ? "the held position ends: the line is gone" : !same ? "the held position ends: a new position" :
                     "the held position ends: the line is in time again";
    }
    if (!ok)
        return 0;
    if (fresh) {
        if (same)
            *has = aa_heading_bearing(&s->h, bearing_e6);
        else {
            s->mtime = mtime;
            snprintf(s->line, sizeof(s->line), "%s", text);
            *has = aa_heading_line(&s->h, now, v, aa_heading_reverse(vehicle), bearing_e6);
        }
        v[2] = aa_heading_speed(vehicle, v[2]);
        return 1;
    }
    r = aa_heading_stands(vehicle, now, v[2]);
    if (r != AH_STANDS) {
        if (s->held) {
            s->held = 0;
            *log = why[r];
        }
        return 0;
    }
    if (!same) {
        if (*log)
            return 0;   /* a hold just ended: one change a second, this line in the next */
        s->mtime = mtime;
        snprintf(s->line, sizeof(s->line), "%s", text);
        *has = aa_heading_line(&s->h, now, v, aa_heading_reverse(vehicle), bearing_e6);
        s->held = 1;
        *log = "the car stands: its last position goes out held past 30 s, with speed 0 (found old at the start)";
    } else if (!s->held) {
        s->held = 1;
        *log = "the car stands: its last position goes out held past 30 s, with speed 0";
    }
    v[2] = 0;
    *has = aa_heading_bearing(&s->h, bearing_e6);
    return 1;
}

/* a way of counting in words, for the log and nbt_carplay's status */
static inline const char* aa_heading_how(int how)
{
    static const char* const text[] = {"0..255 counter-clockwise", "degrees counter-clockwise", "0..255 clockwise",
                                       "degrees clockwise", "not used, the way driven instead"};
    return text[how];
}

/* For the log, never a heading: 1 with a line in out when the way of counting is first settled (AH_CHECKS pieces)
 * or changed since *said (-1 at the start). */
static inline int aa_heading_said(const struct aa_heading* h, int* said, char* out, unsigned size)
{
    if (h->heading == *said || (*said < 0 && h->heading == AH_256 && h->checks < AH_CHECKS))
        return 0;
    *said = h->heading;
    if (h->heading == AH_WAY)
        snprintf(out, size, "the car's heading: %s (no way of counting fits, %u checks)", aa_heading_how(AH_WAY),
                 h->checks);
    else if (h->checks)
        snprintf(out, size, "the car's heading: %s, %.0f degrees off the way driven on average in %u checks",
                 aa_heading_how(h->heading), h->off[h->heading] / h->weight, h->checks);
    else
        snprintf(out, size, "the car's heading: %s (a number above 255 came), not checked yet",
                 aa_heading_how(h->heading));
    return 1;
}

#endif
