/* Host test of nbt_perf: its arithmetic (perf_calc.h) with made-up counters, and the whole program (nbt_perf.c) on a made-up
 * head unit: processes that come, go and take another's pid, the screen that changes, the box, the log's size.
 * SPDX-License-Identifier: GPL-3.0-only
 *   D=$(mktemp -d); gcc -std=gnu99 -Wall -Wextra -DNBT_STATUS_DIR="\"$D/fs/ram3/nbt-aa-status\"" -DNBT_PERF_ROOT="\"$D\"" \
 *       src/android_auto/perf/test_perf_host.c -o $D/t && $D/t; rm -rf $D */
#include <math.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <utime.h>
#define main perf_main
#include "nbt_perf.c"
#undef main

static int g_n, g_fail;
static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_fail;
        printf("FAIL %s\n", what);
    }
}

/* "key=" of a line -> its value; -1000: not there */
static double key(const char* line, const char* name)
{
    char k[24];
    const char* p;
    snprintf(k, sizeof(k), " %s=", name);
    p = strstr(line, k);
    return p ? atof(p + strlen(k)) : -1000;
}
static int near(double a, double b) { return a - b < 0.051 && b - a < 0.051; }

/* ---- the arithmetic alone ---- */

#define MS 1000000ULL
static struct perf f;
static struct perf_reading R;

/* a reading ms later: every program used `one` ms of CPU, the idle threads `idle` ms together */
static void later(long long ms, int idle, int one)
{
    int i;
    R.ms += ms;
    R.idle += (unsigned long long)idle * MS;
    for (i = 0; i < PERF_PROGRAMS; ++i)
        if (R.program[i].pid)
            R.program[i].ns += (unsigned long long)one * MS;
}
static void fresh(void)
{
    int i;
    memset(&R, 0, sizeof(R));
    R.ms = 100000;
    R.cpus = 2;
    R.idle_ok = 1;
    R.idle = 5000 * MS;
    for (i = 0; i < PERF_PROGRAMS; ++i) {
        R.program[i].pid = 1000 + i;
        R.program[i].start = 77 + (unsigned)i;
        R.program[i].ns = 1000 * MS;
    }
    perf_init(&f, R.ms);
}
static int step(int which)
{
    perf_seen(&f, which, R.ms);
    return perf_step(&f, &R);
}
static const char* page(void)
{
    static char out[PERF_LINE];
    perf_page(&f, R.ms, 0, out);
    return out;
}
static const char* logged(void)
{
    static char out[2 * PERF_LINE];
    perf_log(&f, R.ms, 200LL * 1048576, out);
    return out;
}

