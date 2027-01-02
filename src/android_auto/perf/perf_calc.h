/* perf_calc.h - the arithmetic of nbt_perf ("Measure performance"): CPU counters read every 5 s become shares, apart for the
 * time the phone's picture was on the screen and the time it was not. Pure, host-tested (test_perf_host.c); nbt_perf.c
 * does the reading.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   a step       two readings 5 s apart (perf_step). It counts for a case only if the screen stayed the same all the time
 *                (perf_seen, looked at every second). A program counts in it if both readings are of the same process (pid
 *                and start time) and its counter did not go back
 *   the log      every 30 s: the steps since the line before, one line for each case that had one (perf_log)
 *   the page     the last 12 steps with the picture, 60 s of it, however long ago (perf_page)
 *   the numbers  of other programs (<name>.num, nbt_status.h): a counter's growth between two of them, for a case only if
 *                the screen stayed the same from the one to the other (perf_num)
 *
 * Units: a program's or a thread's share is in % of ONE of the CPU's two threads (all together 200), "all" and "idle" are in
 * % of the whole CPU. A key whose value is not known is left out. */
#ifndef NBT_PERF_CALC_H
#define NBT_PERF_CALC_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PERF_SESSION, PERF_DECODER, PERF_WIFI, PERF_SERVICE, PERF_KNOB, PERF_CLUSTER, PERF_SELF, PERF_OURS,   /* up to here ours */
       PERF_MAP = PERF_OURS, PERF_NAV, PERF_IDRIVE, PERF_PROGRAMS };
enum { PERF_OTHER, PERF_PICTURE, PERF_CASES, PERF_CHANGED = -1 };
enum { PERF_STEP_MS = 5000, PERF_LOG_MS = 30000, PERF_RING = 12, PERF_THREADS = 96, PERF_LINE = 420,
       PERF_WALK_MS = 30000, PERF_LOOK_MS = 300000, PERF_LOG_LIMIT = 256 * 1024 };

/* the key of the log and the page, and the program's file name (the session: Android Auto's or CarPlay's) */
static const struct { const char *key, *file, *other; } PERF_PROGRAM[PERF_PROGRAMS] = {
    {"session", "oneplus_native", "nbt_carplay"}, {"decoder", "nbt_decoder", 0}, {"wifi", "nbt_wifi", 0},
    {"service", "native_service", 0}, {"knob", "nbt_knob", 0}, {"cluster", "nbt_cluster", 0}, {"perf", "nbt_perf", 0},
    {"map", "NavigationMapViewer_NV", 0}, {"nav", "NavNBTHighController", 0}, {"idrive", "HmiMain3D", 0}};

/* which of them a program's path is, -1 none */
static inline int perf_which(const char* path)
{
    const char* const slash = strrchr(path, '/');
    int i;
    if (slash)
        path = slash + 1;
    for (i = 0; i < PERF_PROGRAMS; ++i)
        if (!strcmp(path, PERF_PROGRAM[i].file) || (PERF_PROGRAM[i].other && !strcmp(path, PERF_PROGRAM[i].other)))
            return i;
    return -1;
}

struct perf_thread {
    int tid;
    unsigned long long ns;
};

/* one reading. pid 0: not running, or not to be read */
struct perf_reading {
    long long ms;
    int cpus;
    int idle_ok;
    unsigned long long idle;                          /* ns, of all idle threads together */
    struct { int pid; unsigned long long start, ns; } program[PERF_PROGRAMS];
    int threads;                                      /* the session program's */
    struct perf_thread thread[PERF_THREADS];
};

/* what one or more steps come to */
struct perf_sum {
    long long from, to;                               /* the first step's begin, the last one's end */
    long long ms;                                     /* of the steps, without what lies between them */
    int cpus;
    long long idle_ms;                                /* of the steps whose idle time is known */
    unsigned long long idle;
    long long program_ms[PERF_PROGRAMS];              /* of the steps the program is known in; 0: in none */
    unsigned long long program[PERF_PROGRAMS];
    int pid;                                          /* the session's the threads belong to: the newest one */
    long long thread_ms;
    int threads;
    struct perf_thread thread[PERF_THREADS];
};

