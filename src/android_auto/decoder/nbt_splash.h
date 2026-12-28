/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * nbt_splash.h - OEM brand-aware, dynamic driving-mode colored, animated connecting splash screen
 * drawn directly into libnmsdk's 1280x480 subpicture layer (16-color indexed palette, all opaque alpha 15).
 *
 * Themes (auto-detected):
 *   SPLASH_MINI - /mnt/data/iba.mini, mini-screen, or car-make=MINI (MINI Connected XL / F56 rounded arc ring,
 *                 all content kept inside the 1200x480 safe area; dynamic LED-ring accent color follows driving.mode)
 *   SPLASH_BMWI - /mnt/data/iba.bmwi (electric blue accent)
 *   SPLASH_RR   - /mnt/data/iba.rr (champagne silver accent)
 *   SPLASH_BMW  - default (BMW NBT iDrive 4 beveled top header + glowing hairline)
 *
 * Dynamic accent color:
 *   - Optional override: <RT_DIR>/decoder.splashcolor (hex RRGGBB)
 *   - Else CDS /fs/ram3/nbt-aa-drivemode ("mode":<n>):
 *       MINI: 4/5/6 (SPORT) red, 7/8 (GREEN) green, default/MID amber-orange #FF6A00
 *       BMW:  4/5/6 (Sport) red, 7/8 (Eco Pro) blue, default/Comfort orange-red #E6441C
 *       BMWi: 4/5/6 red, 7/8 teal-green, default electric blue #00AEEF
 *       RR:   champagne silver #CCC2AC
 *
 * Pure C99, GCC 4.4.2 clean. Host-tested via test_splash_host.c.
 */
#ifndef NBT_SPLASH_H
#define NBT_SPLASH_H

#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef PANEL_FONT_HEIGHT
#include "nbt_panel_font.h"
#endif

#ifndef SPLASH_RT_DIR
#define SPLASH_RT_DIR "/var/opt/hmi/data/rw/NbtAndroidAutoRT"
#endif

#define SPLASH_DRIVEMODE_FILE "/fs/ram3/nbt-aa-drivemode"
#define SPLASH_STATE_FILE "/fs/ram3/nbt-aa-state"
#define SPLASH_STEP_FILE "/fs/ram3/nbt-aa-step"

enum {
    SPLASH_BMW = 0,
    SPLASH_MINI = 1,
    SPLASH_BMWI = 2,
    SPLASH_RR = 3
};

enum {
    SPLASH_GENERIC = 0,
    SPLASH_CARPLAY = 1,
    SPLASH_ANDROID = 2
};

enum {
    SPLASH_W = 1280,
    SPLASH_H = 480,
    SPLASH_BAR_X = 450,
    SPLASH_BAR_Y = 322,
    SPLASH_BAR_W = 380,
    SPLASH_BAR_H = 12,
    SPLASH_STATUS_Y = 266,
    SPLASH_STATUS_H = 34,
    SPLASH_PILL_Y = 408,
    SPLASH_PILL_H = 36
};

/* Palette indexes (entry 0 stays NOTICE_TEXT; 1..15 are opaque splash colors). */
enum {
    SP_BG_DARK = 1,     /* obsidian #090B0E */
    SP_BG_MID = 2,      /* anthracite #13171C */
    SP_SURFACE = 3,     /* ring / header / badge #232832 */
    SP_BORDER = 4,      /* metallic rim / track border #4E5663 */
    SP_MUTED = 5,       /* subtle secondary text #8F99A8 */
    SP_WHITE = 6,       /* pure white #FFFFFF */
    SP_SILVER = 7,      /* soft silver text #CFD6E0 */
    SP_ACC_DARK = 8,    /* accent 26% over dark */
    SP_ACC_MID = 9,     /* accent 58% over dark */
    SP_ACC = 10,        /* active dynamic accent 100% */
    SP_ACC_BRIGHT = 11, /* accent + 45% white highlight */
    SP_PLAT_DARK = 12,  /* platform secondary dark (AA blue / CP silver) */
    SP_PLAT = 13,       /* platform primary (AA blue #2D8CFF / CP light) */
    SP_PLAT_BRIGHT = 14,/* platform highlight */
    SP_PILL_BG = 15     /* bottom hint pill fill #10141A */
};

static inline uint8_t sp_px(int idx)
{
    return (uint8_t)(0xF0 | (idx & 0x0F));
}

