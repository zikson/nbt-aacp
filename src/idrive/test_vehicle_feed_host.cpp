// Host test of vehicle_feed.hpp, the plugin's speed / gear / GPS-time file for CarPlay, and of in_place.h, which writes
// it and nbt-aa-gps.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//   g++ -Wall -Wextra -pthread -Isrc/idrive src/idrive/test_vehicle_feed_host.cpp -o /tmp/tvf && /tmp/tvf
#include "vehicle_feed.hpp"
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// the car's RAM disk serves one message at a time, so a reader comes between two of the writer's calls, never into one;
// Linux's reads take no lock, hence this one
static pthread_mutex_t g_disk = PTHREAD_MUTEX_INITIALIZER;
static ssize_t disk_pwrite(int fd, const void* b, size_t n, off_t at) {
    pthread_mutex_lock(&g_disk);
    const ssize_t r = pwrite(fd, b, n, at);
    pthread_mutex_unlock(&g_disk);
    return r;
}
static ssize_t disk_write(int fd, const void* b, size_t n) {
    pthread_mutex_lock(&g_disk);
    const ssize_t r = write(fd, b, n);
    pthread_mutex_unlock(&g_disk);
    return r;
}
static ssize_t disk_read(int fd, void* b, size_t n) {
    pthread_mutex_lock(&g_disk);
    const ssize_t r = pread(fd, b, n, 0);
    pthread_mutex_unlock(&g_disk);
    return r;
}
#define pwrite disk_pwrite
#define write disk_write
#include "in_place.h"
#undef pwrite
#undef write

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

static char g_dir[64], g_gps[80], g_vehicle[80];

static bool put(const char* path, const char* text) {
    char b[800];
    snprintf(b, sizeof(b), "%s", text);
    return in_place(path, b, strlen(b), sizeof(b));
}
static const char* get(const char* path) {   // "" = no file
    static char b[1000];
    const int fd = open(path, O_RDONLY);
    const ssize_t n = fd >= 0 ? disk_read(fd, b, sizeof(b) - 1) : 0;
    if (fd >= 0) close(fd);
    b[n > 0 ? n : 0] = 0;
    return b;
}
static int entries() {
    int n = 0;
    DIR* d = opendir(g_dir);
    while (d && readdir(d)) ++n;
    if (d) closedir(d);
    return n;
}

// the round's texts, of changing length; a reader can tell from each alone whether it is whole
static long gps_number(unsigned i) { return (long)(i * 2654435761u % 1000000000u) >> i % 29; }
static double kmh_at(long long ms) { return (double)(ms * 7919 % 401); }
static size_t gps_text(unsigned i, char* b, size_t size) {
    const long v = gps_number(i);
    return (size_t)snprintf(b, size, "%ld %ld %ld %ld 1 %ld 1\n", v, v, v, v, v);
}
static bool gps_whole(const char* b) {
    long v[7];
    int end = 0;
    return sscanf(b, "%ld %ld %ld %ld %ld %ld %ld%n", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &end) == 7 &&
           v[0] == v[1] && v[0] == v[2] && v[0] == v[3] && v[0] == v[5] && v[4] == 1 && v[6] == 1 && b[end] == '\n' &&
           strspn(b + end, "\n") == strlen(b + end);
}
static bool vehicle_whole(const char* b) {
    long long at, last = 0;
    long mm;
    char g;
    int speeds = 0, others = 0;
    for (const char* e; *b; b = e + 1) {
        if ((e = strchr(b, '\n')) == 0) return false;   // cut
        if (e == b) return strspn(b, "\n") == strlen(b) && speeds && speeds <= vfeed::kSpeeds && others == 2;
        if (*b == 's') {   // one after the other, each with the speed of its time
            if (sscanf(b, "s %lld %ld\n", &at, &mm) != 2 || (last && at != last + 1) ||
                mm != (long)(kmh_at(at) / 0.0036 + 0.5)) return false;
            last = at;
            ++speeds;
        } else if (speeds || (sscanf(b, "p %lld\n", &at) != 1 && sscanf(b, "g %lld %c\n", &at, &g) != 2)) return false;
        else ++others;
    }
    return speeds && speeds <= vfeed::kSpeeds && others == 2;
}

static volatile bool g_done;
static unsigned g_reads, g_torn, g_torn_kept;
static char g_kept[1000];   // what a reader that keeps the file open has last
static void* reader(void*) {
    const int kept = open(g_gps, O_RDONLY);
    for (bool last = false; !last; ++g_reads) {
        last = g_done;
        if (!gps_whole(get(g_gps)) || !vehicle_whole(get(g_vehicle))) ++g_torn;
        const ssize_t n = disk_read(kept, g_kept, sizeof(g_kept) - 1);
        g_kept[n > 0 ? n : 0] = 0;
        if (!gps_whole(g_kept)) ++g_torn_kept;
    }
    close(kept);
    return 0;
}

static void drive_step(vfeed::Feed& f, unsigned i) {   // as onGps and onGear
    char b[800];
    in_place(g_gps, b, gps_text(i, b, sizeof(b)), sizeof(b));
    vfeed::gps(f, 1000 + i);
    vfeed::gear(f, (int)(i / 50 % 4) + 1, 1000 + i);
    vfeed::speed(f, kmh_at(1000 + i), 1000 + i);
    in_place(g_vehicle, b, vfeed::text(f, b, sizeof(b)), sizeof(b));
}
static bool newer(const struct stat& a, const struct stat& b) {
    return a.st_mtim.tv_sec != b.st_mtim.tv_sec || a.st_mtim.tv_nsec != b.st_mtim.tv_nsec;
}