/* the other programs' numbers. The gap: the longest time between two sound packages, ms, with Android Auto (aa_media_out.cpp) */
enum { PERF_SHOWN, PERF_SLOW, PERF_DRY, PERF_CUT, PERF_GAP, PERF_LOST, PERF_DROPPED, PERF_SIGNAL, PERF_NUMBERS };
enum { PERF_FROM_PICTURE, PERF_FROM_SOUND, PERF_FROM_WIFI, PERF_SOURCES };
enum { PERF_COUNTER, PERF_LONGEST, PERF_LATEST };   /* grows from the program's start; the most of its interval; as it is now */
static const char* const PERF_SOURCE[PERF_SOURCES] = {"picture", "sound", "wifi"};
static const struct { const char* key; int source, kind; } PERF_NUMBER[PERF_NUMBERS] = {
    {"shown", PERF_FROM_PICTURE, PERF_COUNTER}, {"slow", PERF_FROM_PICTURE, PERF_LONGEST},
    {"dry", PERF_FROM_SOUND, PERF_COUNTER}, {"cut", PERF_FROM_SOUND, PERF_COUNTER}, {"gap", PERF_FROM_SOUND, PERF_LONGEST},
    {"lost", PERF_FROM_WIFI, PERF_COUNTER}, {"dropped", PERF_FROM_WIFI, PERF_COUNTER}, {"signal", PERF_FROM_WIFI, PERF_LATEST}};

struct perf_numbers {   /* as read (at: uptime ms), or of one or more intervals (at: the last one's end, ms: together) */
    long long at, ms;
    long pid;
    unsigned char have[PERF_NUMBERS];
    double value[PERF_NUMBERS];
};

enum { PERF_KEPT = 8 };   /* intervals a source: 60 s and more of the picture's, which come every 10 s */
struct perf {
    int have;                                         /* last is a reading */
    struct perf_reading last;
    int seen, now;                                    /* the screen since the last reading (or PERF_CHANGED), and as last seen */
    long long since;                                  /* when it was first seen as it is */
    struct perf_sum log[PERF_CASES];
    struct perf_numbers log_numbers[PERF_CASES][PERF_SOURCES];
    long long log_next;
    struct perf_sum ring[PERF_RING];                  /* the last steps with the picture; the newest is at ring_n - 1 */
    int ring_n;
    struct perf_numbers source[PERF_SOURCES];         /* the last one read */
    struct perf_numbers kept[PERF_SOURCES][PERF_KEPT];
    int kept_n[PERF_SOURCES];
};

static inline void perf_init(struct perf* f, long long now)
{
    memset(f, 0, sizeof(*f));
    f->seen = f->now = PERF_CHANGED;
    f->since = now;
    f->log_next = now + PERF_LOG_MS;
}

/* the screen as it is (PERF_PICTURE, PERF_OTHER), looked at every second and right before each reading */
static inline void perf_seen(struct perf* f, int which, long long now)
{
    if (f->now != which) {
        f->seen = f->have || f->now != PERF_CHANGED ? PERF_CHANGED : which;   /* the first look: nothing before it */
        f->now = which;
        f->since = now;
    }
}