static inline int splash_read_small(const char* path, char* buf, size_t size)
{
    if (!buf || !size)
        return 0;
    buf[0] = 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    const ssize_t n = read(fd, buf, size - 1);
    close(fd);
    if (n <= 0)
        return 0;
    buf[n] = 0;
    return 1;
}

static inline char sp_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static inline int sp_starts_ci(const char* s, const char* prefix)
{
    size_t i;
    if (!s || !prefix)
        return 0;
    while (*s == ' ' || *s == '\t')
        ++s;
    for (i = 0; prefix[i]; ++i) {
        if (sp_lower(s[i]) != sp_lower(prefix[i]))
            return 0;
    }
    return 1;
}

static inline int splash_detect_theme(const char* rt_dir)
{
    char p[256], buf[64];
    const char* rt = rt_dir ? rt_dir : SPLASH_RT_DIR;
    snprintf(p, sizeof(p), "%s/car-make", rt);
    if (splash_read_small(p, buf, sizeof(buf))) {
        if (sp_starts_ci(buf, "mini"))
            return SPLASH_MINI;
        if (sp_starts_ci(buf, "bmwi"))
            return SPLASH_BMWI;
        if (sp_starts_ci(buf, "rr") || sp_starts_ci(buf, "rolls"))
            return SPLASH_RR;
        if (sp_starts_ci(buf, "bmw"))
            return SPLASH_BMW;
    }
    snprintf(p, sizeof(p), "%s/mini-screen", rt);
    if (access(p, F_OK) == 0)
        return SPLASH_MINI;
#ifndef _WIN32
    {
        char target[128];
        const ssize_t n = readlink("/mnt/data/iba", target, sizeof(target) - 1);
        if (n > 0) {
            size_t len;
            target[n] = 0;
            len = strlen(target);
            if (len > 1 && target[len - 1] == '/')
                --len;
            if ((len == 8 && memcmp(target, "iba.mini", 8) == 0) ||
                (len > 8 && memcmp(target + len - 9, "/iba.mini", 9) == 0))
                return SPLASH_MINI;
            if ((len == 8 && memcmp(target, "iba.bmwi", 8) == 0) ||
                (len > 8 && memcmp(target + len - 9, "/iba.bmwi", 9) == 0))
                return SPLASH_BMWI;
            if ((len == 6 && memcmp(target, "iba.rr", 6) == 0) ||
                (len > 6 && memcmp(target + len - 7, "/iba.rr", 7) == 0))
                return SPLASH_RR;
            return SPLASH_BMW;
        }
    }
#endif
    if (access("/mnt/data/iba.mini", F_OK) == 0)
        return SPLASH_MINI;
    if (access("/mnt/data/iba.bmwi", F_OK) == 0)
        return SPLASH_BMWI;
    if (access("/mnt/data/iba.rr", F_OK) == 0)
        return SPLASH_RR;
    return SPLASH_BMW;
}

static inline int splash_detect_platform(const char* state_text, const char* step_text)
{
    if (state_text) {
        if (strstr(state_text, "kind=carplay"))
            return SPLASH_CARPLAY;
        if (strstr(state_text, "kind=android"))
            return SPLASH_ANDROID;
    }
    if (step_text) {
        if (strstr(step_text, "CarPlay") || strstr(step_text, "iPhone"))
            return SPLASH_CARPLAY;
        if (strstr(step_text, "Android"))
            return SPLASH_ANDROID;
    }
    return SPLASH_GENERIC;
}

static inline int splash_parse_drivemode(const char* text)
{
    const char* p;
    int m = -1;
    if (!text)
        return -1;
    p = strstr(text, "\"mode\"");
    if (p) {
        p = strchr(p, ':');
        if (p && sscanf(p + 1, "%d", &m) == 1)
            return m;
    }
    if (sscanf(text, "%d", &m) == 1)
        return m;
    return -1;
}

static inline int splash_parse_hex_rgb(const char* text, unsigned char rgb[3])
{
    unsigned v = 0;
    if (!text)
        return 0;
    while (*text == ' ' || *text == '\t' || *text == '#')
        ++text;
    if (sscanf(text, "%x", &v) != 1)
        return 0;
    rgb[0] = (unsigned char)((v >> 16) & 0xFF);
    rgb[1] = (unsigned char)((v >> 8) & 0xFF);
    rgb[2] = (unsigned char)(v & 0xFF);
    return 1;
}