static void arithmetic(void)
{
    char text[400];
    int i, k;

    check("names: with a path", perf_which("/fs/ram3/nbt-aa-native/oneplus_native") == PERF_SESSION);
    check("names: CarPlay's session", perf_which("nbt_carplay") == PERF_SESSION);
    check("names: BMW's", perf_which("/opt/nav/bin/NavigationMapViewer_NV") == PERF_MAP && perf_which("NavNBTHighController") == PERF_NAV &&
                              perf_which("/opt/hmi/HmiMain3D") == PERF_IDRIVE);
    check("names: the whole name", perf_which("/x/nbt_perf2") == -1 && perf_which("/x/xnbt_perf") == -1 && perf_which("") == -1 &&
                                       perf_which("/nbt_perf/sh") == -1);

    /* the first step, shares */
    fresh();
    check("the first reading: no step", step(PERF_PICTURE) == PERF_CHANGED);
    check("nothing yet on the page", !strncmp(page(), "perf now=100 at=0 secs=0\n", 25));
    later(5000, 4000, 500);
    check("the second: a step with the picture", step(PERF_PICTURE) == PERF_PICTURE);
    check("all of the whole CPU, 0..100", near(key(page(), "all"), 60) && near(key(page(), "idle"), 40));
    check("a program: of one CPU thread", near(key(page(), "session"), 10) && near(key(page(), "map"), 10) && near(key(page(), "idrive"), 10));
    check("ours: our seven together", near(key(page(), "ours"), 70));
    check("its time and when", key(page(), "secs") == 5 && key(page(), "at") == 105 && key(page(), "now") == 105);
    check("no threads were read: none said", key(page(), "thread") == -1000);

    /* a step in which the screen changed */
    later(5000, 0, 5000);
    perf_seen(&f, PERF_OTHER, R.ms - 2000);
    check("the screen changed: for none", step(PERF_OTHER) == PERF_CHANGED && key(page(), "secs") == 5);
    later(5000, 0, 5000);
    perf_seen(&f, PERF_PICTURE, R.ms - 2000);
    check("changed and back within a step: for none", step(PERF_OTHER) == PERF_CHANGED);
    later(5000, 0, 5000);
    check("changed at the reading's look: for none", step(PERF_PICTURE) == PERF_CHANGED);
    later(5000, 8000, 100);
    check("then again", step(PERF_PICTURE) == PERF_PICTURE);
    check("only the two of them count", key(page(), "secs") == 10 && near(key(page(), "idle"), 60) && near(key(page(), "session"), 6));
    later(5000, 10000, 0);
    perf_seen(&f, PERF_OTHER, R.ms - 5000);
    later(0, 0, 0);
    step(PERF_OTHER);
    later(5000, 9000, 1000);
    check("without the picture: the other case", step(PERF_OTHER) == PERF_OTHER && key(page(), "secs") == 10);
    logged();

    /* a pid that is gone, used again, a counter that went back */
    fresh();
    step(PERF_PICTURE);
    R.program[PERF_WIFI].pid = 0;
    later(5000, 5000, 500);
    step(PERF_PICTURE);
    check("gone: not said, the others are", key(page(), "wifi") == -1000 && near(key(page(), "decoder"), 10) && near(key(page(), "ours"), 60));
    R.program[PERF_WIFI].pid = 1000 + PERF_WIFI;
    R.program[PERF_WIFI].start = 999999;                /* the same pid, another process */
    R.program[PERF_WIFI].ns = 900000 * MS;
    later(5000, 5000, 500);
    step(PERF_PICTURE);
    check("back: its first step is only a beginning", key(page(), "wifi") == -1000);
    later(5000, 5000, 500);
    step(PERF_PICTURE);
    check("then it counts, of the time it is known", near(key(page(), "wifi"), 10));
    R.program[PERF_WIFI].start = 1000000;               /* used again between two readings */
    R.program[PERF_WIFI].ns = 1800000 * MS;
    later(5000, 5000, 500);
    step(PERF_PICTURE);
    check("a pid used again: what the new one had is not counted", near(key(page(), "wifi"), 10));
    R.program[PERF_WIFI].ns = 5 * MS;
    later(5000, 5000, 0);
    step(PERF_PICTURE);
    check("a counter that went back: not counted", near(key(page(), "wifi"), 10));
    R.idle = 0;
    later(5000, 5000, 500);
    step(PERF_PICTURE);
    check("the idle time went back: that step's is not known", near(key(page(), "idle"), 50));
    R.idle_ok = 0;
    later(5000, 0, 500);
    step(PERF_PICTURE);
    check("no idle time: likewise", near(key(page(), "idle"), 50) && key(page(), "secs") == 35);

    /* steps too long and too short */
    later(16000, 0, 16000);
    check("a step of 16 s: for none", step(PERF_PICTURE) == PERF_CHANGED);
    later(500, 0, 500);
    check("a step of 0.5 s: for none", step(PERF_PICTURE) == PERF_CHANGED);
    later(-500, 0, 0);
    check("time gone back: for none", step(PERF_PICTURE) == PERF_CHANGED);
    later(12000, 12000, 1200);
    check("a step of 12 s counts with its real length", step(PERF_PICTURE) == PERF_PICTURE && key(page(), "secs") == 47);

    /* the page: the last 60 s with the picture */
    fresh();
    step(PERF_PICTURE);
    for (i = 0; i < 12; ++i) {
        later(5000, 1000, 1000);
        step(PERF_PICTURE);
    }
    check("60 s", key(page(), "secs") == 60 && near(key(page(), "session"), 20) && near(key(page(), "idle"), 10));
    for (i = 0; i < 6; ++i) {
        later(5000, 9000, 2000);
        step(PERF_PICTURE);
    }
    check("the oldest go", key(page(), "secs") == 60 && near(key(page(), "session"), 30) && near(key(page(), "idle"), 50));
    for (i = 0; i < 20; ++i) {
        later(5000, 9000, 5000);
        step(PERF_OTHER);
    }
    check("without the picture it stays, and says when that was", key(page(), "secs") == 60 && near(key(page(), "session"), 30) &&
                                                                    key(page(), "at") == 190 && key(page(), "now") == 290);
    for (i = 0; i < 13; ++i) {
        later(5000, 5000, 500);
        step(PERF_PICTURE);
    }
    check("and goes with the next 60 s", near(key(page(), "session"), 10));

    /* the log */
    fresh();
    step(PERF_PICTURE);
    check("not before 30 s", !logged()[0]);
    for (i = 0; i < 3; ++i) {
        later(5000, 5000, 500);
        step(PERF_PICTURE);
    }
    later(5000, 5000, 500);
    step(PERF_OTHER);
    for (i = 0; i < 2; ++i) {
        later(5000, 8000, 250);
        step(PERF_OTHER);
        if (!i)
            check("nor after 25", !logged()[0]);
    }
    snprintf(text, sizeof(text), "%s", logged());
    check("both cases in 30 s: two lines", !strncmp(text, "up=130 case=picture secs=15 all=50.0 idle=50.0 ours=70.0 session=10.0 ", 70) &&
                                               strstr(text, "\nup=130 case=other secs=10 all=20.0 idle=80.0 ours=35.0 session=5.0 ") != 0 &&
                                               strstr(text, " free=200\n") != 0);
    check("then nothing until the next", !logged()[0]);
    for (i = 0; i < 6; ++i) {
        later(5000, 5000, 1000);
        step(PERF_OTHER);
    }
    snprintf(text, sizeof(text), "%s", logged());
    check("each 30 s for itself", !strncmp(text, "up=160 case=other secs=30 all=50.0 ", 35) && near(key(text, "session"), 20) &&
                                      !strstr(text, "picture"));
    for (i = 0; i < 6; ++i) {
        later(5000, 5000, 1000);
        step(i & 1 ? PERF_OTHER : PERF_PICTURE);
    }
    check("nothing counted: that is said", !strcmp(logged(), "up=190 case=changed secs=0\n"));

    /* the session's busiest thread */
    fresh();
    R.threads = 3;
    for (i = 0; i < 3; ++i) {
        R.thread[i].tid = 1 + 2 * i;
        R.thread[i].ns = 1000 * MS;
    }
    step(PERF_PICTURE);
    R.thread[0].ns += 100 * MS;
    R.thread[1].ns += 900 * MS;
    R.thread[2].ns += 200 * MS;
    later(5000, 0, 1200);
    step(PERF_PICTURE);
    check("the busiest thread", near(key(page(), "thread"), 18) && key(page(), "tid") == 3);
    R.thread[1] = R.thread[2];                          /* thread 3 ended; 5 goes on, a new one came */
    R.thread[1].ns += 1500 * MS;
    R.thread[2].tid = 9;
    R.thread[2].ns = 4000 * MS;
    later(5000, 0, 1500);
    step(PERF_PICTURE);
    check("over all steps; a new thread begins", near(key(page(), "thread"), 17) && key(page(), "tid") == 5);
    R.thread[1].ns = 0;
    later(5000, 0, 1500);
    step(PERF_PICTURE);
    check("a thread's counter that went back: not counted", near(key(page(), "thread"), 11.3));
    R.program[PERF_SESSION].pid = 5000;
    R.thread[0].ns = 0;
    step(PERF_PICTURE);
    later(5000, 0, 100);
    step(PERF_PICTURE);
    R.thread[0].ns += 50 * MS;
    later(5000, 0, 100);
    step(PERF_PICTURE);
    check("another session: its own threads only", near(key(page(), "thread"), 0.5) && key(page(), "tid") == 1);
    fresh();
    R.threads = PERF_THREADS;
    for (i = 0; i < PERF_THREADS; ++i)
        R.thread[i].tid = i + 1;
    step(PERF_PICTURE);
    for (k = 0; k < 3; ++k) {                           /* more different threads than there is room for */
        for (i = 0; i < PERF_THREADS; ++i)
            R.thread[i].tid += 40;
        later(5000, 0, 100);
        step(PERF_PICTURE);
    }
    check("many threads: no harm", key(page(), "thread") == 0);

    /* what does not fit is cut, the line still ends */
    fresh();
    step(PERF_PICTURE);
    for (i = 0; i < PERF_PROGRAMS; ++i)
        R.program[i].ns = 0xffffffffffff0000ULL;
    R.ms += 5000;
    step(PERF_PICTURE);
    check("absurd counters: a line", strlen(page()) < PERF_LINE && page()[strlen(page()) - 1] == '\n');

    check("the log's size", !perf_full(0, 999999) && !perf_full(PERF_LOG_LIMIT - 100, 100) && perf_full(PERF_LOG_LIMIT - 100, 101));
    check("looking through /proc: at the start", perf_look(-1, 5, 0, 0));
    check("not without a reason", !perf_look(1000, 1000000, 0, 0));
    check("a program gone: not more often than every 30 s", !perf_look(1000, 30999, 1, 1) && perf_look(1000, 31000, 1, 0));
    check("one not found: every 5 minutes", !perf_look(1000, 300999, 0, 1) && perf_look(1000, 301000, 0, 1));
}

