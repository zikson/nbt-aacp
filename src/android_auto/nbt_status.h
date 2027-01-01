/* nbt_status.h - what our programs are doing right now, in one short line each, for Developer Options > Status
 * (src/idrive/status_page.hpp).
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * NBT_STATUS_DIR/<name>       "<pid> <uptime s of the last change> <text>", English, up to 63 characters. Written only when
 *                             the text changed (a temporary file, then renamed), removed at a clean end. A program that was
 *                             killed leaves its line: its pid is gone then, so nobody shows it (nbt_status_alive).
 *                             phone (oneplus_native, nbt_carplay), tls (aa_cryptor_mbedtls.cpp), wifi (nbt_wifi),
 *                             picture (nbt_decoder), sound (aa_media_out.cpp, cp_audio.c)
 * NBT_STATUS_DIR/<name>.num   "pid=<pid> at=<uptime ms> <key>=<number> ...": numbers a program logs anyway, written as it logs
 *                             them and only while nbt_perf measures (NBT_STATUS_MEASURING is there; perf/nbt_perf.c)
 * NBT_STATUS_FIRST            uptime in s of the first picture since the head unit's start
 *
 * Never in any of them: a network's or a phone's name, a passphrase, an address, a serial number, a title, a street, a place.
 * Nothing here can disturb the program: without the folder it is made, and what cannot be written is left out. C and C++. */
#ifndef NBT_STATUS_H
#define NBT_STATUS_H

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef NBT_STATUS_DIR   /* the host tests have their own */
#define NBT_STATUS_DIR "/fs/ram3/nbt-aa-status"
#endif
#define NBT_STATUS_MEASURING NBT_STATUS_DIR "/measuring"
#define NBT_STATUS_FIRST NBT_STATUS_DIR "/first-picture"

enum { NBT_STATUS_TEXT = 64 };

/* a line's owner: one per line and program, used by one thread at a time. text: what the file says, "" none */
struct nbt_status {
    const char* name;
    char text[NBT_STATUS_TEXT];
};

static inline long long nbt_status_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* 1: the file has the text; errno stays as it was */
static inline int nbt_status_put(const char* file, const char* text)
{
    const int kept = errno;
    const size_t n = strlen(text);
    char path[128], tmp[136];
    int fd, ok = 0;
    snprintf(path, sizeof(path), "%s/%s", NBT_STATUS_DIR, file);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 && errno == ENOENT) {
        mkdir(NBT_STATUS_DIR, 0755);
        fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    }
    if (fd >= 0) {
        ok = write(fd, text, n) == (ssize_t)n;
        if (close(fd))
            ok = 0;
        if (!ok || rename(tmp, path)) {
            ok = 0;
            unlink(tmp);
        }
    }
    errno = kept;
    return ok;
}

static inline void nbt_status_remove(const char* file)
{
    const int kept = errno;
    char path[128];
    snprintf(path, sizeof(path), "%s/%s", NBT_STATUS_DIR, file);
    unlink(path);
    errno = kept;
}

static inline void nbt_status_set(struct nbt_status* s, const char* format, ...) __attribute__((format(printf, 2, 3)));
static inline void nbt_status_set(struct nbt_status* s, const char* format, ...)
{
    char text[NBT_STATUS_TEXT], line[NBT_STATUS_TEXT + 48];
    va_list ap;
    char* c;
    va_start(ap, format);
    vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    text[sizeof(text) - 1] = 0;
    for (c = text; *c; ++c)
        if (*c < ' ' || *c > '~')
            *c = '?';
    if (!text[0] || !strcmp(text, s->text))
        return;
    snprintf(line, sizeof(line), "%ld %lld %s\n", (long)getpid(), nbt_status_ms() / 1000, text);
    if (nbt_status_put(s->name, line))
        strcpy(s->text, text);
}

static inline void nbt_status_clear(struct nbt_status* s)
{
    if (s->text[0])
        nbt_status_remove(s->name);
    s->text[0] = 0;
}

/* name.num; format: "key=%d key=%.1f" */
static inline void nbt_status_num(const char* name, const char* format, ...) __attribute__((format(printf, 2, 3)));
static inline void nbt_status_num(const char* name, const char* format, ...)
{
    const int kept = errno;
    const int measuring = access(NBT_STATUS_MEASURING, F_OK) == 0;
    char line[200], file[40];
    int n;
    va_list ap;
    errno = kept;
    if (!measuring)
        return;
    n = snprintf(line, sizeof(line), "pid=%ld at=%lld ", (long)getpid(), nbt_status_ms());
    va_start(ap, format);
    vsnprintf(line + n, sizeof(line) - 1 - (size_t)n, format, ap);
    va_end(ap);
    strcat(line, "\n");
    snprintf(file, sizeof(file), "%s.num", name);
    nbt_status_put(file, line);
}

/* a session's first picture is here: the first of them since the start of the head unit stays */
static inline void nbt_status_first_picture(void)
{
    char text[24];
    if (access(NBT_STATUS_FIRST, F_OK) == 0)
        return;
    snprintf(text, sizeof(text), "%lld\n", nbt_status_ms() / 1000);
    nbt_status_put("first-picture", text);
}

/* a line as it was read (0 at its end) -> 1, pid, since and the text (NBT_STATUS_TEXT); 0: cut off, damaged, none */
static inline int nbt_status_parse(const char* line, long* pid, long long* since, char* text)
{
    long long v[2] = {0, 0};
    size_t n = 0;
    int i, digits;
    for (i = 0; i < 2; ++i) {
        for (digits = 0; *line >= '0' && *line <= '9'; ++line, ++digits)
            if (digits < 10)
                v[i] = v[i] * 10 + (*line - '0');
        if (!digits || digits > 10 || *line++ != ' ')
            return 0;
    }
    for (; *line >= ' ' && *line <= '~'; ++line) {
        if (n == NBT_STATUS_TEXT - 1)
            return 0;
        text[n++] = *line;
    }
    text[n] = 0;
    if (!n || line[0] != '\n' || line[1] || v[0] < 2 || v[0] > 0x7fffffff)
        return 0;
    *pid = (long)v[0];
    *since = v[1];
    return 1;
}

/* the program that wrote it is there (signal 0: nothing is sent, the system only says whether the process exists) */
static inline int nbt_status_alive(long pid)
{
    const int kept = errno;
    const int there = pid > 1 && (kill((pid_t)pid, 0) == 0 || errno == EPERM);
    errno = kept;
    return there;
}

#endif