/* Compute dynamic accent RGB from optional hex override or driving.mode CDS value. */
static inline void splash_accent_rgb(int theme, int drive_mode, const char* override_hex, unsigned char rgb[3])
{
    if (override_hex && override_hex[0] && splash_parse_hex_rgb(override_hex, rgb))
        return;
    const int is_sport = (drive_mode == 4 || drive_mode == 5 || drive_mode == 6);
    const int is_eco = (drive_mode == 7 || drive_mode == 8);
    if (theme == SPLASH_MINI) {
        if (is_sport) {
            rgb[0] = 235; rgb[1] = 34; rgb[2] = 34;    /* MINI SPORT red */
        } else if (is_eco) {
            rgb[0] = 34; rgb[1] = 206; rgb[2] = 102;   /* MINI GREEN */
        } else {
            rgb[0] = 255; rgb[1] = 106; rgb[2] = 0;    /* MINI MID amber-orange */
        }
    } else if (theme == SPLASH_BMWI) {
        if (is_sport) {
            rgb[0] = 235; rgb[1] = 48; rgb[2] = 40;
        } else if (is_eco) {
            rgb[0] = 30; rgb[1] = 208; rgb[2] = 148;
        } else {
            rgb[0] = 0; rgb[1] = 174; rgb[2] = 239;    /* BMW i electric blue */
        }
    } else if (theme == SPLASH_RR) {
        rgb[0] = 204; rgb[1] = 194; rgb[2] = 172;      /* champagne silver */
    } else {
        if (is_sport) {
            rgb[0] = 235; rgb[1] = 34; rgb[2] = 34;    /* BMW Sport red */
        } else if (is_eco) {
            rgb[0] = 36; rgb[1] = 168; rgb[2] = 255;   /* BMW Eco Pro blue */
        } else {
            rgb[0] = 230; rgb[1] = 68; rgb[2] = 28;    /* BMW iDrive 4 orange-red */
        }
    }
}

static inline void splash_mix(const unsigned char a[3], const unsigned char b[3], int pct, unsigned char out[3])
{
    int k;
    for (k = 0; k < 3; ++k)
        out[k] = (unsigned char)(a[k] + (b[k] - a[k]) * pct / 100);
}

/* Fill 16 RGB palette entries for the splash screen (entry 0 stays untouched black/notice). */
static inline void splash_build_rgb(int theme, int platform, int drive_mode, const char* override_hex,
                                    unsigned char rgb[16][3])
{
    static const unsigned char kBgDark[3] = {9, 11, 14};
    static const unsigned char kBgMid[3] = {19, 23, 28};
    static const unsigned char kSurface[3] = {35, 40, 50};
    static const unsigned char kBorder[3] = {78, 86, 99};
    static const unsigned char kMuted[3] = {143, 153, 168};
    static const unsigned char kWhite[3] = {255, 255, 255};
    static const unsigned char kSilver[3] = {207, 214, 224};
    static const unsigned char kPillBg[3] = {16, 20, 26};
    unsigned char acc[3];
    memset(rgb, 0, 16 * 3);
    memcpy(rgb[SP_BG_DARK], kBgDark, 3);
    memcpy(rgb[SP_BG_MID], kBgMid, 3);
    memcpy(rgb[SP_SURFACE], kSurface, 3);
    memcpy(rgb[SP_BORDER], kBorder, 3);
    memcpy(rgb[SP_MUTED], kMuted, 3);
    memcpy(rgb[SP_WHITE], kWhite, 3);
    memcpy(rgb[SP_SILVER], kSilver, 3);
    memcpy(rgb[SP_PILL_BG], kPillBg, 3);

    splash_accent_rgb(theme, drive_mode, override_hex, acc);
    splash_mix(kBgDark, acc, 26, rgb[SP_ACC_DARK]);
    splash_mix(kBgDark, acc, 58, rgb[SP_ACC_MID]);
    memcpy(rgb[SP_ACC], acc, 3);
    splash_mix(acc, kWhite, 45, rgb[SP_ACC_BRIGHT]);

    if (platform == SPLASH_ANDROID) {
        rgb[SP_PLAT_DARK][0] = 24;  rgb[SP_PLAT_DARK][1] = 88;  rgb[SP_PLAT_DARK][2] = 178;
        rgb[SP_PLAT][0] = 45;       rgb[SP_PLAT][1] = 140;      rgb[SP_PLAT][2] = 255;
        rgb[SP_PLAT_BRIGHT][0] = 122; rgb[SP_PLAT_BRIGHT][1] = 192; rgb[SP_PLAT_BRIGHT][2] = 255;
    } else {
        rgb[SP_PLAT_DARK][0] = 120; rgb[SP_PLAT_DARK][1] = 128; rgb[SP_PLAT_DARK][2] = 138;
        rgb[SP_PLAT][0] = 216;      rgb[SP_PLAT][1] = 222;      rgb[SP_PLAT][2] = 230;
        rgb[SP_PLAT_BRIGHT][0] = 255; rgb[SP_PLAT_BRIGHT][1] = 255; rgb[SP_PLAT_BRIGHT][2] = 255;
    }
}

