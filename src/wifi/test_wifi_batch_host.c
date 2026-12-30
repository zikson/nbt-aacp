/* nbt_wifi host test: the frames of one USB transfer go to nbt_carplay together, and nothing else is held back. The
 * whole nbt_wifi.c with its threads (reading the stick, to and from nbt_carplay) between a pretend stick and a pretend
 * nbt_carplay on the real socket. The chip and the access point (wifi_ap.c) are pretended too: a frame's first letter
 * says what happens.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Build and run on a PC (Linux; M = Mbed TLS 3.6.7, its headers only; the FreeBSD headers as scripts/wifi_deps.py puts
 * them into src/wifi/rtwn/ of a copy of the sources):
 *   gcc -std=gnu99 -Wall -Wextra -pthread -Isrc/wifi -I$M/include src/wifi/test_wifi_batch_host.c \
 *       src/wifi/wifi_dhcp.c src/wifi/wifi_link.c src/wifi/wifi_conf.c -o test_batch && ./test_batch
 * Also with -fsanitize=thread.
 */
#include <endian.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#undef htole16
#undef htole32
#undef le16toh
#undef le32toh

static int t_signal(pthread_cond_t* c);
static int t_wait(pthread_cond_t* c, pthread_mutex_t* m);
static ssize_t t_send(int fd, const void* b, size_t n, int flags);
#define pthread_cond_signal(c) t_signal(c)
#define pthread_cond_wait(c, m) t_wait(c, m)
#define send(fd, b, n, flags) t_send(fd, b, n, flags)
#define main nbt_wifi_main
#include "nbt_wifi.c"
#undef pthread_cond_signal
#undef pthread_cond_wait
#undef send
#undef main

static int g_failed, g_checks;
static const char* g_stick_name;

static void check(const char* what, int ok)
{
    ++g_checks;
    printf("%s %s: %s\n", ok ? "ok  " : "FAIL", g_stick_name, what);
    if (!ok)
        g_failed = 1;
}

/* ---- between the threads: a gate they stop at, the transfers, link_writer()'s wake-ups and sends ---- */

static pthread_mutex_t x_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t x_c = PTHREAD_COND_INITIALIZER;
static int x_closed, x_at_gate;              /* the gate is closed; somebody waits there */
static int x_choked;                         /* nbt_carplay's socket takes nothing */
static int x_signals, x_sends, x_sleeps;     /* x_sleeps: link_writer() waits for a wake-up */
static int x_have, x_idle;                   /* a transfer waits for rx_thread; it has done them all */
static int x_last, x_end;                    /* the stick goes with this transfer; it has gone */
static unsigned char x_b[400 * 1024];        /* the transfer: frames, each after its length (2 bytes) */
static unsigned x_n;

static void x_wait(int ms)                   /* with x_m */
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += ms * 1000000L;
    t.tv_sec += t.tv_nsec / 1000000000L;
    t.tv_nsec %= 1000000000L;
    pthread_cond_timedwait(&x_c, &x_m, &t);
}

static void x_set(int* v, int to)
{
    pthread_mutex_lock(&x_m);
    *v = to;
    pthread_cond_broadcast(&x_c);
    pthread_mutex_unlock(&x_m);
}

static int x_get(int* v)
{
    int r;
    pthread_mutex_lock(&x_m);
    r = *v;
    pthread_mutex_unlock(&x_m);
    return r;
}

static int x_until(int* v)                   /* 2 s at most */
{
    const long long until = ms_now() + 2000;
    int r;
    pthread_mutex_lock(&x_m);
    while (!*v && ms_now() < until)
        x_wait(50);
    r = *v;
    pthread_mutex_unlock(&x_m);
    return r;
}

static void gate(void)
{
    pthread_mutex_lock(&x_m);
    if (x_closed) {
        x_at_gate = 1;
        pthread_cond_broadcast(&x_c);
        while (x_closed)
            x_wait(50);
        x_at_gate = 0;
    }
    pthread_mutex_unlock(&x_m);
}

