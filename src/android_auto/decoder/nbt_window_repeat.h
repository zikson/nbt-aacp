/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* nbt_window_repeat.h: when nbt_decoder sets its window's place, size, order and visibility again although nothing
 * changed.
 *
 * With a stream's first picture the window server makes window 1024 anew, with an order of its own (1024), behind
 * iDrive's: only the next time puts ours (64) back (car logs, "zorder changed 1024: 1024 => 64"). So three times soon
 * after each change and each new stream. After that it only guards against somebody else moving the window: slow. Every
 * 2 s for ever, as until 2026-12-31, changed nothing in the car's logs, and with 9 lines each time it was 56 to 75 % of
 * the system log, which so went back about 6 minutes only.
 * Hidden: not before 2 s, as ever. There is no order to put right, and while the camera's stream starts the window
 * server gets nothing more from us than before.
 * Host test: test_window_repeat_host.c.
 */
#pragma once

enum { WINDOW_AGAIN_MS = 10000 };

/* The next time, asked each time it was set (now). changed_at: last shown, hidden, put behind or in front, or a new
 * stream. ms on one clock */
static inline long long window_again(long long now, long long changed_at, int shown)
{
    static const int after[] = {250, 1000, 2000};
    int i;
    for (i = shown ? 0 : 2; i < 3; ++i)
        if (now < changed_at + after[i])
            return changed_at + after[i];
    return now + WINDOW_AGAIN_MS;
}