/* ---- bitmap font helpers (panel_glyphs + centered bullet) ---- */

static inline int sp_glyph_idx(int base)
{
    if (base == 0xB0)
        return 95;
    return (base >= 32 && base <= 126) ? (base - 32) : ('?' - 32);
}

/* Self-contained step progress curve (14..100%) for nbt-aa-step status strings. */
static inline int splash_step_progress(const char* step)
{
    if (!step || !step[0])
        return 14;
    if (strcmp(step, "ready") == 0)
        return 100;
    if (strstr(step, "picture") || strstr(step, "video") || strstr(step, "first frame"))
        return 90;
    if (strstr(step, "starting") || strstr(step, "session") || strstr(step, "decoder"))
        return 76;
    if (strstr(step, "TLS") || strstr(step, "handshake") || strstr(step, "pair") || strstr(step, "Trust"))
        return 62;
    if (strstr(step, "connecting") || strstr(step, "joined") || strstr(step, "found") || strstr(step, "connected"))
        return 48;
    if (strstr(step, "Wi-Fi") || strstr(step, "Bluetooth") || strstr(step, "BT"))
        return 30;
    return 20;
}

static inline unsigned sp_utf8_next(const char** s)
{
    const unsigned char* p = (const unsigned char*)*s;
    if (!p || !*p)
        return 0;
    unsigned cp = *p++;
    if (cp >= 0xC0) {
        const int more = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : 1;
        cp &= more == 1 ? 0x1F : more == 2 ? 0x0F : 0x07;
        for (int i = 0; i < more && (*p & 0xC0) == 0x80; ++i)
            cp = (cp << 6) | (*p++ & 0x3F);
    }
    *s = (const char*)p;
    return cp;
}

static inline void sp_stamp_bullet(uint8_t* cov, int cw, int ch, int x, int oy, int adv, int fh)
{
    const int cx = x + adv / 2;
    const int cy = oy + fh / 2 + 1;
    int dy, dx;
    for (dy = -2; dy <= 2; ++dy) {
        const int py = cy + dy;
        if (py < 0 || py >= ch)
            continue;
        for (dx = -2; dx <= 2; ++dx) {
            const int px = cx + dx;
            if (px < 0 || px >= cw)
                continue;
            const int d2 = dx * dx + dy * dy;
            if (d2 <= 2)
                cov[py * cw + px] = 255;
            else if (d2 <= 5 && cov[py * cw + px] < 140)
                cov[py * cw + px] = 140;
        }
    }
}

static inline int sp_text_width_px(const char* text, int scale_pct)
{
    int w = 0;
    const char* p = text;
    while (p && *p) {
        const unsigned cp = sp_utf8_next(&p);
        const int g = (cp == 0x2022 || cp == 0x00B7) ? sp_glyph_idx('o') : sp_glyph_idx((int)cp);
        w += panel_glyphs[g].advance;
    }
    return w * scale_pct / 100;
}

static inline void sp_blit_cov(uint8_t* frame, int fw, int fh, const uint8_t* cov, int cw, int ch,
                               int ox, int oy, int bg_idx, int mid_idx, int fg_idx)
{
    int row, col;
    for (row = 0; row < ch; ++row) {
        const int fy = oy + row;
        if (fy < 0 || fy >= fh)
            continue;
        for (col = 0; col < cw; ++col) {
            const int fx = ox + col;
            if (fx < 0 || fx >= fw)
                continue;
            const unsigned a = cov[row * cw + col];
            if (a >= 165)
                frame[(size_t)fy * fw + fx] = sp_px(fg_idx);
            else if (a >= 72)
                frame[(size_t)fy * fw + fx] = sp_px(mid_idx);
            else if (bg_idx > 0 && a >= 24)
                frame[(size_t)fy * fw + fx] = sp_px(bg_idx);
        }
    }
}

