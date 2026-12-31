/* nbt_perf - "Measure performance" (Developer Options > Status > Performance): how much of the CPU our programs, BMW's map
 * and iDrive take while the phone's picture is on the screen, and while it is not.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Runs only while the package has the file FLAG (the box): started by the plugin as the box is ticked, by the web interface
 * likewise and by boot.sh; it ends by itself within two seconds once the file is gone. One at a time (LOCK).
 *
 * It only reads. The CPU times come from the process manager (/proc/<pid>/as opened O_RDONLY, DCMD_PROC_INFO and
 * DCMD_PROC_TIDSTATUS, as the web interface's System page does): no control command, no signal, nothing of a program's memory.
 * It writes only its own files in RAM and its log.
 *
 *   every 1 s    the box and /fs/ram3/nbt-aa-hidden
 *   every 5 s    the CPU times, the other programs' numbers (<name>.num, ../nbt_status.h), the page's file
 *   every 30 s   one or two lines in the log (perf_calc.h: what counts, the units; HEAD: the columns)
 *
 * PAGE     what iDrive's page shows (src/idrive/status_page.hpp)
 * the log  perf.log beside native_service's: in the package's logs with persistent logging, else in RAM; "Save diagnostic
 *          logs" takes it. 256 KB, then it becomes perf.log.1
 * NBT_STATUS_MEASURING is there while it runs: the other programs write their numbers only then. */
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
#ifdef __QNX__
#include <devctl.h>
#include <dirent.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <sys/syspage.h>
#endif
#include "../nbt_status.h"
#include "perf_calc.h"

#ifndef NBT_PERF_ROOT   /* the host test has its own */
#define NBT_PERF_ROOT ""
#endif
#define RAM NBT_PERF_ROOT "/fs/ram3/"
#define PACKAGE NBT_PERF_ROOT "/var/opt/hmi/data/rw/NbtAndroidAutoRT/"
#define FLAG PACKAGE "measure-perf"
#define LOCK RAM "nbt-aa-perf.lock"
#define PAGE "perf"   /* in NBT_STATUS_DIR */
#define HIDDEN RAM "nbt-aa-hidden"
#define STATE RAM "nbt-aa-state"
#define STEP RAM "nbt-aa-step"
#define DEBUG_INTERACTION PACKAGE "decoder.debuginteraction"
#define PRIORITY 8   /* below all that shows the picture and plays the sound (10 and up) */

static const char HEAD[] =
    "# nbt_perf 1, package %s, %s. A line sums up the last 30 s. up: s since the head unit started; case: picture = the "
    "phone's picture was on the screen, other = it was not, changed = neither counted; secs: s counted, a 5 s step in which "
    "the screen changed counts for neither. all, idle: %% of the whole CPU. Programs and thread: %% of ONE CPU thread, the CPU "
    "has two (together 200): ours = all of session (Android Auto or CarPlay), decoder, wifi, service, knob, cluster, perf (this "
    "program); map, nav, idrive = BMW's; thread = the session's busiest one, tid. pics: pictures shown per s; slow: ms the "
    "slowest took to decode; dry: how often the phone's sound ran empty; cut: sound frames dropped; gap: ms, the longest between "
    "two sound packages; lost: Wi-Fi frames that never came; dropped: frames not sent on; signal: dBm; these from the programs' "
    "own numbers every 10 or 30 s, of the ones that ended here. free: MB of memory. What is not known is left out\n";

static volatile sig_atomic_t g_stop;
static struct perf g_perf;

/* ---- what the system says (the host test has its own) ---- */

/* a process's start and the CPU time it has used, in ns, and its threads' (thread 0: not asked); 0: it is gone */
static int sys_program(int pid, unsigned long long* start, unsigned long long* ns, struct perf_thread* thread, int* threads);
static int sys_idle(int* cpus, unsigned long long* ns);   /* the idle threads' time together; 0: not known */
static void sys_look(void (*found)(int pid, const char* path));   /* every process: its pid and its program's path */
static long long sys_free(void);         /* bytes of memory */
static long long sys_ms(void);           /* since the start */
static void sys_sleep(long long until);  /* until sys_ms() says so; a signal ends it */
static void sys_settle(void);            /* the priority */