static int t_signal(pthread_cond_t* c)
{
    pthread_mutex_lock(&x_m);
    ++x_signals;
    pthread_mutex_unlock(&x_m);
    return pthread_cond_signal(c);
}

static int t_wait(pthread_cond_t* c, pthread_mutex_t* m)
{
    int r;
    x_set(&x_sleeps, 1);                     /* m is held until it really waits: no wake-up is missed after this */
    r = pthread_cond_wait(c, m);
    x_set(&x_sleeps, 0);
    return r;
}

static ssize_t t_send(int fd, const void* b, size_t n, int flags)
{
    pthread_mutex_lock(&x_m);
    while (x_choked)
        x_wait(50);
    ++x_sends;
    pthread_mutex_unlock(&x_m);
    return send(fd, b, n, flags);
}

/* ---- the pretend stick ---- */

static int read_transfer(int ms)             /* 1: there is one, -1: the stick is gone */
{
    int r;
    pthread_mutex_lock(&x_m);
    if (!x_have && !x_end) {
        x_idle = 1;
        pthread_cond_broadcast(&x_c);
        x_wait(ms > 50 ? 50 : ms);
    }
    r = x_have ? 1 : x_end ? -1 : 0;
    x_have = 0;
    pthread_mutex_unlock(&x_m);
    return r;
}

/* RTL8821AU: nbt_wifi.c goes through the transfer itself */
int wusb_in(struct wusb* u, void* buf, unsigned n, unsigned ms)
{
    const int r = read_transfer((int)ms);
    (void)u;
    if (r <= 0)
        return r;
    if (x_n > n) {
        printf("FAIL a transfer of %u bytes\n", x_n);
        _exit(1);
    }
    memcpy(buf, x_b, x_n);
    return (int)x_n;
}
const uint8_t* rtwn_r21au_rx_next(struct rtwn_softc* sc, const uint8_t* b, int len, int* used, int* flen, int* rssi,
                                  int* c2h)
{
    (void)sc;
    (void)len;
    (void)rssi;
    (void)c2h;
    if (b[2] == '!') {                       /* a broken rest: *used stays 0 */
        *used = 0;
        return 0;
    }
    *flen = b[0] | b[1] << 8;
    *used = 2 + *flen;
    if (b[2] == 'P') {
        gate();
        return 0;
    }
    return b + 2;
}
/* RTL8812BU: rtw88_glue.c does */
int rtw88_nbt_rx(void (*frame)(const unsigned char* f, unsigned n, int hw))
{
    unsigned at;
    int k = 0;
    const int r = read_transfer(500);
    if (r <= 0)
        return r;
    for (at = 0; at < x_n; at += 2u + (x_b[at] | (unsigned)x_b[at + 1] << 8), ++k)
        if (x_b[at + 2] == 'P')
            gate();
        else
            frame(x_b + at + 2, x_b[at] | (unsigned)x_b[at + 1] << 8, 1);
    return x_last ? -1 : k;
}
int wusb_out(struct wusb* u, unsigned i, const void* b, unsigned n, unsigned ms)
{
    (void)u; (void)i; (void)b; (void)n; (void)ms;
    gate();
    return 0;
}
int rtw88_nbt_tx(const unsigned char* f, unsigned n, int hw) { (void)f; (void)n; (void)hw; gate(); return 0; }

/* ---- the pretend access point ---- */

void ap_rx_ex(struct ap* ap, const unsigned char* f, unsigned n, int hw)
{
    (void)hw;
    if (f[0] == 'D')                         /* data: its Ethernet frame */
        ap_to_stack(0, f + 1, n - 1);
    else if (f[0] == 'L')                    /* the station leaves */
        ap_event(0, AP_LEFT, ap->sta.mac, 8);
    else if (f[0] == 'S')                    /* something is sent for it: the stick stops at the gate */
        ap_send(0, f, n, 0, 0, 0, 0);
    else if (f[0] == 'G')                    /* a frame that takes long: stops at the gate */
        gate();
}