/* Render text centered at cx with top at oy; scale_pct = 100 (normal) or ~140..160 (bold title). */
static inline void sp_draw_text(uint8_t* frame, int fw, int fh, const char* text, int cx, int oy,
                                int scale_pct, int bold, int mid_idx, int fg_idx)
{
    if (!text || !text[0])
        return;
    const int raw_w = sp_text_width_px(text, 100);
    const int max_w = 1080;
    if (raw_w <= 0 || raw_w > max_w)
        return;
    const int pad = 4;
    const int cw = raw_w + pad * 2;
    const int ch = PANEL_FONT_HEIGHT + 6;
    uint8_t* cov = (uint8_t*)calloc((size_t)cw * ch, 1);
    if (!cov)
        return;
    int x = pad;
    const char* p = text;
    while (*p) {
        const unsigned cp = sp_utf8_next(&p);
        if (cp == 0x2022 || cp == 0x00B7) {
            const int adv = panel_glyphs[sp_glyph_idx('o')].advance;
            sp_stamp_bullet(cov, cw, ch, x, 3, adv, PANEL_FONT_HEIGHT);
            x += adv;
            continue;
        }
        const int g = sp_glyph_idx((int)cp);
        const int adv = panel_glyphs[g].advance;
        const int left = panel_glyphs[g].left;
        const int gw = panel_glyphs[g].width;
        const unsigned char* bits = panel_bits + panel_glyphs[g].offset;
        const int gx = x + left;
        int row, col;
        for (row = 0; row < PANEL_FONT_HEIGHT; ++row) {
            const int dy = 3 + row;
            if (dy < 0 || dy >= ch)
                continue;
            for (col = 0; col < gw; ++col) {
                const int dx = gx + col;
                const unsigned a = bits[row * gw + col];
                if (dx >= 0 && dx < cw && a > cov[dy * cw + dx])
                    cov[dy * cw + dx] = (uint8_t)a;
                if (bold && dx + 1 >= 0 && dx + 1 < cw && a > cov[dy * cw + dx + 1])
                    cov[dy * cw + dx + 1] = (uint8_t)a;
            }
        }
        x += adv;
    }

    if (scale_pct == 100) {
        sp_blit_cov(frame, fw, fh, cov, cw, ch, cx - cw / 2, oy, 0, mid_idx, fg_idx);
        free(cov);
        return;
    }
    const int sw = cw * scale_pct / 100;
    const int sh = ch * scale_pct / 100;
    uint8_t* sc = (uint8_t*)calloc((size_t)sw * sh, 1);
    if (sc) {
        int dy, dx;
        for (dy = 0; dy < sh; ++dy) {
            const int sy = dy * (ch - 1) / (sh > 1 ? sh - 1 : 1);
            const double fy = (double)dy * (ch - 1) / (sh > 1 ? sh - 1 : 1) - sy;
            const int sy1 = sy + 1 < ch ? sy + 1 : sy;
            for (dx = 0; dx < sw; ++dx) {
                const int sx = dx * (cw - 1) / (sw > 1 ? sw - 1 : 1);
                const double fx = (double)dx * (cw - 1) / (sw > 1 ? sw - 1 : 1) - sx;
                const int sx1 = sx + 1 < cw ? sx + 1 : sx;
                const double v00 = cov[sy * cw + sx], v10 = cov[sy * cw + sx1];
                const double v01 = cov[sy1 * cw + sx], v11 = cov[sy1 * cw + sx1];
                const double topv = v00 + (v10 - v00) * fx;
                const double botv = v01 + (v11 - v01) * fx;
                sc[dy * sw + dx] = (uint8_t)(topv + (botv - topv) * fy + 0.5);
            }
        }
        sp_blit_cov(frame, fw, fh, sc, sw, sh, cx - sw / 2, oy, 0, mid_idx, fg_idx);
        free(sc);
    }
    free(cov);
}

/* Left-aligned text helper for top headers. */
static inline void sp_draw_text_left(uint8_t* frame, int fw, int fh, const char* text, int lx, int oy,
                                     int mid_idx, int fg_idx)
{
    const int w = sp_text_width_px(text, 100);
    sp_draw_text(frame, fw, fh, text, lx + w / 2 + 4, oy, 100, 0, mid_idx, fg_idx);
}

/* ---- vector SDF drawing helpers ---- */

static inline double sp_round_rect_sdf(double px, double py, double cx, double cy, double hw, double hh, double r)
{
    const double qx = fabs(px - cx) - (hw - r);
    const double qy = fabs(py - cy) - (hh - r);
    const double ax = qx > 0.0 ? qx : 0.0;
    const double ay = qy > 0.0 ? qy : 0.0;
    const double out = sqrt(ax * ax + ay * ay);
    const double in = (qx > qy ? qx : qy);
    return out + (in < 0.0 ? in : 0.0) - r;
}

