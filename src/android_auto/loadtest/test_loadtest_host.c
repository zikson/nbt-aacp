/* Host test of nbt_loadtest: it ends on time, by its alarm and by its limit of processor time when what comes before is broken,
 * at another gear and at the parking assistant; its threads, their priority and breaths, its status line, log and lock.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 *
 * Linux, 64 and 32 bit, in src/android_auto/loadtest; about 25 s, two processors busy for part of them. It writes test-load-*
 * into the current folder.
 *   gcc -std=gnu99 -O2 -Wall -Wextra test_loadtest_host.c -o test_loadtest -lpthread && ./test_loadtest
 *   gcc -m32 -std=gnu99 -O2 -Wall -Wextra test_loadtest_host.c -o test_loadtest32 -lpthread && ./test_loadtest32
 */
#define _GNU_SOURCE
#define LOADTEST_STATUS "test-load-status"
#define LOADTEST_LOCK "test-load-lock"
#define LOADTEST_LOG "test-load-logs/load-test.log"
#define LOADTEST_GEAR "test-load-gear"
#define LOADTEST_PDC "test-load-pdc"
#define LOADTEST_MS(s) ((s) * g_unit)
static int g_unit = 200;          /* ms: a "second" of the run; the alarm keeps real ones */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* what the program did, seen from outside: shared with its process */
enum { SLEEPS = 200 };
static struct seen {
    int limits, first_core, cpu_limit;        /* setrlimit calls; the first was RLIMIT_CORE 0; RLIMIT_CPU's */
    int threads, prio, rr10, other_prio;      /* pthread_create calls; settings of a priority, SCHED_RR 10, anything else */
    int alarms;                               /* the first alarm's seconds */
    int sleeps;
    struct { long tid; long long from, to, asked; } sleep[SLEEPS];
} *g_seen;
static int g_no_locks, g_frozen, g_no_alarm, g_no_prio, g_fail_thread, g_cpus, g_crash;   /* what is broken */

static int fake_lock(int fd, int what, struct flock* l)
{
    errno = ENOSYS;
    return g_no_locks ? -1 : fcntl(fd, what, l);
}
static int fake_clock(clockid_t id, struct timespec* t)
{
    static struct timespec still;
    const int r = clock_gettime(id, t);
    if (g_frozen && id == CLOCK_MONOTONIC) {
        if (!still.tv_sec)
            still = *t;
        *t = still;
    }
    return r;
}
static unsigned fake_alarm(unsigned s)
{
    if (s)
        g_seen->alarms = (int)s;
    return g_no_alarm ? 0 : alarm(s);
}
static int fake_setrlimit(int what, const struct rlimit* r)
{
    if (!g_seen->limits++)
        g_seen->first_core = what == RLIMIT_CORE && !r->rlim_cur && !r->rlim_max;
    if (what == RLIMIT_CPU)
        g_seen->cpu_limit = (int)r->rlim_cur;
    return setrlimit(what, r);
}
static int fake_priority(pthread_t t, int policy, const struct sched_param* p)
{
    (void)t;
    if (__sync_add_and_fetch(&g_seen->prio, 1) >= g_no_prio && g_no_prio)   /* 1: the main thread's, 2: a load thread's */
        return EPERM;
    __sync_add_and_fetch(policy == SCHED_RR && p->sched_priority == 10 ? &g_seen->rr10 : &g_seen->other_prio, 1);
    return 0;
}
static int fake_create(pthread_t* t, const pthread_attr_t* a, void* (*f)(void*), void* arg)
{
    if (g_crash)
        raise(SIGSEGV);
    if (++g_seen->threads == g_fail_thread)
        return EAGAIN;
    return pthread_create(t, a, f, arg);
}
static long fake_sysconf(int what) { return g_cpus ? g_cpus : sysconf(what); }
static long long real_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}
static int fake_sleep(const struct timespec* t, struct timespec* left)
{
    const long long from = real_us();
    const int r = nanosleep(t, left), i = __sync_fetch_and_add(&g_seen->sleeps, 1);
    if (i < SLEEPS) {
        g_seen->sleep[i].tid = syscall(SYS_gettid);
        g_seen->sleep[i].asked = t->tv_nsec / 1000000;
        g_seen->sleep[i].from = from;
        g_seen->sleep[i].to = real_us();
    }
    return r;
}
#define fcntl fake_lock
#define clock_gettime fake_clock
#define alarm fake_alarm
#define setrlimit fake_setrlimit
#define pthread_setschedparam fake_priority
#define pthread_create fake_create
#define sysconf fake_sysconf
#define nanosleep fake_sleep
#define main loadtest_main
#include "nbt_loadtest.c"
#undef main
#undef fcntl
#undef clock_gettime
#undef alarm
#undef setrlimit
#undef pthread_setschedparam
#undef pthread_create
#undef sysconf
#undef nanosleep