/* ---- not used here ---- */

int ap_init(struct ap* ap, const struct ap_cfg* c, const struct ap_io* io) { (void)ap; (void)c; (void)io; return -1; }
void ap_free(struct ap* ap) { (void)ap; }
unsigned ap_beacon(struct ap* ap, unsigned char* o, unsigned n) { (void)ap; (void)o; (void)n; return 0; }
void ap_from_stack(struct ap* ap, const unsigned char* e, unsigned n) { (void)ap; (void)e; (void)n; }
void ap_ba_tick(struct ap* ap) { (void)ap; }
void ap_tick(struct ap* ap) { (void)ap; }
void ap_deauth(struct ap* ap, unsigned r) { (void)ap; (void)r; }
void ap_keep(struct ap* ap, long long ms) { (void)ap; (void)ms; }
int rtwn_r21au_attach(struct rtwn_softc* sc) { (void)sc; return -1; }
int rtwn_r21au_init(struct rtwn_softc* sc, struct ieee80211_channel* c) { (void)sc; (void)c; return -1; }
int rtwn_r21au_run_ap(struct rtwn_softc* sc, const uint8_t b[6], uint16_t i) { (void)sc; (void)b; (void)i; return -1; }
int rtwn_r21au_beacon(struct rtwn_softc* sc, const uint8_t* f, int n, int g)
{
    (void)sc; (void)f; (void)n; (void)g;
    return -1;
}
void rtwn_r21au_beacon_enable(struct rtwn_softc* sc, int on) { (void)sc; (void)on; }
void rtwn_r21au_stop(struct rtwn_softc* sc) { (void)sc; }
void rtwn_r21au_media_status(struct rtwn_softc* sc, int id, int c) { (void)sc; (void)id; (void)c; }
void rtwn_r21au_tx_desc(struct rtwn_softc* sc, uint8_t* d, int n, int m, int g, uint8_t r, int s)
{
    (void)sc; (void)d; (void)n; (void)m; (void)g; (void)r; (void)s;
}
int rtwn_r21au_tx_desc_ccmp(struct rtwn_softc* sc, uint8_t* d) { (void)sc; (void)d; return -1; }
int rtwn_r21au_rx_decrypted(const uint8_t* d) { (void)d; return 0; }
int rtwn_r21au_key_set(struct rtwn_softc* sc, const uint8_t m[6], const uint8_t k[16])
{
    (void)sc; (void)m; (void)k;
    return -1;
}
int rtwn_r21au_key_del(struct rtwn_softc* sc, int now) { (void)sc; (void)now; return 0; }
int rtw88_nbt_start(struct wusb* u, const unsigned char* fw, unsigned n, unsigned ch, const char* c, unsigned char m[6])
{
    (void)u; (void)fw; (void)n; (void)ch; (void)c; (void)m;
    return -1;
}
int rtw88_nbt_beacon(const unsigned char* b, unsigned n) { (void)b; (void)n; return -1; }
void rtw88_nbt_beacon_enable(int on) { (void)on; }
void rtw88_nbt_sta(const struct ap_sta* s, int joined) { (void)s; (void)joined; }
int rtw88_nbt_set_keys(const unsigned char tk[16], const unsigned char gtk[16]) { (void)tk; (void)gtk; return -1; }
void rtw88_nbt_stats(int* dbm, unsigned* rate, unsigned* failed) { *dbm = 0; *rate = *failed = 0; }
void rtw88_nbt_stop(void) {}
int onboard_present(void) { return 0; }
int onboard_start(const struct wifi_conf* c, unsigned char m[6], unsigned* ch)
{
    (void)c; (void)m; (void)ch;
    return -1;
}
void onboard_stop(void) {}
int onboard_read(void (*frame)(const unsigned char* f, unsigned n)) { (void)frame; return -1; }
int onboard_write(const unsigned char* f, unsigned n) { (void)f; (void)n; return -1; }
unsigned long long onboard_dropped(void) { return 0; }
void onboard_stations(void) {}
int wusb_start(void) { return -1; }
void wusb_stop(void) {}
const struct wusb_id* wusb_present(void) { return 0; }
struct wusb* wusb_open(void) { return 0; }
int wusb_close(struct wusb* u) { (void)u; return 0; }
int wusb_gone(const struct wusb* u) { (void)u; return 0; }
int wusb_wedged(const struct wusb* u) { (void)u; return 0; }
unsigned wusb_nout(const struct wusb* u) { (void)u; return 3; }
int wusb_reg(struct wusb* u, int in, unsigned a, void* b, unsigned n)
{
    (void)u; (void)in; (void)a; (void)b; (void)n;
    return ENXIO;
}
void wusb_spin_us(unsigned us) { (void)us; }
int mbedtls_sha256(const unsigned char* in, size_t n, unsigned char* out, int is224)
{
    (void)in; (void)n; (void)out; (void)is224;
    return -1;
}