static int num(int source, const char* format, long long at, int a, int b)
{
    char text[200];
    snprintf(text, sizeof(text), format, at, a, b);
    return perf_num(&f, source, text);
}

static void numbers(void)
{
    static const char* const damaged[] = {"", "\n", "pid=5 at=1000 dry=1", "pid=5 at=1000 dry=\n", "pid=5 at=1000 dry\n", "pid=5 at=1000 =1\n",
        "pid=5 dry=1\n", "at=1000 dry=1\n", "pid=5 at=0 dry=1\n", "pid=5 at=1000 dry=1x\n", "pid=5 at=1000 dry=nan\n", "pid=5 at=1000 dry=1e99\n",
        "pid=5 at=1000 dry=1\npid=5 at=2000 dry=1\n", "pid=5 at=1000  dry=1\n"};
    struct perf_numbers n;
    char text[400];
    size_t i;
    for (i = 0; i < sizeof(damaged) / sizeof(damaged[0]); ++i)
        if (perf_read(damaged[i], PERF_FROM_SOUND, &n)) {
            snprintf(text, sizeof(text), "damaged numbers %d taken", (int)i);
            check(text, i == 13 && !n.have[PERF_DRY]);   /* two spaces: a key it does not know */
        }
    memset(text, '1', sizeof(text));
    memcpy(text, "pid=5 at=1000 dry=", 18);
    strcpy(text + 390, "\n");
    check("numbers: too long", !perf_read(text, PERF_FROM_SOUND, &n));
    check("numbers: another source's key is not its own", perf_read("pid=5 at=1000 lost=3 dry=4\n", PERF_FROM_SOUND, &n) && !n.have[PERF_LOST] &&
                                                              n.have[PERF_DRY] && n.value[PERF_DRY] == 4);

    fresh();
    step(PERF_PICTURE);   /* since 100 s */
    check("the first of a source: a beginning", num(PERF_FROM_PICTURE, "pid=5 at=%lld shown=%d slow=%d\n", 101000, 500, 90) == PERF_CHANGED);
    later(5000, 0, 0), step(PERF_PICTURE);
    check("read again unchanged: nothing", num(PERF_FROM_PICTURE, "pid=5 at=%lld shown=%d slow=%d\n", 101000, 500, 90) == PERF_CHANGED);
    later(5000, 0, 0), step(PERF_PICTURE);
    check("the next one counts", num(PERF_FROM_PICTURE, "pid=5 at=%lld shown=%d slow=%d\n", 111000, 1000, 12) == PERF_PICTURE);
    check("pictures per s, the slowest", near(key(page(), "pics"), 50) && key(page(), "slow") == 12);
    later(5000, 0, 0), step(PERF_PICTURE);
    later(5000, 0, 0), step(PERF_PICTURE);
    num(PERF_FROM_PICTURE, "pid=5 at=%lld shown=%d slow=%d\n", 121000, 1600, 7);
    check("over two of them", near(key(page(), "pics"), 55) && key(page(), "slow") == 12);
    later(5000, 0, 0), step(PERF_OTHER);
    later(5000, 0, 0), step(PERF_OTHER);
    check("the screen changed in between: for none", num(PERF_FROM_PICTURE, "pid=5 at=%lld shown=%d slow=%d\n", 131000, 1600, 700) == PERF_CHANGED);
    later(5000, 0, 0), step(PERF_OTHER);
    later(5000, 0, 0), step(PERF_OTHER);
    check("then for the other case", num(PERF_FROM_PICTURE, "pid=5 at=%lld shown=%d slow=%d\n", 141000, 1600, 700) == PERF_OTHER);
    check("the page keeps the picture's", near(key(page(), "pics"), 55) && key(page(), "slow") == 12);
    snprintf(text, sizeof(text), "%s", logged());
    check("the log has them apart", near(key(text, "pics"), 55) && strstr(text, " pics=0.0 slow=700.0 ") != 0);
    check("another process of that name: a beginning", num(PERF_FROM_PICTURE, "pid=6 at=%lld shown=%d slow=%d\n", 142000, 9000, 1) == PERF_CHANGED);
    check("a counter that went back: only the rest", num(PERF_FROM_PICTURE, "pid=6 at=%lld shown=%d slow=%d\n", 152000, 10, 3) == PERF_OTHER);
    check("  no pictures said", f.log_numbers[PERF_OTHER][PERF_FROM_PICTURE].have[PERF_SLOW] && !f.log_numbers[PERF_OTHER][PERF_FROM_PICTURE].have[PERF_SHOWN]);
    check("none for more than a minute: a beginning", num(PERF_FROM_PICTURE, "pid=6 at=%lld shown=%d slow=%d\n", 218000, 20, 3) == PERF_CHANGED);

    fresh();
    step(PERF_PICTURE);
    num(PERF_FROM_WIFI, "pid=9 at=%lld lost=%d dropped=%d signal=-40\n", 100000, 5, 0);
    num(PERF_FROM_SOUND, "pid=8 at=%lld dry=%d cut=%d\n", 100000, 2, 100);
    later(5000, 0, 0), step(PERF_PICTURE);
    num(PERF_FROM_WIFI, "pid=9 at=%lld lost=%d dropped=%d signal=-48\n", 104000, 17, 0);
    num(PERF_FROM_SOUND, "pid=8 at=%lld dry=%d cut=%d\n", 104000, 3, 100);
    check("Wi-Fi and sound", key(page(), "lost") == 12 && key(page(), "dropped") == 0 && key(page(), "signal") == -48 && key(page(), "dry") == 1 &&
                                 key(page(), "cut") == 0);
    check("no gap measured today: not said", key(page(), "gap") == -1000);
    num(PERF_FROM_SOUND, "pid=8 at=%lld dry=%d cut=0 gap=%d\n", 105000, 3, 71);
    check("said once a sound output has it", key(page(), "gap") == 71);
    for (i = 0; i < 40; ++i) {
        later(5000, 0, 0), step(PERF_PICTURE);
        num(PERF_FROM_SOUND, "pid=8 at=%lld dry=%d cut=0 gap=%d\n", 110000 + 5000 * (long long)i, 3, 5);
    }
    check("the page: only of its 60 s", key(page(), "gap") == 5 && key(page(), "lost") == -1000);
}