#ifdef __QNX__

static int open_as(int pid)
{
    char path[40];
    snprintf(path, sizeof(path), "/proc/%d/as", pid);
    return open(path, O_RDONLY);
}

static int sys_program(int pid, unsigned long long* start, unsigned long long* ns, struct perf_thread* thread, int* threads)
{
    procfs_info info;
    const int fd = open_as(pid);
    int ok, tid = 1;
    if (fd < 0)
        return 0;
    ok = devctl(fd, DCMD_PROC_INFO, &info, sizeof(info), 0) == EOK;
    if (ok) {
        *start = info.start_time;
        *ns = info.utime + info.stime;
    }
    while (ok && thread && *threads < PERF_THREADS) {   /* asked for a tid, it gives the next one there is */
        procfs_status status;
        memset(&status, 0, sizeof(status));
        status.tid = (pthread_t)tid;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &status, sizeof(status), 0) != EOK || (int)status.tid < tid)
            break;
        thread[*threads].tid = (int)status.tid;
        thread[(*threads)++].ns = status.sutime;
        tid = (int)status.tid + 1;
    }
    close(fd);
    return ok;
}

/* the idle threads' time: threads 1.. of procnto, one for each CPU thread */
static int sys_idle(int* cpus, unsigned long long* ns)
{
    static int fd = -1;   /* kept open: procnto stays */
    int t;
    *cpus = _syspage_ptr->num_cpu > 0 ? (int)_syspage_ptr->num_cpu : 1;
    *ns = 0;
    if (fd < 0 && (fd = open_as(1)) < 0)
        return 0;
    for (t = 1; t <= *cpus; ++t) {
        procfs_status status;
        memset(&status, 0, sizeof(status));
        status.tid = (pthread_t)t;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &status, sizeof(status), 0) != EOK || (int)status.tid != t)
            return 0;
        *ns += status.sutime;
    }
    return 1;
}

static void sys_look(void (*found)(int pid, const char* path))
{
    DIR* const d = opendir("/proc");
    struct dirent* e;
    while (d && (e = readdir(d)) != 0) {
        struct { procfs_debuginfo info; char room[512]; } map;
        const int pid = atoi(e->d_name);
        const int fd = pid > 1 ? open_as(pid) : -1;
        if (fd < 0)
            continue;
        memset(&map, 0, sizeof(map));
        if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &map, sizeof(map), 0) == EOK) {
            map.room[sizeof(map.room) - 1] = 0;
            found(pid, map.info.path);
        }
        close(fd);
    }
    if (d)
        closedir(d);
}

static long long sys_free(void)
{
    struct stat st;
    return stat("/proc", &st) == 0 ? (long long)st.st_size : 0;
}

static long long sys_ms(void) { return nbt_status_ms(); }

static void sys_sleep(long long until)
{
    struct timespec t;
    const long long ms = until - sys_ms();
    if (ms <= 0)
        return;
    t.tv_sec = (time_t)(ms / 1000);
    t.tv_nsec = (long)(ms % 1000) * 1000000;
    nanosleep(&t, 0);
}

static void sys_settle(void)
{
    struct sched_param p;
    int policy;
    if (pthread_getschedparam(pthread_self(), &policy, &p) == 0) {
        p.sched_priority = PRIORITY;
        pthread_setschedparam(pthread_self(), policy, &p);
    }
}
#endif

/* ---- the programs ---- */

static struct { int pid; unsigned long long start; } g_program[PERF_PROGRAMS];

/* sys_look: one of ours or of the ones to compare. Two of a name (a session's helper with --switch-aa): the later one */
static void found(int pid, const char* path)
{
    const int i = perf_which(path);
    unsigned long long start, ns;
    if (i < 0 || !sys_program(pid, &start, &ns, 0, 0) || (g_program[i].pid && g_program[i].start >= start))
        return;
    g_program[i].pid = pid;
    g_program[i].start = start;
}