/* ---- the pretend nbt_carplay: the readers' loop of cp_wifi.c and aa_wifi.c, one record at a time ---- */

static int c_fd = -1;
static struct wl_reader c_r;
static unsigned char c_b[16384], c_p[WL_MAX];
static unsigned c_n, c_at, c_type, c_len;

static int next_record(int ms)               /* 1: c_type, c_p, c_len; 0: none within ms */
{
    const unsigned char* p;
    for (;;) {
        struct pollfd f;
        ssize_t n;
        const int got = wl_next(&c_r, &c_type, &p, &c_len);
        if (got == 1) {
            memcpy(c_p, p, c_len);
            return 1;
        }
        if (got < 0)
            return 0;
        if (c_at < c_n) {
            c_at += wl_feed(&c_r, c_b + c_at, c_n - c_at);
            continue;
        }
        f.fd = c_fd;
        f.events = POLLIN;
        if (poll(&f, 1, ms) <= 0 || (n = recv(c_fd, c_b, sizeof(c_b), 0)) <= 0)
            return 0;
        c_n = (unsigned)n;
        c_at = 0;
    }
}

static int connect_carplay(void)
{
    struct sockaddr_un a;
    unsigned char h[64];
    unsigned k, i;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof(a.sun_path), "%s", g_socket);
    c_n = c_at = 0;
    wl_init(&c_r);
    for (i = 0; i < 100; ++i) {
        c_fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (!connect(c_fd, (struct sockaddr*)&a, sizeof(a)))
            break;
        close(c_fd);
        usleep(20000);
    }
    k = wl_put(h, sizeof(h), WL_HELLO, WIFI_LINK_HELLO, (unsigned)strlen(WIFI_LINK_HELLO));
    if (i == 100 || write(c_fd, h, k) != (ssize_t)k || !next_record(2000) || c_type != WL_HELLO)
        return -1;
    for (i = 0, k = 0; i < 100 && !k; ++i) {
        pthread_mutex_lock(&g_link_m);
        k = g_client >= 0;
        pthread_mutex_unlock(&g_link_m);
        usleep(20000);
    }
    return k ? 0 : -1;
}

/* ---- the transfers ---- */

static unsigned g_seq;                       /* of the data frames */

static unsigned size_of(unsigned seq) { return seq % 7 == 3 ? 60 : 1514 - seq % 5; }

static void data_make(unsigned char* e, unsigned seq)
{
    unsigned i;
    for (i = 0; i < size_of(seq); ++i)
        e[i] = (unsigned char)(seq * 31 + i);
    memcpy(e + 12, "\x08\x00", 2);
    memcpy(e + 14, &seq, 4);
}

