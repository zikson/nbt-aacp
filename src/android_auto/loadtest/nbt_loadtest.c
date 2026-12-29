/* nbt_loadtest: keeps the processor busy on purpose for 1 s or 5 s, to hear whether the sound stutters then. Started by
 * Developer Options > Cluster and car tests > "CPU load 1 s" and "CPU load 5 s" (docs/WORKFLOW.md); it ends by itself.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 *
 * One thread per hardware thread (THREADS at most) that only counts, at PRIORITY. Every EVERY_MS they all sleep BREATH_MS, so
 * that what runs below that priority is never without the processor for the whole time: BMW's watchdog restarts the head unit
 * when one of its programs gets none for too long.
 * Three ends that do not need each other: the threads' own clock, alarm() 1 s after it, and a limit of processor time
 * (RLIMIT_CPU). It runs only in P with the parking assistant off: the main thread reads both (the plugin's files) at the start
 * and every LOOK_MS, and another gear, the assistant on, or one of them not known ends the load at once, or none starts.
 * It keeps to itself, opens no device and writes three files: LOADTEST_STATUS for the menu, one line, LOADTEST_LOG with the
 * start and the end by the wall clock and in uptime ms, to lay beside the session's log, and the lock.
 *
 * usage: nbt_loadtest 1|5        exit status 0: ran its whole time, 1: not, 2: usage
 * Host test: test_loadtest_host.c.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(__QNXNTO__)
#include <sys/syspage.h>
#endif

#ifndef LOADTEST_STATUS
#define LOADTEST_STATUS "/fs/ram3/nbt-aa-loadtest"
#define LOADTEST_LOCK "/fs/ram3/nbt-aa-loadtest.lock"
#define LOADTEST_LOG "/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/load-test.log"
#define LOADTEST_GEAR "/fs/ram3/nbt-aa-gear"
#define LOADTEST_PDC "/fs/ram3/nbt-aa-pdc"
#define LOADTEST_MS(s) ((s) * 1000)
#endif
#define LOG_LIMIT (64 * 1024)
/* the same as iDrive's threads and the session's, which so have to share with it, as in a real peak; below the sound writers'
 * 21. Never above 10: one drawing thread at 10 with 57 % load has kept the reversing camera from coming up and ended in a
 * restart, so already this priority needs the short time, the breaths and the look at the gear */
#define PRIORITY 10
#define EVERY_MS 250
#define BREATH_MS 10
#define LOOK_MS 50
#define COUNT 50000               /* between two looks at the clock: well below 1 ms */
#define LONGEST_S 5
#define GEAR_PARK 3               /* driving.gear: 1 N, 2 R, 3 P, 5 to 14 D (aa_car.h); anything else is not known */
#define PDC_OFF 2                 /* sensors.PDCStatus: 1 on, 2 off; the plugin's 100: the side cameras */

enum { THREADS = 2 };
static struct load {
    pthread_t id;
    long long cpu;                /* processor time it got, us; -1 not known */
    volatile unsigned n;
} g_load[THREADS];
static volatile sig_atomic_t g_stop, g_bad;
static long long g_start, g_end, g_day_ms;   /* uptime ms, uptime ms, the local time of day at g_start in ms */
static char g_day[16];            /* the date then */
static int g_want, g_ran, g_busy, g_gear0, g_pdc0, g_gear, g_pdc, g_no_limit;

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* the calling thread's processor time, -1 not known */
static long long cpu_us(void)
{
    struct timespec t;
    return clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) ? -1 : t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static void rest(long long ms)
{
    struct timespec t;
    t.tv_sec = (time_t)(ms / 1000);
    t.tv_nsec = (long)(ms % 1000) * 1000000;
    nanosleep(&t, 0);
}

static int hardware_threads(void)
{
#if defined(__QNXNTO__)
    const long n = _syspage_ptr->num_cpu;
#else
    const long n = sysconf(_SC_NPROCESSORS_ONLN);
#endif
    return n < 1 ? 1 : n > THREADS ? THREADS : (int)n;
}

/* ---- the lines: also written from a signal handler, so nothing of stdio in here ------------------------------------ */