/* ---- the whole program ---- */

static struct { int pid; unsigned long long start, ns; const char* path; int threads; } W[16];
static int w_n, w_looks, w_calls, w_late;   /* the calls of sys_program and sys_idle */
static long long w_ms;
static unsigned long long w_idle;
static void (*w_script)(long long s);

static int sys_program(int pid, unsigned long long* start, unsigned long long* ns, struct perf_thread* thread, int* threads)
{
    int i, k;
    w_calls += 3;
    for (i = 0; i < w_n; ++i)
        if (W[i].pid == pid) {
            *start = W[i].start;
            *ns = W[i].ns;
            for (k = 0; thread && k < W[i].threads; ++k) {
                thread[k].tid = k + 1;
                thread[k].ns = k ? W[i].ns / 4 : W[i].ns / 2;
                *threads = k + 1;
                ++w_calls;
            }
            return 1;
        }
    return 0;
}
static int sys_idle(int* cpus, unsigned long long* ns)
{
    w_calls += 2;
    *cpus = 2;
    *ns = w_idle;
    return 1;
}
static void sys_look(void (*found)(int, const char*))
{
    int i;
    ++w_looks;
    for (i = 0; i < w_n; ++i)
        found(W[i].pid, W[i].path);
}
static long long sys_free(void) { return 212LL * 1048576; }
static long long sys_ms(void) { return w_ms; }
static void sys_settle(void) {}
static void sys_sleep(long long until)
{
    int i;
    long long ms = until - w_ms;
    if (ms <= 0)
        ++w_late;
    else {
        for (i = 0; i < w_n; ++i)
            W[i].ns += (unsigned long long)ms * MS / 10;      /* 10 % of a CPU thread each */
        w_idle += (unsigned long long)ms * MS;               /* 50 % of the whole */
        w_ms = until;
    }
    if (w_script)
        w_script(w_ms / 1000);
    if (w_ms > 24 * 3600000LL) {
        printf("FAIL it does not end\n");
        exit(1);
    }
}