static void put(char kind)
{
    unsigned char* f = x_b + x_n + 2;
    unsigned n = 80;
    f[0] = (unsigned char)kind;
    if (kind == 'D') {
        n = 1 + size_of(g_seq);
        data_make(f + 1, g_seq++);
    } else
        memset(f + 1, 0x55, n - 1);
    x_b[x_n] = (unsigned char)n;
    x_b[x_n + 1] = (unsigned char)(n >> 8);
    x_n += 2 + n;
}

/* nothing left over from the check before, link_writer() sleeps */
static void fresh(void)
{
    x_set(&x_closed, 0);
    x_until(&x_idle);
    pthread_mutex_lock(&g_link_m);
    if (g_lq_n)
        pthread_cond_signal(&g_lq_c);
    pthread_mutex_unlock(&g_link_m);
    while (next_record(20)) {
    }
    x_until(&x_sleeps);
}

static void give(const char* kinds)          /* a transfer with these frames; the one before is done */
{
    x_until(&x_idle);
    pthread_mutex_lock(&x_m);
    for (x_n = 0; *kinds; ++kinds)
        put(*kinds);
    x_signals = x_sends = x_idle = 0;
    x_have = 1;
    pthread_cond_broadcast(&x_c);
    pthread_mutex_unlock(&x_m);
}

static int is_data(unsigned seq)             /* the record next_record() got */
{
    unsigned char e[1600];
    data_make(e, seq);
    return c_type == WL_FRAME_TO_STACK && c_len == size_of(seq) && !memcmp(c_p, e, c_len);
}

static int comes(unsigned from, unsigned n)  /* these data frames, in this order */
{
    for (; n; --n, ++from)
        if (!next_record(2000) || !is_data(from))
            return 0;
    return 1;
}

static int comes_other(unsigned type) { return next_record(2000) && c_type == type; }

/* ---- the reading thread of a run ---- */

static pthread_t g_rx;

static void rx_start(int rtw88)
{
    g_rtw88 = rtw88;
    g_stick_name = rtw88 ? "RTL8812BU" : "RTL8821AU";
    x_last = x_end = x_idle = 0;
    g_rx_run = 1;
    pthread_create(&g_rx, 0, rx_thread, 0);
}

static void rx_stop(void)
{
    x_until(&x_idle);
    x_set(&x_end, 1);
    pthread_join(g_rx, 0);
}