/* all counters; 1: one of the processes is gone, or its pid is another one's now */
static int read_all(struct perf_reading* r)
{
    int i, gone = 0;
    memset(r, 0, sizeof(*r));
    r->ms = sys_ms();
    r->idle_ok = sys_idle(&r->cpus, &r->idle);
    for (i = 0; i < PERF_PROGRAMS; ++i) {
        unsigned long long start, ns;
        const int threads = i == PERF_SESSION;
        if (!g_program[i].pid)
            continue;
        if (!sys_program(g_program[i].pid, &start, &ns, threads ? r->thread : 0, threads ? &r->threads : 0) ||
            start != g_program[i].start) {
            g_program[i].pid = 0;
            gone = 1;
            if (threads)
                r->threads = 0;
            continue;
        }
        r->program[i].pid = g_program[i].pid;
        r->program[i].start = start;
        r->program[i].ns = ns;
    }
    return gone;
}

/* ---- files ---- */

/* a small file whole, "" without one */
static void read_file(const char* path, char* out, size_t size)
{
    const int fd = open(path, O_RDONLY);
    const ssize_t n = fd >= 0 ? read(fd, out, size - 1) : -1;
    if (fd >= 0)
        close(fd);
    out[n > 0 ? n : 0] = 0;
}

/* a session with its first picture, not kept hidden: with that the picture is on the screen while HIDDEN is not there
 * (nbt_decoder.c, window_policy_locked: the same files). state: native_service's, "" when it is older than 8 s */
static int session_shown(char* state, size_t size)
{
    char step[8];
    struct stat st;
    read_file(STATE, state, size);
    if (stat(STATE, &st) || time(0) - st.st_mtime > 8)   /* native_service touches it every 2 s */
        state[0] = 0;
    if (!strstr(state, "state=running"))
        return 0;
    read_file(STEP, step, sizeof(step));
    return !strncmp(step, "ready", 5) && access(DEBUG_INTERACTION, F_OK) != 0;
}

static void log_write(const char* version, const char* slot, const char* lines)
{
    char path[160], old[168];
    struct stat st;
    long long size;
    int fd;
    /* persistent logging (Developer Options > Logging, boot.sh) */
    snprintf(path, sizeof(path), "%s", access(RAM "nbt-aa-logging", F_OK) == 0 ? PACKAGE "logs/perf.log" : RAM "nbt-aa-native/perf.log");
    size = stat(path, &st) == 0 ? (long long)st.st_size : 0;
    if (perf_full(size, strlen(lines))) {
        snprintf(old, sizeof(old), "%s.1", path);
        rename(path, old);
        size = 0;
    }
    fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0)
        return;
    if (!size) {
        static char head[sizeof(HEAD) + 120];
        const int n = snprintf(head, sizeof(head), HEAD, version, slot);
        if (write(fd, head, n < (int)sizeof(head) ? (size_t)n : sizeof(head) - 1) < 0) {
        }
    }
    if (write(fd, lines, strlen(lines)) < 0) {   /* no room: these lines are lost */
    }
    close(fd);
}

/* 1: nobody else has the lock. It goes with its process, also after a crash */
static int lock_try(int fd)
{
    struct flock l;
    char pid[16];
    int n;
    memset(&l, 0, sizeof(l));
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    if (fcntl(fd, F_SETLK, &l) == 0)
        return 1;
    if (errno == EAGAIN || errno == EACCES)
        return 0;
    /* a file system without locks: the process named in the file (removed at a clean end) */
    n = lseek(fd, 0, SEEK_SET) == 0 ? (int)read(fd, pid, sizeof(pid) - 1) : 0;
    pid[n > 0 ? n : 0] = 0;
    if (atol(pid) != (long)getpid() && nbt_status_alive(atol(pid)))
        return 0;
    n = snprintf(pid, sizeof(pid), "%ld\n", (long)getpid());
    return lseek(fd, 0, SEEK_SET) == 0 && ftruncate(fd, 0) == 0 && write(fd, pid, (size_t)n) == n;
}