static inline void sp_draw_badge_and_icon(uint8_t* frame, int fw, int fh, int platform)
{
    const double cx = fw * 0.5, cy = 148.0;
    const double hw = 44.0, hh = 44.0, rad = 16.0;
    int y, x;
    /* subtle ambient glow + dark rounded badge + accent border */
    for (y = (int)(cy - hh - 20); y <= (int)(cy + hh + 20); ++y) {
        if (y < 0 || y >= fh)
            continue;
        for (x = (int)(cx - hw - 20); x <= (int)(cx + hw + 20); ++x) {
            if (x < 0 || x >= fw)
                continue;
            const double d = sp_round_rect_sdf(x + 0.5, y + 0.5, cx, cy, hw, hh, rad);
            if (d <= -2.0)
                frame[(size_t)y * fw + x] = sp_px(y < cy ? SP_SURFACE : SP_PILL_BG);
            else if (d <= 0.5)
                frame[(size_t)y * fw + x] = sp_px(d <= -0.7 ? SP_ACC_BRIGHT : SP_ACC);
            else if (d <= 7.0)
                frame[(size_t)y * fw + x] = sp_px(SP_ACC_MID);
            else if (d <= 16.0)
                frame[(size_t)y * fw + x] = sp_px(SP_ACC_DARK);
        }
    }

    if (platform == SPLASH_ANDROID) {
        /* Android Auto folded navigation arrow (clean OEM silhouette) */
        for (y = (int)(cy - 28); y <= (int)(cy + 28); ++y) {
            for (x = (int)(cx - 28); x <= (int)(cx + 28); ++x) {
                const double px = x - cx, py = y - (cy - 2.0);
                /* Outer arrow triangle: apex (0,-24), bottom-left (-22,22), bottom-right (22,22) */
                const double lx = -22.0 * (py + 24.0) / 46.0;
                const double rx = 22.0 * (py + 24.0) / 46.0;
                if (py >= -24.0 && py <= 22.0 && px >= lx && px <= rx) {
                    /* Inner cutout notch: apex (0,10), base (-14,22)..(14,22) */
                    const double cut_w = 14.0 * (py - 10.0) / 12.0;
                    if (py >= 10.0 && px > -cut_w && px < cut_w)
                        continue;
                    /* Inner light chevron accent on bottom right half */
                    const double in_lx = -11.0 * (py + 12.0) / 34.0;
                    const double in_rx = 11.0 * (py + 12.0) / 34.0;
                    if (py >= -2.0 && px >= in_lx && px <= in_rx)
                        frame[(size_t)y * fw + x] = sp_px(SP_WHITE);
                    else if (px > 0.0)
                        frame[(size_t)y * fw + x] = sp_px(SP_PLAT_BRIGHT);
                    else
                        frame[(size_t)y * fw + x] = sp_px(SP_PLAT);
                }
            }
        }
    } else if (platform == SPLASH_CARPLAY) {
        /* Apple CarPlay silhouette: rounded play triangle + 3 broadcast arcs */
        for (y = (int)(cy - 26); y <= (int)(cy + 26); ++y) {
            for (x = (int)(cx - 26); x <= (int)(cx + 26); ++x) {
                const double px = x - cx, py = y - cy;
                /* Play triangle on the left half */
                if (px >= -20.0 && px <= 1.0) {
                    const double t = (px + 20.0) / 21.0;
                    const double half_h = 18.0 * (1.0 - t);
                    if (fabs(py) <= half_h)
                        frame[(size_t)y * fw + x] = sp_px(SP_WHITE);
                }
                /* Broadcast wave arcs emanating to the right */
                const double dx = px - (-5.0);
                const double r = sqrt(dx * dx + py * py);
                if (dx > 5.0 && fabs(py) <= dx * 0.92) {
                    if ((r >= 10.5 && r <= 13.5) || (r >= 17.5 && r <= 20.5) || (r >= 24.5 && r <= 27.5))
                        frame[(size_t)y * fw + x] = sp_px(r > 23.0 ? SP_SILVER : SP_WHITE);
                }
            }
        }
    } else {
        /* Generic dual concentric link symbol */
        for (y = (int)(cy - 24); y <= (int)(cy + 24); ++y) {
            for (x = (int)(cx - 24); x <= (int)(cx + 24); ++x) {
                const double px = x - cx, py = y - cy;
                const double r = sqrt(px * px + py * py);
                if ((r >= 17.0 && r <= 20.5) || (r >= 9.0 && r <= 12.0))
                    frame[(size_t)y * fw + x] = sp_px(SP_WHITE);
                else if (r <= 4.5)
                    frame[(size_t)y * fw + x] = sp_px(SP_ACC_BRIGHT);
            }
        }
    }
}