static void small_ones(void)
{
    static const unsigned char lease[10] = {2, 0, 0, 0, 0, 9, 192, 168, 105, 10};
    unsigned s, i;
    int ok;

    fresh();
    s = g_seq;
    give("DDDDDD");
    ok = comes(s, 6) && x_until(&x_idle);
    check("the 6 frames of a transfer come, whole and in order", ok);
    printf("     %d wake-ups, %d sends\n", x_get(&x_signals), x_get(&x_sends));
    check("one wake-up and one send for them", x_get(&x_signals) == 1 && x_get(&x_sends) == 1);

    fresh();
    s = g_seq;
    give("MDM");
    ok = comes(s, 1) && x_until(&x_idle);
    check("a single frame comes at once, with one wake-up", ok && x_get(&x_signals) == 1);

    fresh();
    give("MM");
    x_until(&x_idle);
    check("no wake-up for a transfer with nothing for nbt_carplay", x_get(&x_signals) == 0);

    fresh();
    for (i = 0, ok = 1; i < 20; ++i) {
        x_until(&x_sleeps);
        s = g_seq;
        give("DDDDD");
        ok = ok && comes(s, 5) && x_until(&x_idle) && x_get(&x_signals) == 1;
    }
    check("20 transfers of 5 frames: one wake-up each", ok);

    /* the frames of a transfer under way wait for its end, a record of another thread's does not */
    fresh();
    s = g_seq;
    x_set(&x_closed, 1);
    give("DDGD");
    ok = x_until(&x_at_gate) && !next_record(100);
    check("no wake-up before the transfer's end", ok && x_get(&x_signals) == 0);
    link_send(WL_LEASE, lease, sizeof(lease));
    ok = comes(s, 2) && comes_other(WL_LEASE) && !memcmp(c_p, lease, sizeof(lease)) && x_get(&x_at_gate);
    check("another thread's record goes out in the middle of a transfer, after the frames before it", ok);
    x_set(&x_closed, 0);
    check("... and the rest of the transfer after it", comes(s + 2, 1));

    fresh();
    s = g_seq;
    x_set(&x_closed, 1);
    give("DDLGD");
    ok = x_until(&x_at_gate) && comes(s, 2) && comes_other(WL_STA_LEFT) && x_get(&x_at_gate);
    x_set(&x_closed, 0);
    check("the station's leaving within a transfer goes out at once", ok && comes(s + 2, 1));

    /* what makes the reading thread wait in the middle of a transfer does not keep the frames before it */
    fresh();
    s = g_seq;
    x_set(&x_closed, 1);
    give("DDSD");
    ok = x_until(&x_at_gate) && comes(s, 2) && x_get(&x_at_gate);
    x_set(&x_closed, 0);
    check("an answer through the stick: the frames before it go first", ok && comes(s + 2, 1));

    fresh();
    s = g_seq;
    x_set(&x_closed, 1);
    give("DDPD");
    ok = x_until(&x_at_gate);
    pthread_mutex_lock(&g_ap_m);             /* nbt_carplay's frames on their way to the stick */
    x_set(&x_closed, 0);
    ok = ok && comes(s, 2);
    pthread_mutex_unlock(&g_ap_m);
    check("another thread at the stick: the frames before it go first", ok && comes(s + 2, 1));

    /* ap_tick() and ap_ba_tick() in run()'s loop: frames that waited for a missing one */
    fresh();
    x_set(&x_signals, 0);
    {
        unsigned char e[1600];
        s = g_seq++;
        data_make(e, s);
        pthread_mutex_lock(&g_ap_m);
        ap_to_stack(0, e, size_of(s));
        pthread_mutex_unlock(&g_ap_m);
    }
    check("a frame of another thread's wakes at once", x_get(&x_signals) == 1 && comes(s, 1));

    if (!g_rtw88) {
        fresh();
        s = g_seq;
        give("DDD!D");
        check("a transfer with a broken rest: the frames before it come", comes(s, 3) && !next_record(100));
    } else {
        char many[103];
        memset(many, 'D', 100);
        strcpy(many + 100, "GD");
        fresh();
        s = g_seq;
        x_set(&x_closed, 1);
        give(many);
        ok = x_until(&x_at_gate) && comes(s, 1) && x_get(&x_at_gate);
        x_set(&x_closed, 0);
        check("a quarter of the ring full: woken before the transfer's end", ok);
        check("... and all of them come", comes(s + 1, 100));
    }
}

/* the stick goes with its last frames; the program ends */
static void last_ones(void)
{
    const unsigned s = g_seq;
    long long t;
    fresh();
    x_last = 1;
    give("DDD");
    pthread_join(g_rx, 0);
    t = ms_now();
    link_flush();
    t = ms_now() - t;
    check("the stick goes with frames in its last transfer: they come", comes(s, 3) && t < 400);
}

/* ---- many of them, with the ring full for a while ---- */

static int f_done;                           /* everything has been queued */
static unsigned f_frames, f_leases, f_wrong;

static void* flow_reader(void* arg)
{
    unsigned last_frame = 0, last_lease = 0, seq;
    (void)arg;
    for (;;) {
        if (!next_record(200)) {
            if (x_get(&f_done))
                return 0;
            continue;
        }
        if (c_type == WL_LEASE) {
            memcpy(&seq, c_p, 4);
            f_wrong += c_len != 10 || seq <= last_lease;
            last_lease = seq;
            ++f_leases;
        } else {
            memcpy(&seq, c_p + 14, 4);
            f_wrong += !is_data(seq) || (f_frames && seq <= last_frame);
            last_frame = seq;
            ++f_frames;
        }
    }
}