static inline void perf_add(struct perf_sum* s, const struct perf_sum* step)
{
    int i, k;
    if (!s->ms)
        s->from = step->from;
    s->to = step->to;
    s->ms += step->ms;
    s->cpus = step->cpus;
    s->idle_ms += step->idle_ms;
    s->idle += step->idle;
    for (i = 0; i < PERF_PROGRAMS; ++i) {
        s->program_ms[i] += step->program_ms[i];
        s->program[i] += step->program[i];
    }
    if (!step->thread_ms)
        return;
    if (s->pid != step->pid) {
        s->pid = step->pid;
        s->threads = 0;
        s->thread_ms = 0;
    }
    s->thread_ms += step->thread_ms;
    for (i = 0; i < step->threads; ++i) {
        for (k = 0; k < s->threads && s->thread[k].tid != step->thread[i].tid; ++k) {
        }
        if (k == PERF_THREADS)
            continue;
        if (k == s->threads) {
            s->thread[k].tid = step->thread[i].tid;
            s->thread[k].ns = 0;
            ++s->threads;
        }
        s->thread[k].ns += step->thread[i].ns;
    }
}

/* two readings of the same process, the counter not gone back */
static inline int perf_same(const struct perf_reading* a, const struct perf_reading* b, int i)
{
    return a->program[i].pid > 0 && a->program[i].pid == b->program[i].pid && a->program[i].start == b->program[i].start &&
           b->program[i].ns >= a->program[i].ns;
}

/* a new reading -> the case its step counts for, PERF_CHANGED: for none (the first one, the screen changed, the step far too
 * short or long: this program did not get to run) */
static inline int perf_step(struct perf* f, const struct perf_reading* r)
{
    static struct perf_sum step;
    const struct perf_reading* const l = &f->last;
    const long long ms = f->have ? r->ms - l->ms : 0;
    const int which = ms >= PERF_STEP_MS / 5 && ms <= PERF_STEP_MS * 3 ? f->seen : PERF_CHANGED;
    int i, k;
    if (which != PERF_CHANGED) {
        memset(&step, 0, sizeof(step));
        step.from = l->ms;
        step.to = r->ms;
        step.ms = ms;
        step.cpus = r->cpus > 0 ? r->cpus : 1;
        if (l->idle_ok && r->idle_ok && r->idle >= l->idle) {
            step.idle_ms = ms;
            step.idle = r->idle - l->idle;
        }
        for (i = 0; i < PERF_PROGRAMS; ++i)
            if (perf_same(l, r, i)) {
                step.program_ms[i] = ms;
                step.program[i] = r->program[i].ns - l->program[i].ns;
            }
        if (step.program_ms[PERF_SESSION]) {
            step.pid = r->program[PERF_SESSION].pid;
            step.thread_ms = ms;
            for (i = 0; i < r->threads; ++i)
                for (k = 0; k < l->threads; ++k)
                    if (l->thread[k].tid == r->thread[i].tid && r->thread[i].ns >= l->thread[k].ns) {
                        step.thread[step.threads].tid = r->thread[i].tid;
                        step.thread[step.threads++].ns = r->thread[i].ns - l->thread[k].ns;
                        break;
                    }
        }
        perf_add(&f->log[which], &step);
        if (which == PERF_PICTURE) {
            if (f->ring_n == PERF_RING)
                memmove(f->ring, f->ring + 1, sizeof(f->ring[0]) * (size_t)--f->ring_n);
            f->ring[f->ring_n++] = step;
        }
    }
    f->last = *r;
    f->have = 1;
    f->seen = f->now;
    return which;
}

/* a <name>.num as it was read (0 at its end); 0: cut off, damaged, none */
static inline int perf_read(const char* text, int source, struct perf_numbers* n)
{
    const char* const end = strchr(text, '\n');
    const char* p = text;
    int fields = 0;
    memset(n, 0, sizeof(*n));
    if (!end || end[1] || end - text > 190)
        return 0;
    while (p < end) {
        const char* const equals = strchr(p, '=');
        char* after;
        double v;
        int i;
        if (!equals || equals == p || equals > end)
            return 0;
        v = strtod(equals + 1, &after);
        if (after == equals + 1 || after > end || (*after != ' ' && *after != '\n') || !(v > -1e15 && v < 1e15))
            return 0;
        if (!strncmp(p, "pid=", 4)) {
            n->pid = (long)v;
            fields |= 1;
        } else if (!strncmp(p, "at=", 3)) {
            n->at = (long long)v;
            fields |= 2;
        }
        for (i = 0; i < PERF_NUMBERS; ++i)
            if (PERF_NUMBER[i].source == source && strlen(PERF_NUMBER[i].key) == (size_t)(equals - p) &&
                !strncmp(p, PERF_NUMBER[i].key, (size_t)(equals - p))) {
                n->value[i] = v;
                n->have[i] = 1;
            }
        p = after + (*after == ' ');
    }
    return fields == 3 && n->at > 0;
}

