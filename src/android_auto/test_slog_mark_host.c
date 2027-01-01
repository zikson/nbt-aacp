/* slog_mark.h host test: a text looked for in a log that grows, read in any pieces.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 *   gcc -std=gnu99 -Wall -Wextra src/android_auto/test_slog_mark_host.c -o test_slog_mark && ./test_slog_mark
 *
 * /dev/slog is a FIFO here: what is written comes once, a read with nothing new says EAGAIN, and one that does not ask for
 * whole words is refused, as by QNX (all three seen in the emulator, 2026-12-31 and 2027-01-01).
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#include <errno.h>
#include <unistd.h>

static int g_odd;
static ssize_t words_read(int fd, void* b, size_t n)
{
    if (n % 4) {
        ++g_odd;
        errno = EINVAL;
        return -1;
    }
    return read(fd, b, n);
}
#define read words_read
#include "slog_mark.h"
#undef read

static const char MARK[] = "MARKER HMIReady";
static int g_bad;

static void check(int ok, const char* what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    g_bad += !ok;
}

/* an event as the log has it: three words in front (with zeros in them), then the text, padded */
static size_t event(char* out, const char* text)
{
    const size_t n = (strlen(text) + 4) / 4 * 4;
    const unsigned head[3] = {(unsigned)(n / 4) << 16 | 8 | 5, 37, 14};
    memset(out, 0, 12 + n);
    memcpy(out, head, 12);
    memcpy(out + 12, text, strlen(text));
    return 12 + n;
}

static void put(int fd, const char* b, size_t n)
{
    if (write(fd, b, n) != (ssize_t)n) {
        puts("FAIL write");
        exit(1);
    }
}

int main(void)
{
    static struct slog_mark s;
    static char big[60000];
    char path[64], b[256];
    size_t n, cut, i;
    int fd, missed = 0, early = 0;
    signal(SIGPIPE, SIG_IGN);
    snprintf(path, sizeof(path), "/tmp/nbt-slog-mark.%d", (int)getpid());
    check(slog_mark_open(&s, path) == -1 && slog_mark_seen(&s, MARK) == -1, "no such log");
    mkfifo(path, 0600);
    check(slog_mark_open(&s, path) == 0, "opened");
    fd = open(path, O_WRONLY);
    check(slog_mark_seen(&s, MARK) == 0, "empty: not yet");
    n = event(b, "MARKER HMIRead");
    put(fd, b, n);
    n = event(b, "y MARKER HMIPrepared");
    put(fd, b, n);
    check(slog_mark_seen(&s, MARK) == 0 && slog_mark_seen(&s, MARK) == 0, "others: not yet");
    for (i = 0; i + 200 < sizeof(big); i += n)
        n = event(big + i, "[wal] delta_t[ms] = 1016, #frames = 0, #render = 30, MMMMARKER HMI");
    put(fd, big, i);
    n = event(b, "LifecycleManager: MARKER HMIReady reached");
    put(fd, b, n);
    check(slog_mark_seen(&s, MARK) == 1, "60 KB at once, the text at its end: seen");
    for (cut = 1; cut < n; ++cut) {   /* the event in two pieces, cut anywhere */
        slog_mark_close(&s);
        close(fd);
        slog_mark_open(&s, path);
        fd = open(path, O_WRONLY);
        put(fd, big, 400);
        put(fd, b, cut);
        early += slog_mark_seen(&s, MARK) && cut < 12 + 18 + sizeof(MARK) - 1;
        put(fd, b + cut, n - cut);
        missed += cut < 12 + 18 + sizeof(MARK) - 1 && slog_mark_seen(&s, MARK) != 1;
    }
    check(!missed && !early, "cut in two anywhere: seen once it is whole");
    for (i = 0; i < 40; ++i) {   /* byte by byte */
        put(fd, "MARKER HMIReadMARKER HMIReady" + (i < 29 ? i : 28), 1);
        if (slog_mark_seen(&s, MARK) == 1)
            break;
    }
    check(i == 28, "byte by byte: at its last one");
    check(!g_odd, "every read asks for whole words");
    slog_mark_close(&s);
    check(slog_mark_seen(&s, MARK) == -1, "closed");
    close(fd);
    unlink(path);
    slog_mark_open(&s, "/tmp");
    check(slog_mark_seen(&s, MARK) == -1, "a read that fails");
    puts(g_bad ? "FAILED" : "ALL PASSED");
    return g_bad != 0;
}