static void* flow_other(void* arg)           /* another thread's records in between */
{
    unsigned char b[10] = {0};
    unsigned i;
    (void)arg;
    for (i = 1; i <= 300; ++i) {
        memcpy(b, &i, 4);
        link_send(WL_LEASE, b, sizeof(b));
        usleep(1000);
    }
    return 0;
}

static void flow(void)
{
    const unsigned from = g_seq;
    unsigned i, dropped;
    pthread_t r, o;
    fresh();
    pthread_mutex_lock(&g_link_m);
    g_lq_dropped = 0;
    pthread_mutex_unlock(&g_link_m);
    f_frames = f_leases = f_wrong = 0;
    x_set(&f_done, 0);
    x_set(&x_choked, 1);
    pthread_create(&r, 0, flow_reader, 0);
    pthread_create(&o, 0, flow_other, 0);
    for (i = 0; i < 1500; ++i) {
        char k[8] = "DDDDDD";
        k[1 + i * 7 % 6] = 0;
        give(k);
        if (i == 200)
            x_set(&x_choked, 0);             /* more than the ring holds have come by now */
    }
    x_until(&x_idle);
    pthread_join(o, 0);
    x_set(&f_done, 1);
    pthread_join(r, 0);
    pthread_mutex_lock(&g_link_m);
    dropped = g_lq_dropped;
    i = g_lq_n;
    pthread_mutex_unlock(&g_link_m);
    printf("     %u frames: %u came, %u dropped with the ring full; %u other records\n", g_seq - from, f_frames,
           dropped, f_leases);
    check("a full ring: frames were dropped, the other records all came", dropped > 0 && f_leases == 300);
    check("every frame came or was counted as dropped, whole and in order, none stays behind",
          f_frames + dropped == g_seq - from && !f_wrong && !i);
}

static void on_alarm(int s)
{
    static const char m[] = "FAIL it hangs\n";
    (void)s;
    if (write(1, m, sizeof(m) - 1) < 0)
        _exit(2);
    _exit(1);
}

int main(void)
{
    static char path[64];
    pthread_t lt, lw;
    int k;
    setvbuf(stdout, 0, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGALRM, on_alarm);
    alarm(90);
    snprintf(path, sizeof(path), "/tmp/nbt-wifi-batch-%ld.sock", (long)getpid());
    g_socket = path;
    if (pthread_create(&lw, 0, link_writer, 0) || pthread_create(&lt, 0, link_thread, 0) || connect_carplay()) {
        puts("FAIL the socket");
        return 1;
    }
    for (k = 0; k < 2; ++k) {
        rx_start(k);
        small_ones();
        if (k)
            last_ones();
        else
            rx_stop();
    }
    for (k = 0; k < 2; ++k) {
        rx_start(k);
        flow();
        if (k) {   /* nbt_carplay goes and comes again */
            unsigned s, i;
            close(c_fd);
            for (i = 0; i < 100; ++i) {
                int gone;
                pthread_mutex_lock(&g_link_m);
                gone = g_client < 0;
                pthread_mutex_unlock(&g_link_m);
                if (gone)
                    break;
                usleep(20000);
            }
            give("DDD");
            x_until(&x_idle);
            check("nothing is kept while nbt_carplay is away", x_get(&x_signals) == 0);
            i = (unsigned)connect_carplay();
            s = g_seq;
            give("DD");
            check("it comes again: the next frames", !i && comes(s, 2));
        }
        rx_stop();
    }
    unlink(path);
    printf("%d checks: %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    fflush(stdout);
    _exit(g_failed);                         /* the two threads of the socket still run */
}