static inline void perf_join(struct perf_numbers* sum, const struct perf_numbers* n)
{
    int i;
    sum->at = n->at;
    sum->ms += n->ms;
    for (i = 0; i < PERF_NUMBERS; ++i) {
        if (!n->have[i])
            continue;
        if (!sum->have[i] || PERF_NUMBER[i].kind == PERF_LATEST)
            sum->value[i] = n->value[i];
        else if (PERF_NUMBER[i].kind == PERF_COUNTER)
            sum->value[i] += n->value[i];
        else if (n->value[i] > sum->value[i])
            sum->value[i] = n->value[i];
        sum->have[i] = 1;
    }
}

/* a source's file, read again after each step -> the case its new interval counts for; PERF_CHANGED: for none, or nothing new */
static inline int perf_num(struct perf* f, int source, const char* text)
{
    struct perf_numbers n, *const l = &f->source[source];
    struct perf_numbers d;
    int i;
    if (!perf_read(text, source, &n) || (n.pid == l->pid && n.at == l->at))
        return PERF_CHANGED;
    memset(&d, 0, sizeof(d));
    d.at = n.at;
    d.ms = n.at - l->at;
    if (l->pid == n.pid && d.ms > 0 && d.ms <= 65000)
        for (i = 0; i < PERF_NUMBERS; ++i) {
            if (!n.have[i] || (PERF_NUMBER[i].kind == PERF_COUNTER && (!l->have[i] || n.value[i] < l->value[i])))
                continue;
            d.have[i] = 1;
            d.value[i] = n.value[i] - (PERF_NUMBER[i].kind == PERF_COUNTER ? l->value[i] : 0);
        }
    else
        d.ms = 0;
    i = d.ms && f->now != PERF_CHANGED && l->at >= f->since ? f->now : PERF_CHANGED;
    *l = n;
    if (i == PERF_CHANGED)
        return i;
    perf_join(&f->log_numbers[i][source], &d);
    if (i == PERF_PICTURE) {
        int* const kept = &f->kept_n[source];
        if (*kept == PERF_KEPT)
            memmove(f->kept[source], f->kept[source] + 1, sizeof(d) * (size_t)--*kept);
        f->kept[source][(*kept)++] = d;
    }
    return i;
}

static inline void perf_put(char* out, size_t size, const char* key, double v, int digits)
{
    const size_t n = strlen(out);
    if (n < size)
        snprintf(out + n, size - n, "%s%s=%.*f", n ? " " : "", key, digits, v);
}