static void put(const char* path, const char* text)
{
    char p[300];
    FILE* o;
    snprintf(p, sizeof(p), "%s%s", NBT_PERF_ROOT, path);
    if (!text) {
        unlink(p);
        return;
    }
    if ((o = fopen(p, "w")) != 0) {
        fputs(text, o);
        fclose(o);
    }
}
static const char* get(const char* path)
{
    static char text[8192];
    char p[300];
    snprintf(p, sizeof(p), "%s%s", NBT_PERF_ROOT, path);
    read_file(p, text, sizeof(text));
    return text;
}
static int is(const char* path)
{
    char p[300];
    snprintf(p, sizeof(p), "%s%s", NBT_PERF_ROOT, path);
    return access(p, F_OK) == 0;
}
#define BOX "/var/opt/hmi/data/rw/NbtAndroidAutoRT/measure-perf"
#define LOG "/fs/ram3/nbt-aa-native/perf.log"
#define PAGE_FILE "/fs/ram3/nbt-aa-status/perf"

static void process(int pid, unsigned long long start, const char* path, int threads)
{
    W[w_n].pid = pid;
    W[w_n].start = start;
    W[w_n].ns = 0;
    W[w_n].path = path;
    W[w_n++].threads = threads;
}
static void world(void)
{
    w_n = w_looks = w_calls = w_late = 0;
    w_ms = 50000;
    memset(g_program, 0, sizeof(g_program));
    g_stop = 0;
    process(2, 1, "/bin/devc-con", 0);
    process(101, 10, "/opt/hmi/HmiMain3D", 0);
    process(102, 11, "/opt/nav/NavigationMapViewer_NV", 0);
    process(103, 12, "/opt/nav/NavNBTHighController", 0);
    process(104, 13, "/fs/ram3/nbt-aa-native/native_service", 0);
    process(105, 14, "/fs/ram3/nbt-aa-native/nbt_decoder", 0);
    process(106, 15, "/fs/ram3/nbt-aa-native/oneplus_native", 12);
    process(107, 16, "/fs/ram3/nbt-aa-native/nbt_knob", 0);
    process(108, 17, "/fs/ram3/nbt-aa-native/nbt_cluster", 0);
    process(109, 18, "/x/slot-b/nbt_perf", 0);
    put("/fs/ram3/nbt-aa-state", "state=running\nphone=1\nsession=1\nreboot=0\nkind=android\n");
    put("/fs/ram3/nbt-aa-step", "ready\n");
    put("/fs/ram3/nbt-aa-hidden", 0);
    put(LOG, 0);
    put(LOG ".1", 0);
    put(BOX, "");
}
static int run(void (*script)(long long s))
{
    char program[200], *argv[] = {program, 0};
    snprintf(program, sizeof(program), "%s/slot-b/nbt_perf", NBT_PERF_ROOT);
    w_script = script;
    return perf_main(1, argv);
}