static inline uint8_t sp_bg_px(int x, int y, int fw, int fh)
{
    const double dx = (x - fw * 0.5) / (fw * 0.5);
    const double dy = (y - fh * 0.5) / (fh * 0.5);
    return sp_px((dx * dx + dy * dy) < 0.28 ? SP_BG_MID : SP_BG_DARK);
}

/* Redraw ONLY the animated progress bar rectangle (384x16) for smooth low-CPU animation. */
static inline void splash_draw_bar(uint8_t* frame, int fw, int fh, int progress_pct, int phase)
{
    const int bx = SPLASH_BAR_X, by = SPLASH_BAR_Y, bw = SPLASH_BAR_W, bh = SPLASH_BAR_H;
    const double cx = bx + bw * 0.5, cy = by + bh * 0.5;
    const double r = bh * 0.5;
    if (progress_pct < 8)
        progress_pct = 8;
    if (progress_pct > 100)
        progress_pct = 100;
    const int fill_w = bw * progress_pct / 100;
    /* Indeterminate glowing pulse sliding smoothly across the filled segment */
    const int pulse_span = fill_w > 64 ? fill_w : 64;
    const int pulse_pos = bx + ((phase * 11) % (pulse_span + 60)) - 30;
    int y, x;
    for (y = by - 2; y < by + bh + 2; ++y) {
        if (y < 0 || y >= fh)
            continue;
        for (x = bx - 2; x < bx + bw + 2; ++x) {
            if (x < 0 || x >= fw)
                continue;
            const double d = sp_round_rect_sdf(x + 0.5, y + 0.5, cx, cy, bw * 0.5, bh * 0.5, r);
            if (d > 0.8) {
                frame[(size_t)y * fw + x] = sp_bg_px(x, y, fw, fh);
                continue;
            }
            if (d > -0.7) {
                frame[(size_t)y * fw + x] = sp_px(SP_BORDER);
                continue;
            }
            if (x < bx + fill_w) {
                const int dp = abs(x - pulse_pos);
                if (dp < 22)
                    frame[(size_t)y * fw + x] = sp_px(SP_ACC_BRIGHT);
                else if (dp < 44)
                    frame[(size_t)y * fw + x] = sp_px(SP_ACC);
                else
                    frame[(size_t)y * fw + x] = sp_px(SP_ACC_MID);
            } else {
                frame[(size_t)y * fw + x] = sp_px(SP_PILL_BG);
            }
        }
    }
}

/* Redraw ONLY the centered live status line band (preserving the radial background vignette). */
static inline void splash_draw_status(uint8_t* frame, int fw, int fh, const char* status_text)
{
    int y, x;
    for (y = SPLASH_STATUS_Y - 2; y < SPLASH_STATUS_Y + SPLASH_STATUS_H; ++y) {
        if (y < 0 || y >= fh)
            continue;
        for (x = 180; x < fw - 180; ++x)
            frame[(size_t)y * fw + x] = sp_bg_px(x, y, fw, fh);
    }
    if (status_text && status_text[0])
        sp_draw_text(frame, fw, fh, status_text, fw / 2, SPLASH_STATUS_Y, 100, 0, SP_MUTED, SP_SILVER);
}