/* " secs= all= idle= ours= <program>= ... thread= tid= pics= slow= dry= cut= gap= lost= dropped= signal= free=" */
static inline void perf_text(const struct perf_sum* s, const struct perf_numbers* from, long long free_bytes, char* out,
                             size_t size)
{
    double ours = 0;
    int i, best = 0, any = 0;
    perf_put(out, size, "secs", (double)s->ms / 1000, 0);
    if (s->ms && s->idle_ms) {
        double idle = 100.0 * (double)s->idle / ((double)s->idle_ms * 1e6 * s->cpus);
        if (idle > 100)
            idle = 100;
        perf_put(out, size, "all", 100 - idle, 1);
        perf_put(out, size, "idle", idle, 1);
    }
    for (i = 0; i < PERF_OURS; ++i)
        if (s->program_ms[i]) {
            ours += (double)s->program[i];
            any = 1;
        }
    if (any)
        perf_put(out, size, "ours", ours / ((double)s->ms * 1e4), 1);
    for (i = 0; i < PERF_PROGRAMS; ++i)
        if (s->program_ms[i])
            perf_put(out, size, PERF_PROGRAM[i].key, (double)s->program[i] / ((double)s->program_ms[i] * 1e4), 1);
    if (s->thread_ms && s->threads) {
        for (i = 1; i < s->threads; ++i)
            if (s->thread[i].ns > s->thread[best].ns)
                best = i;
        perf_put(out, size, "thread", (double)s->thread[best].ns / ((double)s->thread_ms * 1e4), 1);
        perf_put(out, size, "tid", s->thread[best].tid, 0);
    }
    for (i = 0; i < PERF_NUMBERS; ++i) {
        const struct perf_numbers* const n = &from[PERF_NUMBER[i].source];
        if (!n->have[i])
            continue;
        if (i == PERF_SHOWN)
            perf_put(out, size, "pics", n->value[i] * 1000 / (double)n->ms, 1);
        else
            perf_put(out, size, PERF_NUMBER[i].key, n->value[i], i == PERF_SLOW);
    }
    if (free_bytes > 0)
        perf_put(out, size, "free", (double)free_bytes / 1048576, 0);
}

/* the log's lines, each with its end: "" while the 30 s are not over. out: at least 2 * PERF_LINE */
static inline void perf_log(struct perf* f, long long now, long long free_bytes, char* out)
{
    int c, any = 0;
    out[0] = 0;
    if (now < f->log_next)
        return;
    f->log_next = now + PERF_LOG_MS;
    for (c = PERF_CASES - 1; c >= 0; --c) {
        char line[PERF_LINE];
        if (!f->log[c].ms)
            continue;
        any = 1;
        snprintf(line, sizeof(line) - 1, "up=%lld case=%s", now / 1000, c == PERF_PICTURE ? "picture" : "other");
        perf_text(&f->log[c], f->log_numbers[c], free_bytes, line, sizeof(line) - 1);
        strcat(out, strcat(line, "\n"));
    }
    if (!any)
        sprintf(out, "up=%lld case=changed secs=0\n", now / 1000);
    memset(f->log, 0, sizeof(f->log));
    memset(f->log_numbers, 0, sizeof(f->log_numbers));
}

/* the page's file, one line: "perf now=<uptime s> at=<uptime s the last step with the picture ended, 0 none> secs= ..." */
static inline void perf_page(const struct perf* f, long long now, long long free_bytes, char out[PERF_LINE])
{
    static struct perf_sum sum;
    struct perf_numbers from[PERF_SOURCES];
    int i, k;
    memset(&sum, 0, sizeof(sum));
    memset(from, 0, sizeof(from));
    for (i = 0; i < f->ring_n; ++i)
        perf_add(&sum, &f->ring[i]);
    for (i = 0; i < PERF_SOURCES; ++i)
        for (k = 0; k < f->kept_n[i]; ++k)
            if (f->ring_n && f->kept[i][k].at > sum.from)
                perf_join(&from[i], &f->kept[i][k]);
    snprintf(out, PERF_LINE - 1, "perf now=%lld at=%lld", now / 1000, sum.to / 1000);
    perf_text(&sum, from, free_bytes, out, PERF_LINE - 1);
    strcat(out, "\n");
}

/* /proc is looked through for the programs' pids: at the start (last < 0), again when something is wrong (a program is gone,
 * a session began), never more often than every 30 s; every 5 minutes while one of them has not been found */
static inline int perf_look(long long last, long long now, int wrong, int missing)
{
    return last < 0 || (wrong && now - last >= PERF_WALK_MS) || (missing && now - last >= PERF_LOOK_MS);
}

/* the log is full: it becomes the .1 before the next lines are written */
static inline int perf_full(long long size, size_t more) { return size > 0 && size + (long long)more > PERF_LOG_LIMIT; }

#endif