static char s_page[500], s_page2[500], s_log[8192];
static int s_measuring, s_looks;
static void drive(long long s)
{
    if (s == 75) {
        nbt_status_put("sound.num", "pid=106 at=60000 dry=4 cut=0\n");
        s_measuring = is("/fs/ram3/nbt-aa-status/measuring");
    }
    if (s == 91)
        nbt_status_put("sound.num", "pid=106 at=90000 dry=6 cut=0\n");
    if (s == 112)
        snprintf(s_page, sizeof(s_page), "%s", get(PAGE_FILE));
    if (s == 113)
        put("/fs/ram3/nbt-aa-hidden", "");
    if (s == 171)
        snprintf(s_page2, sizeof(s_page2), "%s", get(PAGE_FILE));
    if (s == 172)
        put(BOX, 0);
}
static void pids(long long s)
{
    if (s == 62)
        W[4].pid = 0;                 /* native_service is gone */
    if (s == 81)
        s_looks = w_looks;
    if (s == 84) {                    /* another program has nbt_decoder's pid now */
        W[5].start = 99;
        W[5].path = "/bin/sh";
    }
    if (s == 120) {
        snprintf(s_page, sizeof(s_page), "%s", get(PAGE_FILE));
        put(BOX, 0);
    }
}
static void untick(long long s) { if (s == 53) put(BOX, 0); }
static void term(long long s) { if (s == 63) stop(SIGTERM); }
static void nobody(long long s)
{
    if (s == 60) {
        put("/fs/ram3/nbt-aa-state", 0);
        put("/fs/ram3/nbt-aa-step", 0);          /* CarPlay without its first picture */
    }
    if (s == 90)
        put("/fs/ram3/nbt-aa-state", "state=running\nphone=1\nsession=2\nreboot=0\nkind=carplay\n");
    if (s == 91)
        process(300, 500, "/fs/ram3/nbt-aa-native/nbt_carplay", 3);
    if (s == 121) {
        snprintf(s_log, sizeof(s_log), "%s", get(LOG));
        put(BOX, 0);
    }
}
static void stale(long long s)
{
    char p[300];
    struct utimbuf old = {time(0) - 60, time(0) - 60};
    snprintf(p, sizeof(p), "%s/fs/ram3/nbt-aa-state", NBT_PERF_ROOT);
    utime(p, &old);
    if (s == 90)
        put(BOX, 0);
}
static void debug(long long s)
{
    put("/var/opt/hmi/data/rw/NbtAndroidAutoRT/decoder.debuginteraction", s < 90 ? "" : 0);
    if (s == 90)
        put(BOX, 0);
}
static int s_calls;
static void cost(long long s)
{
    if (s == 74 || s == 79)      /* before and after the step at 75 s */
        s_calls = w_calls - s_calls;
    if (s == 79)
        put(BOX, 0);
}
static void hours(long long s) { if (s >= 50 + 3 * 3600) put(BOX, 0); }
static void persistent(long long s)
{
    if (s == 82)
        put(BOX, 0);
}