/* 1: this is the only one. Unticked and ticked again at once: the one before still ends */
static int only_one(void)
{
    const int fd = open(LOCK, O_RDWR | O_CREAT, 0600);   /* open until the end: closing it would unlock */
    int tries;
    for (tries = 0; fd >= 0 && tries < 8; ++tries) {
        if (lock_try(fd))
            return 1;
        sys_sleep(sys_ms() + 500);
    }
    return 0;
}

static void measure(const char* version, const char* slot)
{
    static struct perf_reading r;
    static char state[200], before[200];
    char lines[2 * PERF_LINE], path[128];
    long long next = sys_ms(), looked = -1;
    int i, ticks = 0, wrong = 0, shown = 0;
    perf_init(&g_perf, next);
    while (!g_stop && access(FLAG, F_OK) == 0) {
        const long long now = sys_ms();
        const int step = ticks++ % (PERF_STEP_MS / 1000) == 0;
        if (step) {
            shown = session_shown(state, sizeof(state));
            if (strcmp(state, before)) {   /* a phone came or went: other programs run */
                strcpy(before, state);
                wrong = 1;
            }
        }
        perf_seen(&g_perf, shown && access(HIDDEN, F_OK) != 0 ? PERF_PICTURE : PERF_OTHER, now);
        if (step) {
            const long long memory = sys_free();
            int missing = 0;
            for (i = 0; i < PERF_PROGRAMS; ++i)
                missing |= !g_program[i].pid;
            if (!g_program[PERF_SESSION].pid && strstr(state, "state=running"))
                wrong = 1;
            if (perf_look(looked, now, wrong, missing)) {
                memset(g_program, 0, sizeof(g_program));
                sys_look(found);
                looked = now;
                wrong = 0;
            }
            if (read_all(&r))
                wrong = 1;
            perf_step(&g_perf, &r);
            for (i = 0; i < PERF_SOURCES; ++i) {
                char text[200];
                snprintf(path, sizeof(path), "%s/%s.num", NBT_STATUS_DIR, PERF_SOURCE[i]);
                read_file(path, text, sizeof(text));
                perf_num(&g_perf, i, text);
            }
            perf_log(&g_perf, now, memory, lines);
            if (lines[0])
                log_write(version, slot, lines);
            perf_page(&g_perf, now, memory, lines);
            nbt_status_put(PAGE, lines);
        }
        next += 1000;
        if (next < sys_ms())   /* not at its turn for long: from now on, not in a hurry */
            next = sys_ms() + 1000;
        sys_sleep(next);
    }
}

static void stop(int s)
{
    (void)s;
    g_stop = 1;
}

int main(int argc, char** argv)
{
    const char* const slash = argc > 0 ? strrchr(argv[0], '/') : 0;
    char dir[160], path[176], version[64];
    const char* slot;
    struct rlimit none;
    int i;
    none.rlim_cur = none.rlim_max = 0;
    setrlimit(RLIMIT_CORE, &none);   /* first of all: a core file can restart the head unit */
    if (access(FLAG, F_OK) != 0)
        return 0;
    if (!only_one())
        return 0;
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    signal(SIGHUP, SIG_IGN);
    snprintf(dir, sizeof(dir), "%.*s", slash ? (int)(slash - argv[0]) : 1, slash ? argv[0] : ".");
    slot = strrchr(dir, '/') ? strrchr(dir, '/') + 1 : dir;
    snprintf(path, sizeof(path), "%s/version", dir);
    read_file(path, version, sizeof(version));
    version[strcspn(version, "\r\n")] = 0;
    sys_settle();
    nbt_status_put("measuring", "\n");
    measure(version[0] ? version : "unknown", slot);
    nbt_status_remove("measuring");
    nbt_status_remove(PAGE);
    for (i = 0; i < PERF_SOURCES; ++i) {
        snprintf(path, sizeof(path), "%s.num", PERF_SOURCE[i]);
        nbt_status_remove(path);
    }
    if (truncate(LOCK, 0)) {   /* no pid in it (lock_try); the file stays, another start may have it open already */
    }
    return 0;
}
