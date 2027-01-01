/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* Host test for nbt_window_repeat.h: the window is set again soon after each change, then every 10 s.
 *   gcc -Wall -Wextra -o test_window_repeat_host test_window_repeat_host.c && ./test_window_repeat_host
 *
 * The window policy runs about every 20 ms; the walk below does with the clock what window_policy_locked does.
 */
#include <stdio.h>
#include "nbt_window_repeat.h"

static int g_bad, g_n;
static void check(int ok, const char* what)
{
    ++g_n;
    if (!ok) {
        ++g_bad;
        printf("FAIL %s\n", what);
    }
}

enum { STEP = 20, MAX = 2000 };
static struct {
    long long now, changed_at, refresh_at;
    int shown;
    long long at[MAX];   /* the times it was set again, the changes themselves not counted */
    int n;
} g;

static void change(long long at, int shown)   /* shown, hidden, behind or in front, a new stream */
{
    g.now = g.changed_at = at;
    g.shown = shown;
    g.refresh_at = window_again(at, at, shown);
    g.n = 0;
}

static void walk(long long to)
{
    for (g.now += STEP; g.now <= to; g.now += STEP)
        if (g.now >= g.refresh_at) {
            if (g.n < MAX)
                g.at[g.n++] = g.now;
            g.refresh_at = window_again(g.now, g.changed_at, g.shown);
        }
    g.now -= STEP;
}

/* the k-th time was `after` ms after `from`, or up to one round of the policy later */
static int was(int k, long long from, long after)
{
    return k < g.n && g.at[k] >= from + after && g.at[k] < from + after + STEP;
}

/* The window server: a stream's first picture, `late` ms after the window was shown, makes the window anew with the
 * server's order. Returns how long the order was wrong; -1: still wrong 60 s later */
static long wrong_order(long late)
{
    int remade = 0, wrong = 0;
    long long now;
    change(500000, 1);
    for (now = g.now + STEP; now <= 560000; now += STEP) {
        if (!remade && now >= 500000 + late) {   /* g_win.new_stream and g_turn in the policy */
            remade = wrong = 1;
            g.changed_at = now;
            g.refresh_at = window_again(now, now, 1);
        }
        if (now >= g.refresh_at) {
            if (wrong)
                return (long)(now - 500000 - late);
            g.refresh_at = window_again(now, g.changed_at, 1);
        }
    }
    return -1;
}

int main(void)
{
    /* shown at 100 s, looked at for 10 minutes */
    change(100000, 1);
    walk(700000);
    check(was(0, 100000, 250) && was(1, 100000, 1000) && was(2, 100000, 2000), "shown: again after 0.25, 1 and 2 s");
    {
        int k, even = g.n > 3 && was(3, g.at[2], 10000);
        for (k = 4; k < g.n; ++k)
            even = even && g.at[k] - g.at[k - 1] == 10000;
        check(even, "then every 10 s");
    }
    check(g.n == 3 + 59, "10 minutes on the screen: 62 times (300 with every 2 s)");
    /* put behind iDrive's window 1.5 s later: from the start again */
    change(100000, 1);
    walk(101500);
    check(g.n == 2, "1.5 s after a change: twice so far");
    change(101500, 1);
    walk(104000);
    check(g.n == 3 && was(0, 101500, 250) && was(1, 101500, 1000) && was(2, 101500, 2000),
          "a change in between: the three times from there");
    check(window_again(130000, 100000, 1) == 140000 && window_again(130000, 130000, 1) == 130250,
          "a change after a long time: soon again, not after the 10 s");
    /* hidden: as the 2 s rule had it at first, then slow; never more often than that */
    change(100000, 0);
    walk(700000);
    check(was(0, 100000, 2000), "hidden: nothing before 2 s");
    check(g.n > 1 && was(1, g.at[0], 10000) && g.n == 1 + 59, "hidden: then every 10 s");
    /* the policy held up for 3 s: once, not three times in a row */
    check(window_again(103000, 100000, 1) == 113000, "held up for 3 s: once, then 10 s");
    check(window_again(100600, 100000, 1) == 101000, "held up for 0.6 s: the next one is the 1 s one");
    /* the clock's start (CLOCK_MONOTONIC) */
    check(window_again(0, 0, 1) == 250 && window_again(0, 0, 0) == 2000, "at 0");
    change(0, 1);
    walk(13000);
    check(g.n == 4 && was(0, 0, 250) && was(1, 0, 1000) && was(2, 0, 2000) && was(3, g.at[2], 10000), "from 0 on");
    check(window_again(249, 0, 1) == 250 && window_again(250, 0, 1) == 1000 && window_again(1000, 0, 1) == 2000 &&
              window_again(2000, 0, 1) == 12000,
          "exactly on time: the next one, never the same again");
    check(window_again(5000000250LL, 5000000000LL, 1) == 5000001000LL, "58 days on");
    /* a new stream: our order back soon, however late its first picture is */
    {
        long late, worst = 0;
        for (late = 0; late <= 30000; late += 10) {
            const long ms = wrong_order(late);
            if (ms < 0 || ms > worst)
                worst = ms < 0 ? 999999 : ms;
        }
        check(worst <= 250 + 2 * STEP, "a new window: our order back within 0.3 s of its first picture");
    }
    printf("%d of %d checks failed\n", g_bad, g_n);
    return g_bad != 0;
}