static void program(void)
{
    struct stat st;
    char path[300];
    int i, status = 0, fd;
    pid_t child;
    snprintf(path, sizeof(path), "mkdir -p %s/fs/ram3/nbt-aa-native %s/slot-b %s/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs", NBT_PERF_ROOT,
             NBT_PERF_ROOT, NBT_PERF_ROOT);
    if (system(path))
        exit(3);
    put("/slot-b/version", "2.0-test\r\n");

    world();
    put(BOX, 0);
    check("not ticked: ends at once", run(0) == 0 && w_calls == 0 && !is(LOG) && !is(PAGE_FILE));

    world();
    check("runs until the box is unticked", run(drive) == 0 && w_ms >= 172000 && w_ms <= 173000);
    check("  no late second", w_late == 0);
    check("  the other programs are asked for their numbers", s_measuring);
    check("  the page: 60 s with the picture", !strncmp(s_page, "perf now=110 at=110 secs=60 all=50.0 idle=50.0 ours=60.0 session=10.0 decoder=10.0 service=10.0 "
                                                              "knob=10.0 cluster=10.0 perf=10.0 map=10.0 nav=10.0 idrive=10.0 thread=5.0 tid=1 dry=2 cut=0 free=212\n", 60) &&
                                                   key(s_page, "wifi") == -1000 && key(s_page, "tid") == 1 && key(s_page, "dry") == 2 && key(s_page, "free") == 212);
    check("  a minute later without it", key(s_page2, "now") == 170 && key(s_page2, "at") == 110 && key(s_page2, "secs") == 60);
    check("  nothing left behind", !is(PAGE_FILE) && !is("/fs/ram3/nbt-aa-status/measuring") && !is("/fs/ram3/nbt-aa-status/sound.num"));
    snprintf(s_log, sizeof(s_log), "%s", get(LOG));
    check("  the log begins with its version, units and columns", !strncmp(s_log, "# nbt_perf 1, package 2.0-test, slot-b. ", 40) &&
                                                                      strstr(s_log, "%% ") == 0 && strstr(s_log, "% of ONE CPU thread") != 0 &&
                                                                      strstr(s_log, " is left out\nup=80 case=picture secs=30 ") != 0);
    check("  a line every 30 s", strstr(s_log, "\nup=110 case=picture secs=30 ") && strstr(s_log, "\nup=140 case=other secs=25 ") &&
                                     strstr(s_log, "\nup=170 case=other secs=30 ") && !strstr(s_log, "\nup=140 case=picture"));
    printf("the page's file: %sthe log: %s", s_page, s_log);

    world();
    run(pids);
    check("a program gone: /proc is looked through again, once", s_looks == 2);
    check("  the page goes on without it", key(s_page, "service") >= 0 && key(s_page, "decoder") >= 0);   /* of the time they were there */
    check("  a pid that is another program's now is not taken for it", g_program[PERF_DECODER].pid == 0 && g_program[PERF_SERVICE].pid == 0);
    check("  that is not looked for more often than every 30 s", w_looks <= 4);

    world();
    run(untick);
    check("unticked: ends within two seconds", w_ms <= 55000);
    world();
    run(term);
    check("told to end: ends, leaves nothing", w_ms <= 64000 && !is("/fs/ram3/nbt-aa-status/measuring") && !is(PAGE_FILE) && is(BOX));

    world();
    run(nobody);
    check("no phone: the other case", strstr(s_log, "\nup=110 case=other secs=30 ") != 0);
    check("  a session that begins is found", g_program[PERF_SESSION].pid == 300);
    world();
    run(stale);
    check("native_service gone, its state left: no picture", !strstr(get(LOG), "case=picture"));
    world();
    run(debug);
    check("the picture kept hidden (debug interaction): no picture", !strstr(get(LOG), "case=picture"));

    /* the log's size: three hours in a world whose log is nearly full */
    world();
    snprintf(path, sizeof(path), "%s%s", NBT_PERF_ROOT, LOG);
    fd = open(path, O_WRONLY | O_CREAT, 0644);
    if (ftruncate(fd, PERF_LOG_LIMIT - 5000))
        exit(3);
    close(fd);
    run(hours);
    check("the log full: the .1", is(LOG ".1") && stat(path, &st) == 0 && st.st_size < PERF_LOG_LIMIT);
    snprintf(path, sizeof(path), "%s%s.1", NBT_PERF_ROOT, LOG);
    check("  not over the limit", stat(path, &st) == 0 && st.st_size <= PERF_LOG_LIMIT && st.st_size > PERF_LOG_LIMIT - 2 * PERF_LINE);
    check("  the new one has its first line", !strncmp(get(LOG), "# nbt_perf 1, ", 14));

    /* persistent logging: the package's folder */
    world();
    put("/fs/ram3/nbt-aa-logging", "on\n");
    run(persistent);
    check("persistent logging: in the package's logs", is("/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/perf.log") && !is(LOG));
    put("/fs/ram3/nbt-aa-logging", 0);

    /* one at a time */
    world();
    close(open(LOCK, O_RDONLY));   /* this process has the lock from the runs before: closing the file gives it up */
    child = fork();
    if (!child) {
        struct flock l;
        const int lock = open(LOCK, O_RDWR | O_CREAT, 0600);
        memset(&l, 0, sizeof(l));
        l.l_type = F_WRLCK;
        l.l_whence = SEEK_SET;
        fcntl(lock, F_SETLK, &l);
        put("/locked", "");
        sleep(20);
        _exit(0);
    }
    for (i = 0; i < 500 && !is("/locked"); ++i)
        usleep(10000);
    check("a second one: does not start", run(0) == 0 && w_calls == 0 && !is(LOG));
    check("  it waits 4 s for the one before to end", w_ms == 54000);
    kill(child, SIGKILL);
    waitpid(child, &status, 0);
    check("  the other one had it until then", WIFSIGNALED(status));
    world();
    run(untick);
    check("  the lock is gone with its process", w_calls > 0);

    /* its cost: the calls to the process manager in one step, as the fakes count them (open, devctl, close; one more for each
     * thread of the session) */
    world();
    s_calls = 0;
    run(cost);
    printf("%d calls to the process manager in a step (9 programs, a session of 12 threads)\n", s_calls);
    check("its cost", s_calls <= 3 * 9 + 12 + 2);
}

int main(void)
{
    arithmetic();
    numbers();
    program();
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
