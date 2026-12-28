/* nbt_wifi host test: who gets the access point's one place (wifi_ap.h, AP_HANDOVER_*), with synthetic phones that go
 * through the whole WPA2 handshake: without the option a connected phone keeps it; with it an unused one gives it to one
 * that keeps asking, one with a session never does, and the one that had to go cannot push the new one out again.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Build and run on a PC (Linux, Mbed TLS 3.6.7 built with "make lib" in M; also with -m32):
 *   gcc -std=gnu99 -Wall -Wextra -Isrc/wifi -I$M/include src/wifi/test_wifi_handover_host.c src/wifi/wifi_crypto.c \
 *       $M/library/libmbedcrypto.a -o test_handover && ./test_handover
 */
#include "wifi_ap.c"

static int g_failed, g_checks;

static void check(const char* what, int ok)
{
    ++g_checks;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        g_failed = 1;
}

static const unsigned char BSSID[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
static const unsigned char A[6] = {0x5a, 0, 0, 0, 0, 0x0a};   /* has the place */
static const unsigned char B[6] = {0x5a, 0, 0, 0, 0, 0x0b};   /* wants it */
static const unsigned char C[6] = {0x5a, 0, 0, 0, 0, 0x0c};

static struct ap g_t;
static long long g_now;
static unsigned char g_f[8][2048];
static unsigned g_fn[8], g_nout, g_left, g_to_stack;
static char g_log[64][300];
static unsigned g_nlog;
static unsigned char g_tk[16];             /* of the connected phone */
static unsigned long long g_pn;

static int t_send(void* c, const unsigned char* f, unsigned n, int mg, int mc, unsigned rate, int sgi)
{
    (void)c; (void)mg; (void)mc; (void)rate; (void)sgi;
    if (g_nout < 8) {
        memcpy(g_f[g_nout], f, n);
        g_fn[g_nout++] = n;
    }
    return 0;
}
static void t_stack(void* c, const unsigned char* e, unsigned n)
{
    (void)c; (void)e; (void)n;
    ++g_to_stack;
}
static void t_event(void* c, int ev, const unsigned char mac[6], unsigned arg)
{
    (void)c; (void)mac; (void)arg;
    g_left += ev == AP_LEFT;
}
static void t_log(void* c, const char* text)
{
    (void)c;
    printf("     ap: %s\n", text);
    if (g_nlog < 64)
        snprintf(g_log[g_nlog++], sizeof(g_log[0]), "%s", text);
}
static void t_random(void* c, unsigned char* out, unsigned n)
{
    (void)c;
    while (n--)
        *out++ = (unsigned char)rand();
}
static long long t_now(void* c)
{
    (void)c;
    return g_now;
}

static unsigned logged(const char* start)
{
    unsigned i, k = 0;
    for (i = 0; i < g_nlog; ++i)
        k += !strncmp(g_log[i], start, strlen(start));
    return k;
}

static void head(unsigned char* f, unsigned fc0, unsigned fc1, const unsigned char* from)
{
    memset(f, 0, 26);
    f[0] = (unsigned char)fc0;
    f[1] = (unsigned char)fc1;
    memcpy(f + 4, BSSID, 6);
    memcpy(f + 10, from, 6);
    memcpy(f + 16, BSSID, 6);
}

static void start(int handover)
{
    struct ap_cfg cfg;
    struct ap_io io = {0, t_send, t_stack, t_event, t_log, t_random, t_now};
    memset(&cfg, 0, sizeof(cfg));
    strcpy(cfg.ssid, "Test-Net");
    strcpy(cfg.passphrase, "correct horse battery");
    strcpy(cfg.country, "DE");
    cfg.channel = 36;
    memcpy(cfg.bssid, BSSID, 6);
    cfg.handover = handover;
    ap_free(&g_t);
    ap_init(&g_t, &cfg, &io);
    g_now = 1000000;
    g_nlog = g_left = 0;
}

/* an authentication request: the answer's status; -1: none. deauth: who was deauthenticated before it (or not touched) */
static int auth(const unsigned char* who, unsigned char* deauth)
{
    unsigned char f[40];
    unsigned i;
    int status = -1;
    head(f, FC_AUTH, 0, who);
    memcpy(f + 24, "\0\0\1\0\0\0", 6);
    g_nout = 0;
    ap_rx(&g_t, f, 30);
    for (i = 0; i < g_nout; ++i) {
        if (g_f[i][0] == FC_DEAUTH && deauth)
            memcpy(deauth, g_f[i] + 4, 6);
        if (g_f[i][0] == FC_AUTH && !memcmp(g_f[i] + 4, who, 6))
            status = get16le(g_f[i] + 28);
    }
    return status;
}

static void eapol(const unsigned char* who, const unsigned char* m1, unsigned info, const unsigned char* snonce,
                  const unsigned char* ptk)
{
    unsigned char f[200], *e = f + 32;
    head(f, 0x08, FC1_TODS, who);
    memcpy(f + 24, "\xaa\xaa\x03\x00\x00\x00\x88\x8e", 8);
    memset(e, 0, EK_HDR);
    e[0] = 1;
    e[1] = 3;
    e[3] = EK_HDR - 4;
    e[4] = 2;
    put16be(e + 5, info);
    memcpy(e + 9, m1 + 9, 8);
    memcpy(e + 17, snonce, 32);
    wpa_mic(ptk + PTK_KCK, e, EK_HDR, e + 81);
    g_nout = 0;
    ap_rx(&g_t, f, 32 + EK_HDR);
}

/* association and handshake after a granted authentication: 1 = connected */
static int join(const unsigned char* who)
{
    unsigned char f[200], snonce[32], ptk[48];
    unsigned n = 28;
    head(f, FC_ASSOC_REQ, 0, who);
    memset(f + 24, 0, 4);
    n = ie(f, n, 0, "Test-Net", 8);
    memcpy(f + n, g_t.rsn_ie, 22);
    n += 22;
    g_nout = 0;
    ap_rx(&g_t, f, n);
    if (g_nout != 2)
        return 0;
    memset(snonce, who[5], 32);
    wpa_ptk(g_t.pmk, BSSID, who, g_f[1] + 32 + 17, snonce, ptk);
    eapol(who, g_f[1] + 32, 0x010a, snonce, ptk);
    if (g_nout != 1)
        return 0;
    eapol(who, g_f[0] + 32, 0x030a, snonce, ptk);
    memcpy(g_tk, ptk + PTK_TK, 16);
    g_pn = 0;
    return g_t.sta.state == 3 && !memcmp(g_t.sta.mac, who, 6);
}

/* an IP packet (v 4 / 6) with proto, for TCP the flags and data bytes: its length. IPv4's are padded to 46 bytes, as short
 * Ethernet frames are: padding is no data */
static unsigned packet(unsigned char* p, int v, unsigned proto, unsigned flags, unsigned data)
{
    const unsigned hl = v == 4 ? 20 : 40, n = hl + 20 + data;
    memset(p, 0, n + 46);
    if (v == 4) {
        p[0] = 0x45;
        put16be(p + 2, n);
        p[9] = (unsigned char)proto;
    } else {
        p[0] = 0x60;
        put16be(p + 4, 20 + data);
        p[6] = (unsigned char)proto;
    }
    p[hl + 12] = 0x50;
    p[hl + 13] = (unsigned char)flags;
    return v == 4 && n < 46 ? 46 : n;
}

static void from_phone(const unsigned char* who, int v, unsigned proto, unsigned flags, unsigned data)
{
    unsigned char f[600], enc[700];
    unsigned n;
    head(f, 0x08, FC1_TODS, who);
    memcpy(f + 24, SNAP, 6);
    put16be(f + 30, v == 4 ? 0x0800 : 0x86dd);
    n = 32 + packet(f + 32, v, proto, flags, data);
    n = (unsigned)ccmp_encrypt(g_tk, f, 24, n, ++g_pn, 0, enc);
    g_nout = 0;
    ap_rx(&g_t, enc, n);
}

static void to_phone(const unsigned char* who, int v, unsigned proto, unsigned flags, unsigned data)
{
    unsigned char e[600];
    unsigned n;
    memcpy(e, who, 6);
    memcpy(e + 6, BSSID, 6);
    put16be(e + 12, v == 4 ? 0x0800 : 0x86dd);
    n = 14 + packet(e + 14, v, proto, flags, data);
    g_nout = 0;
    ap_from_stack(&g_t, e, n);
}

/* what a phone that is only on the network does in s seconds: mDNS, and a RST to each of our tries to connect */
static void only_there(const unsigned char* who, unsigned s)
{
    unsigned i;
    for (i = 0; i < s; ++i) {
        g_now += 1000;
        if (i % 5 == 0)
            from_phone(who, 4, 17, 0, 60);
        if (i % 2 == 0) {
            to_phone(who, 4, 6, 0x02, 0);
            from_phone(who, 4, 6, 0x14, 0);
        }
        ap_tick(&g_t);
    }
}

/* a quiet session for s seconds: a small segment with data from the phone every step seconds, our ACK */
static void session(const unsigned char* who, int v, unsigned s, unsigned step)
{
    unsigned i;
    for (i = 0; i < s; i += step) {
        g_now += step * 1000;
        from_phone(who, v, 6, 0x18, 12);
        to_phone(who, v, 6, 0x10, 0);
        ap_tick(&g_t);
    }
}

static void test_off(void)
{
    const char* line = "busy: keeping connected station, refusing another";
    unsigned i, refusals = 0;
    puts("-- without the option");
    start(0);
    check("A connected", auth(A, 0) == 0 && join(A));
    only_there(A, 300);
    g_nlog = 0;
    for (i = 0; i < 62; ++i) {   /* a burst of 6 every 10 s, 5 minutes after A joined */
        refusals += auth(B, 0) == 1 && g_nout == 1;
        g_now += i % 6 == 5 ? 10000 : 100;
        from_phone(A, 4, 17, 0, 60);
    }
    check("62 tries of B: each refused with status 1, nobody deauthenticated", refusals == 62);
    check("A still connected, its keys and counters as they were", g_t.sta.state == 3 && !memcmp(g_t.sta.mac, A, 6) &&
          !g_left && g_t.sta.rx_bad_mic == 0);
    check("the line: the old text, then the address", !strcmp(g_log[0],
          "busy: keeping connected station, refusing another: 5a:00:00:00:00:0b"));
    check("a line per burst, not per try, with the number not said", logged(line) == 11 && g_nlog == 11 &&
          !strcmp(g_log[1], "busy: keeping connected station, refusing another: 5a:00:00:00:00:0b (5 more since the last "
                            "line)"));
    auth(C, 0);
    check("another station has a line of its own at once", g_nlog == 12 && strstr(g_log[11], "0c") != 0);
    check("no word of a handover", !logged("handover"));
}

static void test_idle_holder(void)
{
    unsigned char gone[6] = {0};
    puts("-- with the option: A only on the network");
    start(1);
    check("A connected", auth(A, 0) == 0 && join(A));
    only_there(A, 30);
    check("B asks 30 s after A connected: refused (A may still be starting its session)", auth(B, 0) == 1);
    only_there(A, 10);
    check("... at 40 s: refused", auth(B, 0) == 1 && g_t.sta.state == 3);
    only_there(A, 5);
    g_nlog = 0;
    check("... at 45 s: B gets the place", auth(B, gone) == 0 && g_t.sta.state == 1 && !memcmp(g_t.sta.mac, B, 6));
    check("A was deauthenticated and reported as gone", !memcmp(gone, A, 6) && g_left == 1);
    /* in: 9 mDNS, 23 RST, 2 of the handshake; out: 23 SYN, 2 of the handshake */
    check("one line with both addresses, how long unused, how little came", logged("handover") == 1 &&
          !strcmp(g_log[0], "handover: 5a:00:00:00:00:0b gets the place of 5a:00:00:00:00:0a: that one had no session for "
                            "45 s (connected for 45 s, 34 frames in, 25 out)"));
    /* A comes back at once, in the middle of B's handshake */
    g_now += 50;
    g_nlog = 0;
    check("A comes back at once: refused, B keeps its handshake", auth(A, 0) == 1 && g_nout == 1 &&
          g_t.sta.state == 1 && !memcmp(g_t.sta.mac, B, 6));
    check("... said so", logged("handover: refusing for now the one that gave its place away: 5a:00:00:00:00:0a") == 1);
    check("B connected", join(B));
    g_now += 29000;
    check("A after 29 s: refused", auth(A, 0) == 1);
    session(B, 4, 200, 5);
    check("A later, B in a session: refused as anyone", auth(A, 0) == 1 && g_t.sta.state == 3);
    g_now += 5000;
    check("... and again", auth(A, 0) == 1 && !memcmp(g_t.sta.mac, B, 6));
}

static void test_away(void)
{
    puts("-- the hold-off ends");
    start(1);
    auth(A, 0);
    join(A);
    only_there(A, 50);
    auth(B, 0);
    only_there(A, 3);
    check("B gets the place", auth(B, 0) == 0);
    sta_left(&g_t, 0, "gone");   /* B gives up */
    check("the place empty, A within 30 s: refused, it stays free for B", auth(A, 0) == 1 && !g_t.sta.state);
    check("C gets it", auth(C, 0) == 0);
    sta_left(&g_t, 0, "gone");
    g_now += AP_HANDOVER_AWAY_MS;
    check("A after 30 s: let in", auth(A, 0) == 0 && join(A));
}

static void test_retry(void)
{
    puts("-- with the option: B has to keep asking");
    start(1);
    auth(A, 0);
    join(A);
    only_there(A, 120);
    check("B's first try, A unused for 120 s: refused", auth(B, 0) == 1);
    g_now += 100;
    check("again 0.1 s later (the same burst): refused", auth(B, 0) == 1);
    g_now += 1800;
    check("1.9 s: refused", auth(B, 0) == 1);
    only_there(A, AP_HANDOVER_ASKING_MS / 1000 + 1);
    check("the next one after more than 180 s counts as a first try: refused", auth(B, 0) == 1);
    g_now += 1000;
    check("C's first try between: refused, B's count goes on", auth(C, 0) == 1);
    g_now += 1000;
    check("B 2 s after its first: gets the place", auth(B, 0) == 0 && !memcmp(g_t.sta.mac, B, 6));
}

/* a phone that is asked for Android Auto once per 90 s and tries for less than a second each time */
static void test_rare_bursts(void)
{
    unsigned i, refusals = 0;
    puts("-- with the option: a short burst every 90 s");
    start(1);
    auth(A, 0);
    join(A);
    only_there(A, 120);
    for (i = 0; i < 6; ++i) {
        refusals += auth(B, 0) == 1;
        g_now += 100;
    }
    check("the first burst: refused", refusals == 6);
    only_there(A, 90);
    check("the second one's first try: B gets the place", auth(B, 0) == 0);
}

static void test_session(int v)
{
    unsigned i, refusals = 0;
    char what[120];
    start(1);
    auth(A, 0);
    join(A);
    only_there(A, 40);
    for (i = 0; i < 60; ++i) {
        session(A, v, 10, 10);
        refusals += auth(B, 0) == 1;
    }
    snprintf(what, sizeof(what), "IPv%d session, 12 bytes each 10 s: B refused all 10 minutes, A never touched", v);
    check(what, refusals == 60 && g_t.sta.state == 3 && !memcmp(g_t.sta.mac, A, 6) && !g_left);
    only_there(A, 44);
    check("the session over for 44 s: still refused", auth(B, 0) == 1);
    only_there(A, 1);
    check("45 s: B gets the place", auth(B, 0) == 0 && g_left == 1);
}

static void test_one_way(void)
{
    unsigned i;
    puts("-- what is no session");
    start(1);
    auth(A, 0);
    join(A);
    for (i = 0; i < 50; ++i) {   /* a stream from before that nobody here answers any more */
        g_now += 1000;
        from_phone(A, 6, 6, 0x18, 300);
        to_phone(A, 6, 6, 0x14, 0);
        if (i == 40)
            auth(B, 0);
    }
    check("A sends to a connection that is gone, we answer with RST: B gets the place", auth(B, 0) == 0);
    start(1);
    auth(A, 0);
    join(A);
    for (i = 0; i < 50; ++i) {
        g_now += 1000;
        to_phone(A, 4, 6, 0x18, 300);
        from_phone(A, 4, 6, 0x10, 0);   /* padded to 46 bytes: no data in it */
        if (i == 40)
            auth(B, 0);
    }
    check("A only acknowledges, no data from it: B gets the place", auth(B, 0) == 0);
}

int main(void)
{
    test_off();
    test_idle_holder();
    test_away();
    test_retry();
    test_rare_bursts();
    puts("-- with the option: A in a session");
    test_session(4);
    test_session(6);
    test_one_way();
    check("frames did reach the stack", g_to_stack > 100);
    ap_free(&g_t);
    printf("%d checks: %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    return g_failed;
}
