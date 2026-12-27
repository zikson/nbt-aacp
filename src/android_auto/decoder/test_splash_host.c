/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * test_splash_host.c - standalone host test for nbt_splash.h.
 * Build & run:
 *   gcc -O2 -Wall -Wextra -Werror -std=c99 -Isrc/android_auto/decoder src/android_auto/decoder/test_splash_host.c -lm -o /tmp/ts && /tmp/ts
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nbt_splash.h"

static int g_fail = 0;
static int g_n = 0;

static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_fail;
        printf("FAIL %s\n", what);
    }
}

int main(void)
{
    /* 1. Progress curve */
    check("progress initial", splash_step_progress("") < splash_step_progress("Android Auto: TLS handshake"));
    check("progress wifi < connecting", splash_step_progress("Wireless: waiting for phone over BT") < splash_step_progress("CarPlay: connecting to the iPhone"));
    check("progress picture > tls", splash_step_progress("CarPlay: waiting for the picture") > splash_step_progress("Android Auto: TLS handshake"));
    check("progress ready == 100", splash_step_progress("ready") == 100);

    /* 2. Platform detection */
    check("platform carplay from state", splash_detect_platform("state=connecting\nkind=carplay\n", "") == SPLASH_CARPLAY);
    check("platform android from state", splash_detect_platform("state=running\nkind=android\n", "") == SPLASH_ANDROID);
    check("platform carplay from step", splash_detect_platform("", "CarPlay: connecting to the iPhone") == SPLASH_CARPLAY);
    check("platform generic", splash_detect_platform("state=connecting\n", "Wireless: waiting for phone") == SPLASH_GENERIC);

    /* 3. Dynamic colors */
    unsigned char rgb[16][3];
    unsigned char acc[3];
    splash_accent_rgb(SPLASH_MINI, 3, 0, acc);
    check("MINI MID is amber-orange", acc[0] == 255 && acc[1] == 106 && acc[2] == 0);
    splash_accent_rgb(SPLASH_MINI, 4, 0, acc);
    check("MINI SPORT is red", acc[0] > 200 && acc[1] < 60 && acc[2] < 60);
    splash_accent_rgb(SPLASH_MINI, 7, 0, acc);
    check("MINI GREEN is green", acc[1] > 180 && acc[0] < 80);
    splash_accent_rgb(SPLASH_BMW, 7, 0, acc);
    check("BMW Eco Pro is blue", acc[2] > 200 && acc[0] < 80);
    splash_accent_rgb(SPLASH_BMWI, 3, 0, acc);
    check("BMWi default is electric blue", acc[0] == 0 && acc[1] == 174 && acc[2] == 239);
    splash_accent_rgb(SPLASH_RR, 3, 0, acc);
    check("RR is champagne silver", acc[0] == 204 && acc[1] == 194 && acc[2] == 172);
    splash_accent_rgb(SPLASH_MINI, 4, "112233", acc);
    check("hex override wins", acc[0] == 0x11 && acc[1] == 0x22 && acc[2] == 0x33);
    check("drivemode json parse", splash_parse_drivemode("{\"mode\":7}") == 7);

    /* 4. Full frame rendering & animation delta check */
    uint8_t* frame = (uint8_t*)calloc((size_t)SPLASH_W * SPLASH_H, 1);
    uint8_t* frame2 = (uint8_t*)calloc((size_t)SPLASH_W * SPLASH_H, 1);
    check("frame alloc", frame != 0 && frame2 != 0);
    if (frame && frame2) {
        splash_build_rgb(SPLASH_MINI, SPLASH_CARPLAY, 3, 0, rgb);
        splash_draw_full(frame, SPLASH_W, SPLASH_H, SPLASH_MINI, SPLASH_CARPLAY,
                         "CarPlay: connecting to the iPhone", 45, 0);
        int opaque = 0;
        for (int i = 0; i < SPLASH_W * SPLASH_H; ++i)
            opaque += ((frame[i] & 0xF0) == 0xF0);
        check("MINI CarPlay frame fully opaque", opaque == SPLASH_W * SPLASH_H);

        memcpy(frame2, frame, (size_t)SPLASH_W * SPLASH_H);
        splash_draw_bar(frame2, SPLASH_W, SPLASH_H, 45, 6);
        check("bar animation changes pixels", memcmp(frame, frame2, (size_t)SPLASH_W * SPLASH_H) != 0);

        splash_build_rgb(SPLASH_MINI, SPLASH_ANDROID, 4, 0, rgb);
        splash_draw_full(frame, SPLASH_W, SPLASH_H, SPLASH_MINI, SPLASH_ANDROID,
                         "Wireless: starting Android Auto", 32, 4);
        check("MINI AA frame non-empty", frame[148 * SPLASH_W + SPLASH_W / 2] != sp_px(SP_BG_DARK));

        splash_build_rgb(SPLASH_BMW, SPLASH_CARPLAY, 2, 0, rgb);
        splash_draw_full(frame, SPLASH_W, SPLASH_H, SPLASH_BMW, SPLASH_CARPLAY,
                         "Tap Trust on the iPhone", 50, 2);
        check("BMW header hairline uses accent", (frame[50 * SPLASH_W + 200] & 0x0F) == SP_ACC);

        /* Verify bottom pill bullet renders non-background pixels */
        splash_draw_full(frame, SPLASH_W, SPLASH_H, SPLASH_MINI, SPLASH_GENERIC,
                         "Wireless: waiting for phone over BT", 20, 0);
        int pill_lit = 0;
        for (int y = SPLASH_PILL_Y + 4; y < SPLASH_PILL_Y + SPLASH_PILL_H - 4; ++y)
            for (int x = 350; x < SPLASH_W - 350; ++x)
                pill_lit += ((frame[y * SPLASH_W + x] & 0x0F) == SP_SILVER);
        check("bottom pill text rendered", pill_lit > 100);
    }
    free(frame);
    free(frame2);

    printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_n, g_fail);
    return g_fail ? 1 : 0;
}