static int g_fail, g_n;
static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_fail;
        printf("FAIL %s\n", what);
    }
}

static char g_text[8192];
static const char* text(const char* path)
{
    const int fd = open(path, O_RDONLY);
    const ssize_t n = fd < 0 ? 0 : read(fd, g_text, sizeof(g_text) - 1);
    if (fd >= 0)
        close(fd);
    g_text[n > 0 ? n : 0] = 0;
    return g_text;
}
static void put(const char* path, const char* s)   /* as the plugin writes them: emptied, then written */
{
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (write(fd, s, strlen(s)) < 0)
        printf("not written: %s\n", path);
    close(fd);
}
static void car(const char* gear, const char* pdc)
{
    unlink(LOADTEST_GEAR);
    unlink(LOADTEST_PDC);
    if (gear)
        put(LOADTEST_GEAR, gear);
    if (pdc)
        put(LOADTEST_PDC, pdc);
}
static const char* const kP = "{\"gear\":3}\n";
static const char* const kOff = "{\"PDCStatus\":2}\n";

/* a status line, whole and exactly as the menu reads it */
static struct { long long at, want, took, threads, busy; char state[20]; } g_line;
static int whole_line(const char* s)
{
    char again[200];
    if (sscanf(s, "load at=%lld want=%lld took=%lld threads=%lld busy=%lld state=%19s", &g_line.at, &g_line.want, &g_line.took,
               &g_line.threads, &g_line.busy, g_line.state) != 6)
        return 0;
    snprintf(again, sizeof(again), "load at=%lld want=%lld took=%lld threads=%lld busy=%lld state=%s\n", g_line.at, g_line.want,
             g_line.took, g_line.threads, g_line.busy, g_line.state);
    return !strcmp(s, again) && g_line.busy >= 0 && g_line.busy <= 100 && g_line.took >= 0;
}
static int line(const char* state, int want, int threads, long long least, long long most)
{
    const long long now = real_us() / 1000000;
    const int ok = whole_line(text(LOADTEST_STATUS)) && !strcmp(g_line.state, state) && g_line.want == want &&
                   g_line.threads == threads && g_line.took >= least && g_line.took <= most && g_line.at <= now &&
                   (g_frozen || g_line.at >= now - 2);
    if (!ok)
        printf("     status: %s\n", g_text);
    return ok;
}