static char* add(char* p, const char* s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

static char* num(char* p, long long v, int digits)
{
    char b[20];
    int n = 0;
    if (v < 0) {
        *p++ = '-';
        v = -v;
    }
    do
        b[n++] = (char)('0' + v % 10);
    while ((v /= 10) || n < digits);
    while (n)
        *p++ = b[--n];
    return p;
}

/* 12:34:56.789 */
static char* clock_text(char* p, long long ms)
{
    ms %= 86400000;
    p = num(p, ms / 3600000, 2);
    p = num(add(p, ":"), ms / 60000 % 60, 2);
    p = num(add(p, ":"), ms / 1000 % 60, 2);
    return num(add(p, "."), ms % 1000, 3);
}

/* the menu's line */
static void status(const char* state, long long now, long long took)
{
    char s[200], *p = s;
    int fd, ok;
    p = num(add(p, "load at="), now / 1000, 1);
    p = num(add(p, " want="), g_want, 1);
    p = num(add(p, " took="), took, 1);
    p = num(add(p, " threads="), g_ran, 1);
    p = num(add(p, " busy="), g_busy, 1);
    p = add(add(add(p, " state="), state), "\n");
    fd = open(LOADTEST_STATUS ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return;
    ok = write(fd, s, (size_t)(p - s)) == p - s;
    ok = close(fd) == 0 && ok;
    if (!ok || rename(LOADTEST_STATUS ".new", LOADTEST_STATUS))
        unlink(LOADTEST_STATUS ".new");
}

/* the end: the menu's line, and one to stdout and to the log, if its folder is there and it is not full */
static void finish(const char* state, int sig)
{
    const long long now = now_ms(), took = now - g_start;
    char s[400], *p = s;
    int fd;
    status(state, now, took);
    p = clock_text(add(p, g_day), g_day_ms);
    p = clock_text(add(p, " to "), g_day_ms + took);
    p = num(add(p, " CPU load "), g_want, 1);
    p = add(add(p, " s: "), state);
    if (sig)
        p = num(add(p, " by signal "), sig, 1);
    p = num(add(p, ", "), took, 1);
    p = num(add(p, " ms, uptime "), g_start, 1);
    p = num(add(p, " to "), now, 1);
    p = num(add(p, " ms, "), g_ran, 1);
    p = num(add(p, " threads at priority "), PRIORITY, 1);
    p = num(add(p, ", busy "), g_busy, 1);
    p = num(add(p, " %, gear "), g_gear0, 1);
    p = num(add(p, " to "), g_gear, 1);
    p = num(add(p, ", parking assistant "), g_pdc0, 1);
    p = num(add(p, " to "), g_pdc, 1);
    p = add(p, g_no_limit ? ", no limit of processor time\n" : "\n");
    if (write(1, s, (size_t)(p - s)) < 0) {
    }
    fd = open(LOADTEST_LOG, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0)
        return;
    if (lseek(fd, 0, SEEK_END) < LOG_LIMIT && write(fd, s, (size_t)(p - s)) < 0) {
    }
    close(fd);
}

/* the alarm, the limit of processor time, a crash, or somebody else's end: the menu is told, no core file */
static void ended(int sig)
{
    finish("failed", sig);
    _exit(128 + sig);
}

/* ---- the car ------------------------------------------------------------------------------------------------------- */

/* the first number in the file ('{"gear":3}'), -1 if none */
static int car_value(const char* path)
{
    char text[64];
    const char* d = text;
    ssize_t n;
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    n = read(fd, text, sizeof(text) - 1);
    close(fd);
    text[n > 0 ? n : 0] = 0;
    while (*d && (*d < '0' || *d > '9'))
        ++d;
    return *d ? atoi(d) : -1;
}

/* whether the load may run: in P, the parking assistant off; not known (-1) is neither */
static int allowed(void)
{
    g_gear = car_value(LOADTEST_GEAR);
    g_pdc = car_value(LOADTEST_PDC);
    return g_gear == GEAR_PARK && g_pdc == PDC_OFF;
}

/* ---- the load ------------------------------------------------------------------------------------------------------ */

/* PRIORITY for the calling thread, whatever it was started with */
static int settle(void)
{
    struct sched_param p;
    memset(&p, 0, sizeof(p));
    p.sched_priority = PRIORITY;
    return pthread_setschedparam(pthread_self(), SCHED_RR, &p) == 0;
}

static void* load(void* arg)
{
    struct load* l = (struct load*)arg;
    const long long from = cpu_us();
    long long breath = g_start + EVERY_MS - BREATH_MS, now;   /* from one start: all sleep at the same time */
    int i;
    if (!settle())
        g_bad = g_stop = 1;
    while (!g_stop && (now = now_ms()) < g_end) {
        if (now >= breath) {
            rest(BREATH_MS);
            now = now_ms();
            while (breath <= now)
                breath += EVERY_MS;
            continue;
        }
        for (i = 0; i < COUNT; ++i)
            ++l->n;
    }
    l->cpu = from < 0 ? -1 : cpu_us() - from;
    return 0;
}

static const char* run(void)
{
    const int threads = hardware_threads();
    const char* state = "done";
    long long cpu = 0, left;
    int i;
    for (; g_ran < threads; ++g_ran)
        if (pthread_create(&g_load[g_ran].id, 0, load, &g_load[g_ran])) {
            g_bad = g_stop = 1;
            break;
        }
    while (!g_stop && (left = g_end - now_ms()) > 0) {
        rest(left < LOOK_MS ? left : LOOK_MS);
        if (!allowed()) {
            g_stop = 1;
            state = "stopped";
        }
    }
    for (i = 0; i < g_ran; ++i) {
        pthread_join(g_load[i].id, 0);
        cpu += g_load[i].cpu > 0 ? g_load[i].cpu : 0;
    }
    left = (now_ms() - g_start) * g_ran * 10;   /* a hundredth of the time they could have had, us */
    g_busy = left <= 0 ? 0 : cpu > left * 100 ? 100 : (int)(cpu / left);
    return g_bad ? "failed" : state;
}

/* ---- the program --------------------------------------------------------------------------------------------------- */

/* 0: another one is running. The file's lock goes with its process, also after a crash */
static int only_one(void)
{
    struct flock l;
    char text[48] = "", *p = text;
    int n, other = 0;
    long long at = 0;
    const int fd = open(LOADTEST_LOCK, O_RDWR | O_CREAT, 0600);   /* open until the end: closing it would unlock */
    if (fd < 0)
        return 1;
    memset(&l, 0, sizeof(l));
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    if (fcntl(fd, F_SETLK, &l) == 0)
        return 1;
    if (errno == EAGAIN || errno == EACCES)
        return 0;
    /* a file system without locks: the process named in the file, while its time can still be running */
    n = (int)read(fd, text, sizeof(text) - 1);
    text[n > 0 ? n : 0] = 0;
    if (sscanf(text, "%d %lld", &other, &at) == 2 && other > 0 && other != (int)getpid() && at <= now_ms() / 1000 &&
        now_ms() / 1000 - at <= LONGEST_S + 2 && (kill(other, 0) == 0 || errno == EPERM))
        return 0;
    p = num(add(num(p, getpid(), 1), " "), now_ms() / 1000, 1);
    p = add(p, "\n");
    if (lseek(fd, 0, SEEK_SET) || ftruncate(fd, 0) || write(fd, text, (size_t)(p - text)) != p - text)
        printf("%s: not written: %s\n", LOADTEST_LOCK, strerror(errno));
    return 1;
}

/* the third end: more processor time than the threads can use until the alarm */
static void limit(void)
{
    struct rlimit r;
    r.rlim_cur = (rlim_t)(hardware_threads() * (g_want + 1) + 1);
    r.rlim_max = r.rlim_cur + 1;
    g_no_limit = setrlimit(RLIMIT_CPU, &r) != 0;
}

static void begin(void)
{
    struct timespec t;
    struct tm day;
    time_t s;
    g_start = now_ms();
    g_end = g_start + LOADTEST_MS(g_want);
    clock_gettime(CLOCK_REALTIME, &t);
    s = t.tv_sec;
    if (!localtime_r(&s, &day))
        memset(&day, 0, sizeof(day));
    strftime(g_day, sizeof(g_day), "%Y-%m-%d ", &day);
    g_day_ms = (day.tm_hour * 3600LL + day.tm_min * 60 + day.tm_sec) * 1000 + t.tv_nsec / 1000000;
}

int main(int argc, char** argv)
{
    static const int kEnds[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGALRM, SIGXCPU, SIGTERM, SIGHUP, SIGINT};
    struct rlimit none;
    const char* state = "stopped";
    unsigned i;
    int may;
    memset(&none, 0, sizeof(none));
    setrlimit(RLIMIT_CORE, &none);   /* first of all: a core file can restart the head unit */
    if (argc != 2 || (strcmp(argv[1], "1") && strcmp(argv[1], "5"))) {
        printf("usage: nbt_loadtest 1|5\n");
        return 2;
    }
    g_want = argv[1][0] - '0';
    if (!only_one()) {
        printf("one is running already\n");
        return 1;
    }
    begin();
    for (i = 0; i < sizeof(kEnds) / sizeof(kEnds[0]); ++i)
        signal(kEnds[i], ended);
    limit();
    alarm((unsigned)g_want + 1);
    may = allowed();
    g_gear0 = g_gear;
    g_pdc0 = g_pdc;
    if (!settle()) {
        state = "failed";
    } else if (may) {
        status("running", now_ms(), 0);
        state = run();
    }
    alarm(0);
    finish(state, 0);
    return strcmp(state, "done") != 0;
}