static void in_place_checks() {
    snprintf(g_dir, sizeof(g_dir), "/tmp/tvf.XXXXXX");
    if (!mkdtemp(g_dir)) { check("a folder in /tmp", false); return; }
    snprintf(g_gps, sizeof(g_gps), "%s/nbt-aa-gps", g_dir);
    snprintf(g_vehicle, sizeof(g_vehicle), "%s/nbt-aa-vehicle", g_dir);
    check("the first text: whole, nothing added, no other file left",
          put(g_gps, "10 20 30\n") && !strcmp(get(g_gps), "10 20 30\n") && entries() == 3);
    check("a longer one", put(g_gps, "1000 2000 3000\n") && !strcmp(get(g_gps), "1000 2000 3000\n"));
    check("a shorter one: empty lines, nothing old",
          put(g_gps, "1 2 3\n") && !strcmp(get(g_gps), "1 2 3\n\n\n\n\n\n\n\n\n\n"));
    // the plugin loaded again: it knows nothing of the file, whose text is longer than its first one
    int fd = open(g_vehicle, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    check("(that file)", disk_write(fd, "p 5\ng 6 D\ns 7 111111\n", 21) == 21);
    close(fd);
    check("a file from before: nothing old behind the first text",
          put(g_vehicle, "g 9 R\n") && !strncmp(get(g_vehicle), "g 9 R\n", 6) &&
              strspn(get(g_vehicle) + 6, "\n") == 15 && strlen(get(g_vehicle)) == 21);
    unlink(g_vehicle);
    check("removed by somebody: there again with the next text",
          put(g_vehicle, "g 9 R\n") && !strcmp(get(g_vehicle), "g 9 R\n"));
    char tight[8] = "abc\n\0xx";
    check("no room for more empty lines: never over",
          in_place(g_gps, tight, 4, 5) && !strncmp(get(g_gps), "abc\n\n", 5) && !memcmp(tight + 5, "xx", 3));
    check("no such folder: not written", !put("/tmp/tvf-no-such-folder/x", "1\n"));

    // a drive: 30000 changes of both files, a reader all the time
    vfeed::Feed f;
    memset(&f, 0, sizeof(f));
    unlink(g_gps);
    unlink(g_vehicle);
    drive_step(f, 0);
    struct stat was, is, before, after;
    stat(g_dir, &was);
    stat(g_gps, &before);
    usleep(20000);
    pthread_t t;
    pthread_create(&t, 0, reader, 0);
    for (unsigned i = 1; i < 30000; ++i) drive_step(f, i);
    g_done = true;
    pthread_join(t, 0);
    stat(g_dir, &is);
    stat(g_gps, &after);
    check("no new time stamp of the folder, no file more", !newer(is, was) && entries() == 4);
    check("the file's own time goes on", newer(after, before));
    check("the reader had its turn often", g_reads > 1000);
    check("the reader saw whole texts only", g_torn == 0);
    check("one that keeps the file open too, up to the last text", g_torn_kept == 0 && !strcmp(g_kept, get(g_gps)));
    unlink(g_gps);
    unlink(g_vehicle);
    rmdir(g_dir);
}

int main() {
    vfeed::Feed f;
    memset(&f, 0, sizeof(f));
    char b[800];
    check("nothing known: empty", vfeed::text(f, b, sizeof(b)) == 0 && !b[0]);
    vfeed::speed(f, 36.0, 1000);
    vfeed::gear(f, 5, 1200);
    vfeed::gps(f, 1300);
    vfeed::text(f, b, sizeof(b));
    check("one of each", !strcmp(b, "p 1300\ng 1200 D\ns 1000 10000\n"));
    check("not a speed", !vfeed::speed(f, -1, 1400) && !vfeed::speed(f, 401, 1400) && !vfeed::speed(f, 0.0 / 0.0, 1400));
    vfeed::speed(f, 37.0, 1000);
    vfeed::text(f, b, sizeof(b));
    check("two in one ms stay apart", strstr(b, "s 1001 10278\n") != 0);
    for (int i = 0; i < 40; ++i) vfeed::speed(f, 400, 4000000000LL + i * 10);
    const size_t n = vfeed::text(f, b, sizeof(b));
    int lines = 0;
    for (const char* p = b; (p = strstr(p, "s ")) != 0; ++p) ++lines;
    check("the last 16 only, whole, the oldest first", lines == 16 && n == strlen(b) && b[n - 1] == '\n' &&
                                                           strstr(b, "s 4000000240 111111\n") && strstr(b, "s 4000000390 111111\n"));
    check("gears", vfeed::gearLetter(1) == 'N' && vfeed::gearLetter(2) == 'R' && vfeed::gearLetter(3) == 'P' &&
                       vfeed::gearLetter(5) == 'D' && vfeed::gearLetter(9) == 'D' && vfeed::gearLetter(4) == '?' && vfeed::gearLetter(14) == 'D' && vfeed::gearLetter(15) == '?' &&
                       vfeed::gearLetter(-1) == '?');
    char tiny[12];
    check("no room: cut, never over", vfeed::text(f, tiny, sizeof(tiny)) < sizeof(tiny));
    in_place_checks();
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
