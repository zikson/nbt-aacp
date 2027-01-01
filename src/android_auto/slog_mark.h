/* A line of the head unit's system log, waited for without a program started for each look.
 *
 * `sloginfo | grep` starts three programs and formats the whole log every time, twice a second, just while BMW's own
 * programs start. Read from /dev/slog the log comes once, then only what is new: every event is three header words and its
 * text in one piece (sys/slog.h), so the text is looked for in the bytes as they are. Each open has a place of its own in
 * the log; nobody else's reading changes. A read must ask for whole words, or the log refuses it (EINVAL). Plain C, static inline. Host test: test_slog_mark_host.c.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef NBT_SLOG_MARK_H
#define NBT_SLOG_MARK_H

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define SLOG_MARK_MAX 64   /* the longest text looked for */

struct slog_mark {
    int fd;
    size_t kept;                /* bytes of the last read, in front of SLOG_MARK_MAX: the text may lie across two */
    char b[SLOG_MARK_MAX + 16384];
};

/* 0, -1 = no such log */
static inline int slog_mark_open(struct slog_mark* s, const char* path)
{
    s->kept = 0;
    s->fd = open(path, O_RDONLY | O_NONBLOCK);
    if (s->fd >= 0)
        fcntl(s->fd, F_SETFD, FD_CLOEXEC);
    return s->fd < 0 ? -1 : 0;
}

static inline void slog_mark_close(struct slog_mark* s)
{
    if (s->fd >= 0)
        close(s->fd);
    s->fd = -1;
}

/* everything new in the log: 1 = the text was in it, 0 = not yet, -1 = the log cannot be read */
static inline int slog_mark_seen(struct slog_mark* s, const char* text)
{
    const size_t len = strlen(text);
    int reads;
    if (s->fd < 0 || !len || len > SLOG_MARK_MAX)
        return -1;
    for (reads = 0; reads < 512; ++reads) {   /* 8 MB: more than any log here, but an end */
        const ssize_t r = read(s->fd, s->b + SLOG_MARK_MAX, sizeof(s->b) - SLOG_MARK_MAX);
        const char *p = s->b + SLOG_MARK_MAX - s->kept, *e;
        if (r == 0)
            return 0;
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return errno == EAGAIN || errno == EWOULDBLOCK ? 0 : -1;
        }
        e = s->b + SLOG_MARK_MAX + r;
        while ((size_t)(e - p) >= len && (p = (const char*)memchr(p, text[0], (size_t)(e - p) - len + 1)) != 0) {
            if (!memcmp(p, text, len))
                return 1;
            ++p;
        }
        s->kept += (size_t)r;
        if (s->kept > len - 1)
            s->kept = len - 1;
        memmove(s->b + SLOG_MARK_MAX - s->kept, e - s->kept, s->kept);
    }
    return 0;
}

#endif