static long long g_took;          /* of the last program, ms, by the test's own clock */
static pid_t start(const char* arg)
{
    pid_t p;
    unlink(LOADTEST_STATUS);
    memset(g_seen, 0, sizeof(*g_seen));
    fflush(stdout);
    g_took = real_us();
    p = fork();
    if (!p) {
        char name[] = "nbt_loadtest", a[8];
        char* argv[] = {name, a, 0};
        snprintf(a, sizeof(a), "%s", arg ? arg : "");
        if (!freopen("test-load-out", "w", stdout))
            _exit(99);
        exit(loadtest_main(arg ? 2 : 1, argv));
    }
    return p;
}
/* its exit status, -1 if it was killed */
static int end(pid_t p)
{
    int st;
    waitpid(p, &st, 0);
    g_took = (real_us() - g_took) / 1000;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int program(const char* arg) { return end(start(arg)); }

static int threads_of(pid_t p)
{
    char path[40];
    const char* t;
    snprintf(path, sizeof(path), "/proc/%d/status", (int)p);
    t = strstr(text(path), "\nThreads:");
    return t ? atoi(t + 9) : 0;
}

/* the usage, and nothing started without it */
static void usage(void)
{
    static const char* const bad[] = {"", "0", "2", "3", "10", "15", "51", "-1", "1 ", " 1", "1x", "5s", "one"};
    struct stat st;
    unsigned i;
    int ok = program(0) == 2;
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
        ok = ok && program(bad[i]) == 2 && !g_seen->threads && !g_seen->alarms && stat(LOADTEST_STATUS, &st) != 0 &&
             strstr(text("test-load-out"), "usage: nbt_loadtest 1|5") && g_seen->first_core;
    check("anything but 1 or 5: the usage", ok);
}

/* a run of a whole second: time, threads, breaths */
static void one_second(void)
{
    long tid[2] = {0, 0};
    int i, k, n[2] = {0, 0}, both = 0, most = 0, now;
    pid_t p;
    g_unit = 1000;
    p = start("1");
    for (i = 0; i < 60; ++i) {
        usleep(10000);
        now = threads_of(p);
        most = now > most ? now : most;
    }
    check("running", line("running", 1, 0, 0, 0));
    check("1 s: done", end(p) == 0 && line("done", 1, 2, 1000, 1100));
    printf("     %s", text("test-load-out"));
    check("on time", g_took >= 999 && g_took < 1150);   /* the program counts in whole ms */
    check("two threads and the main one, never more", most == 3 && g_seen->threads == 2);
    check("busy", g_line.busy >= 60 && g_line.busy <= 96);   /* 40 of 1000 ms are breaths */
    check("priority 10 for the three, nothing else", g_seen->rr10 == 3 && !g_seen->other_prio);
    check("no core file, first of all", g_seen->first_core);
    check("the other two ends", g_seen->alarms == 2 && g_seen->cpu_limit == 5);
    /* the breaths: 10 ms each, four in each thread, at the same time */
    for (i = 0; i < g_seen->sleeps && i < SLEEPS; ++i) {
        if (g_seen->sleep[i].asked != BREATH_MS || g_seen->sleep[i].tid == (long)p)
            continue;
        k = !tid[0] || tid[0] == g_seen->sleep[i].tid ? 0 : 1;
        tid[k] = g_seen->sleep[i].tid;
        ++n[k];
        if (k)
            continue;
        for (now = 0; now < g_seen->sleeps && now < SLEEPS; ++now)
            if (g_seen->sleep[now].asked == BREATH_MS && g_seen->sleep[now].tid != tid[0] && g_seen->sleep[now].tid != (long)p &&
                g_seen->sleep[now].from < g_seen->sleep[i].from + 5000 && g_seen->sleep[now].to > g_seen->sleep[i].from + 5000)
                ++both;
    }
    check("four breaths a thread", n[0] == 4 && n[1] == 4);
    check("both threads at the same time", both == 4);
    g_unit = 200;
}

/* each end without the ones before it */
static void ends(void)
{
    check("5 of them", program("5") == 0 && line("done", 5, 2, 1000, 1100) && g_seen->alarms == 6 && g_seen->cpu_limit == 13);
    g_frozen = 1;
    check("its clock stands still: the alarm", program("1") == 128 + SIGALRM && line("failed", 1, 2, 0, 0) && g_took >= 1900 &&
                                                   g_took < 2300);
    check("and the log says so", strstr(text("test-load-out"), " s: failed by signal 14, 0 ms, ") != 0);
    g_no_alarm = 1;
    check("no alarm either: the limit of processor time", program("1") == 128 + SIGXCPU && line("failed", 1, 2, 0, 0) &&
                                                             g_took >= 2300 && g_took < 6000);
    g_frozen = g_no_alarm = 0;
    g_unit = 5000;
    check("its end too late: the alarm", program("1") == 128 + SIGALRM && line("failed", 1, 2, 1900, 2300));
    g_unit = 200;
    g_crash = 1;
    check("a crash", program("1") == 128 + SIGSEGV && line("failed", 1, 0, 0, 100));
    g_crash = 0;
    g_fail_thread = 1;
    check("no thread", program("1") == 1 && line("failed", 1, 0, 0, 100));
    g_fail_thread = 2;
    check("no second thread: the first ends at once", program("1") == 1 && line("failed", 1, 1, 0, 100));
    g_fail_thread = 0;
    g_no_prio = 1;
    check("no priority: no load", program("1") == 1 && line("failed", 1, 0, 0, 100) && !g_seen->threads);
    g_no_prio = 2;
    check("no priority for a thread: over at once", program("1") == 1 && line("failed", 1, 2, 0, 120) && g_seen->threads == 2);
    g_no_prio = 0;
    {
        pid_t p = start("5");
        usleep(300000);
        kill(p, SIGTERM);
        check("somebody ends it", end(p) == 128 + SIGTERM && line("failed", 5, 2, 250, 450));
    }
    g_cpus = 1;
    check("one processor: one thread", program("1") == 0 && line("done", 1, 1, 200, 300) && g_seen->threads == 1 && g_seen->cpu_limit == 3);
    g_cpus = 18;
    check("18: two", program("1") == 0 && line("done", 1, 2, 200, 300) && g_seen->threads == 2 && g_seen->cpu_limit == 5);
    g_cpus = -1;
    check("not known: one", program("1") == 0 && line("done", 1, 1, 200, 300));
    g_cpus = 0;
}

/* the car changes while it runs */
static void stops(const char* what, const char* gear, const char* pdc)
{
    long long at;
    const pid_t p = start("5");
    usleep(330000);
    at = real_us();
    if (gear && gear[0] == '-')
        unlink(LOADTEST_GEAR);
    else if (gear)
        put(LOADTEST_GEAR, gear);
    if (pdc && pdc[0] == '-')
        unlink(LOADTEST_PDC);
    else if (pdc)
        put(LOADTEST_PDC, pdc);
    check(what, end(p) == 1 && real_us() - at < 90000 && line("stopped", 5, 2, 330, 480));
    car(kP, kOff);
}
static void refused(const char* what, const char* gear, const char* pdc)
{
    car(gear, pdc);
    check(what, program("1") == 1 && !g_seen->threads && line("stopped", 1, 0, 0, 100));
    car(kP, kOff);
}
static void the_car(void)
{
    int i, ok = 1;
    pid_t p;
    stops("P to R", "{\"gear\":2}\n", 0);
    check("the log has both gears", strstr(text("test-load-out"), " 5 s: stopped, ") &&
                                        strstr(g_text, "gear 3 to 2, parking assistant 2 to 2\n"));
    stops("P to D", "{\"gear\":5}\n", 0);
    stops("P to N", "{\"gear\":1}\n", 0);
    stops("the gear not known any more", "{\"error\":400}\n", 0);
    stops("its file empty", "", 0);
    stops("its file gone", "-", 0);
    stops("the parking assistant on", 0, "{\"PDCStatus\":1}\n");
    check("the log has it", strstr(text("test-load-out"), "gear 3 to 3, parking assistant 2 to 1\n") != 0);
    stops("the side cameras", 0, "{\"PDCStatus\":100}\n");
    stops("its file gone", 0, "-");
    stops("nonsense in it", 0, "nonsense");
    p = start("5");
    for (i = 0; i < 40; ++i) {   /* the same values again, whole each time */
        put("test-load-new", i & 1 ? kP : kOff);
        rename("test-load-new", i & 1 ? LOADTEST_GEAR : LOADTEST_PDC);
        usleep(20000);
    }
    check("the same values written again change nothing", end(p) == 0 && line("done", 5, 2, 1000, 1100));

    refused("in R", "{\"gear\":2}\n", kOff);
    refused("in N", "{\"gear\":1}\n", kOff);
    refused("in D", "{\"gear\":5}\n", kOff);
    check("the log has the gear", strstr(text("test-load-out"), " 1 s: stopped, ") &&
                                      strstr(g_text, "0 threads at priority 10, busy 0 %, gear 5 to 5, parking assistant 2 to 2\n"));
    refused("the gear not known", 0, kOff);
    refused("a manual gearbox's 15", "{\"gear\":15}\n", kOff);
    refused("iDrive's error for the gear", "{\"error\":400}\n", kOff);
    refused("gear 0", "{\"gear\":0}\n", kOff);
    refused("an empty file", "", kOff);
    refused("the parking assistant on", kP, "{\"PDCStatus\":1}\n");
    refused("the parking assistant not known", kP, 0);
    refused("iDrive's error for it", kP, "{\"error\":400}\n");
    refused("the side cameras", kP, "{\"PDCStatus\":100}\n");
    refused("neither known", 0, 0);
    for (i = 0; i < 40; ++i) {
        char g[32];
        snprintf(g, sizeof(g), "{\"gear\":%d}\n", i);
        car(g, kOff);
        g_unit = 30;
        ok = ok && program("1") == (i != 3) && g_seen->threads == (i == 3 ? 2 : 0);
        g_unit = 200;
    }
    car(kP, kOff);
    check("in P, in no other gear", ok);
}

/* a second one is refused while the first runs, not after the first was killed */
static void two(void)
{
    struct stat st;
    pid_t p = start("5");
    usleep(300000);
    unlink(LOADTEST_STATUS);
    check("the second is refused", program("1") == 1 && !g_seen->threads && strstr(text("test-load-out"), "one is running already"));
    check("and leaves the status alone", stat(LOADTEST_STATUS, &st) != 0);
    check("the first goes on", end(p) == 0 && line("done", 5, 2, 1000, 1100));
    p = start("5");
    usleep(300000);
    kill(p, SIGKILL);
    check("killed", end(p) == -1);
    check("its last word", whole_line(text(LOADTEST_STATUS)) == 0 || !strcmp(g_line.state, "running"));
    check("after that: another", program("1") == 0 && line("done", 1, 2, 200, 300));
}
static void without_locks(void)
{
    char s[64];
    const long long now = real_us() / 1000000;
    g_no_locks = 1;
    two();
    snprintf(s, sizeof(s), "%d %lld\n", (int)getpid(), now);
    put(LOADTEST_LOCK, s);
    check("no locks: a living one's time", program("1") == 1 && !g_seen->threads);
    snprintf(s, sizeof(s), "%d %lld\n", (int)getpid(), now - 20);
    put(LOADTEST_LOCK, s);
    check("its number used again by another program: free", program("1") == 0);
    snprintf(s, sizeof(s), "%d %lld\n", (int)getpid(), now + 1000);
    put(LOADTEST_LOCK, s);
    check("a time to come: free", program("1") == 0);
    put(LOADTEST_LOCK, "\xff\xfe garbage");
    check("garbage: free", program("1") == 0);
    put(LOADTEST_LOCK, "");
    check("empty: free", program("1") == 0);
    g_no_locks = 0;
}

/* a reader at any moment gets a whole line */
static void always_whole(void)
{
    int bad = 0, reads = 0, running = 0, done = 0, here, st, i;
    pid_t p;
    g_unit = 60;
    for (i = 0; i < 6; ++i) {
        p = start(i & 1 ? "5" : "1");
        here = 0;
        while (waitpid(p, &st, WNOHANG) == 0) {
            const char* s = text(LOADTEST_STATUS);
            if (!s[0]) {
                bad += here;      /* once it is there, never without a line */
                continue;
            }
            here = 1;
            ++reads;
            if (!whole_line(s))
                ++bad;
            running += !strcmp(g_line.state, "running");
            done += !strcmp(g_line.state, "done");
        }
    }
    g_unit = 200;
    check("the status at any moment: a whole line", !bad && reads > 1000 && running && running + done == reads);
    check("no .new left", access(LOADTEST_STATUS ".new", F_OK) != 0);
    fflush(stdout);
    p = fork();                   /* and while it is written all the time */
    if (!p) {
        g_want = 5;
        for (i = 0; i < 40000; ++i)
            status(i & 1 ? "running" : "done", now_ms(), i);
        _exit(0);
    }
    for (bad = reads = 0; waitpid(p, &st, WNOHANG) == 0; ++reads)
        bad += !whole_line(text(LOADTEST_STATUS));
    check("written all the time: a whole line", !bad && reads > 1000);
}

static void the_log(void)
{
    struct stat st;
    int i, y, mo, d, h, m, s, ms, h2, m2, s2, ms2, want, took, thr, prio, busy, g0, g1, p0, p1;
    long long from, to;
    char state[20], day[16], real[16];
    const time_t t = time(0);
    FILE* f;
    unlink(LOADTEST_LOG);
    rmdir("test-load-logs");
    check("without the log's folder: runs, no log", program("1") == 0 && stat(LOADTEST_LOG, &st) != 0);
    mkdir("test-load-logs", 0700);
    check("with it", program("1") == 0);
    check("one line, the one it prints", strlen(text("test-load-out")) > 100 && strchr(g_text, '\n') == strrchr(g_text, '\n'));
    strftime(real, sizeof(real), "%Y-%m-%d", localtime(&t));
    i = sscanf(text(LOADTEST_LOG), "%d-%d-%d %d:%d:%d.%d to %d:%d:%d.%d CPU load %d s: %19[a-z], %d ms, uptime %lld to %lld ms, "
               "%d threads at priority %d, busy %d %%, gear %d to %d, parking assistant %d to %d", &y, &mo, &d, &h, &m, &s, &ms, &h2,
               &m2, &s2, &ms2, &want, state, &took, &from, &to, &thr, &prio, &busy, &g0, &g1, &p0, &p1);
    check("its values", i == 23 && want == 1 && !strcmp(state, "done") && thr == 2 && prio == 10 && busy > 50 && g0 == 3 &&
                            g1 == 3 && p0 == 2 && p1 == 2);
    snprintf(day, sizeof(day), "%04d-%02d-%02d", y % 10000, mo % 100, d % 100);
    check("the date", !strcmp(day, real));
    check("the two clocks agree", to - from == took && took >= 200 && took < 300 &&
          (((h2 - h) * 3600 + (m2 - m) * 60 + s2 - s) * 1000 + ms2 - ms + 86400000) % 86400000 == took);
    check("uptime", to <= real_us() / 1000 && to > real_us() / 1000 - 1000);
    check("a second run: a second line", program("1") == 0 && stat(LOADTEST_LOG, &st) == 0 && st.st_size > 250 && st.st_size < 500);
    f = fopen(LOADTEST_LOG, "w");
    for (i = 0; f && i < LOG_LIMIT; ++i)
        fputc('x', f);
    if (f)
        fclose(f);
    check("a full log", program("1") == 0 && stat(LOADTEST_LOG, &st) == 0 && st.st_size == LOG_LIMIT);
    /* over midnight */
    {
        char b[20];
        *clock_text(b, 86400000 + 61001) = 0;
        check("midnight", !strcmp(b, "00:01:01.001"));
        *num(b, 0, 1) = 0;
        check("0", !strcmp(b, "0"));
        *num(b, -1, 1) = 0;
        check("-1", !strcmp(b, "-1"));
        *num(b, 1234567890123LL, 1) = 0;
        check("a long number", !strcmp(b, "1234567890123"));
    }
    unlink(LOADTEST_LOG);
    rmdir("test-load-logs");
}

int main(void)
{
    g_seen = (struct seen*)mmap(0, sizeof(*g_seen), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (g_seen == (struct seen*)MAP_FAILED)
        return 1;
    car(kP, kOff);
    usage();
    one_second();
    ends();
    the_car();
    two();
    without_locks();
    always_whole();
    the_log();
    unlink(LOADTEST_GEAR);
    unlink(LOADTEST_PDC);
    unlink(LOADTEST_STATUS);
    unlink(LOADTEST_LOCK);
    unlink("test-load-out");
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