/* Full 1280x480 OEM splash background (called only on open or when theme/platform/language changes). */
static inline void splash_draw_full(uint8_t* frame, int fw, int fh, int theme, int platform,
                                    const char* status_text, int progress_pct, int phase)
{
    int y, x;
    const double cx = fw * 0.5, cy = fh * 0.5;
    /* 1. Radial dark background vignette (fully opaque) */
    for (y = 0; y < fh; ++y) {
        for (x = 0; x < fw; ++x)
            frame[(size_t)y * fw + x] = sp_bg_px(x, y, fw, fh);
    }

    /* 2. Theme-authentic chrome */
    if (theme == SPLASH_MINI) {
        /* MINI F56 circular outer ring arcs hinting at the physical LED ring (safe center x=64..1216) */
        const double ring_r = 596.0;
        for (y = 0; y < fh; ++y) {
            const double dy = (y + 0.5) - cy;
            for (x = 0; x < fw; ++x) {
                const double dx = (x + 0.5) - cx;
                const double dist = sqrt(dx * dx + dy * dy);
                if (dist >= ring_r - 24.0 && dist <= ring_r + 22.0) {
                    if (dist >= ring_r - 1.5 && dist <= ring_r + 1.5)
                        frame[(size_t)y * fw + x] = sp_px(SP_ACC_BRIGHT);
                    else if (dist >= ring_r - 4.0 && dist <= ring_r + 4.0)
                        frame[(size_t)y * fw + x] = sp_px(SP_ACC);
                    else if (dist >= ring_r - 10.0 && dist <= ring_r + 8.0)
                        frame[(size_t)y * fw + x] = sp_px(SP_ACC_DARK);
                    else if (dist >= ring_r + 14.0 && dist <= ring_r + 16.0)
                        frame[(size_t)y * fw + x] = sp_px(SP_BORDER);
                    else if (dist > ring_r + 10.0)
                        frame[(size_t)y * fw + x] = sp_px(SP_SURFACE);
                }
            }
        }
        sp_draw_text_left(frame, fw, fh, "MINI Connected", 104, 18, SP_BG_MID, SP_MUTED);
    } else if (theme == SPLASH_BMW || theme == SPLASH_BMWI) {
        /* BMW NBT iDrive 4 beveled top header + iconic glowing horizontal accent hairline */
        for (y = 0; y < 52; ++y) {
            const uint8_t px = (y == 50 || y == 51) ? sp_px(SP_ACC)
                             : (y == 49) ? sp_px(SP_ACC_DARK)
                             : (y < 24) ? sp_px(SP_SURFACE)
                             : sp_px(SP_PILL_BG);
            for (x = 0; x < fw; ++x)
                frame[(size_t)y * fw + x] = px;
        }
        /* Subtle diagonal glass sheen on right half of BMW header */
        for (y = 0; y < 49; ++y) {
            const int xstart = fw - 440 + (49 - y);
            for (x = xstart; x < fw; ++x)
                frame[(size_t)y * fw + x] = sp_px(SP_BG_MID);
        }
        const char* hdr = platform == SPLASH_CARPLAY ? "Apple CarPlay"
                        : platform == SPLASH_ANDROID ? "Android Auto"
                        : "CarPlay / Android Auto";
        sp_draw_text_left(frame, fw, fh, hdr, 28, 12, SP_MUTED, SP_WHITE);
    } else {
        /* Rolls-Royce minimal double hairline frame */
        for (x = 80; x < fw - 80; ++x) {
            frame[28 * fw + x] = sp_px(SP_ACC_DARK);
            frame[(fh - 28) * fw + x] = sp_px(SP_ACC_DARK);
        }
    }

    /* 3. Centered icon badge */
    sp_draw_badge_and_icon(frame, fw, fh, platform);

    /* 4. Bold centered title */
    const char* title = platform == SPLASH_CARPLAY ? "Apple CarPlay"
                      : platform == SPLASH_ANDROID ? "Android Auto"
                      : "CarPlay / Android Auto";
    sp_draw_text(frame, fw, fh, title, fw / 2, 212, 138, 1, SP_SILVER, SP_WHITE);

    /* 5. Live translated status line + animated progress bar */
    splash_draw_status(frame, fw, fh, status_text);
    splash_draw_bar(frame, fw, fh, progress_pct, phase);

    /* 6. Bottom rounded hint pill */
    const char* hint = (theme == SPLASH_MINI) ? "OPTION: Settings  •  Hold BACK: Back to MINI"
                                              : "OPTION: Settings  •  Hold BACK: Back to iDrive";
    const int hw = (sp_text_width_px(hint, 100) + 48) / 2;
    const double pcy = SPLASH_PILL_Y + SPLASH_PILL_H * 0.5;
    for (y = SPLASH_PILL_Y - 2; y <= SPLASH_PILL_Y + SPLASH_PILL_H + 2; ++y) {
        if (y < 0 || y >= fh)
            continue;
        for (x = (int)(cx - hw - 2); x <= (int)(cx + hw + 2); ++x) {
            if (x < 0 || x >= fw)
                continue;
            const double d = sp_round_rect_sdf(x + 0.5, y + 0.5, cx, pcy, hw, SPLASH_PILL_H * 0.5, SPLASH_PILL_H * 0.5);
            if (d <= -1.0)
                frame[(size_t)y * fw + x] = sp_px(SP_PILL_BG);
            else if (d <= 0.6)
                frame[(size_t)y * fw + x] = sp_px(SP_BORDER);
        }
    }
    sp_draw_text(frame, fw, fh, hint, fw / 2, SPLASH_PILL_Y + 4, 100, 0, SP_MUTED, SP_SILVER);
}

#endif
