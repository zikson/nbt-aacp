/* Automatic Wireless Android Auto trigger over NBT's stock WICOME Bluetooth stack.
 *
 * Protocol verified live on HU_NBT (QNX 6.5, librmssservice.so / libbssservice.so):
 *   1. open("/dev/scp_pss", O_RDWR) opens a dedicated GCFRouter sub-channel (no dup() support).
 *   2. CTRL REGS -> CTRL REGA (required for RESP/EVNT routing) -> CTRL REGF.
 *   3. BSS_GAP_RegisterEvents event_list={'BSS_GAP_SERVICE_REQUEST'} ;
 *   4. BSS_GAP_SppUuidRegister name='AAW' uuidReg='4de17a00-52cb-11e6-bdf4-0800200c9a66'
 *      uuidCon='' type=DevB ;  (publishes 128-bit SDP record + opens RFCOMM server channel)
 *   5. On EVNT BSS_GAP_SERVICE_REQUEST for service='AAW', immediately reply with
 *      BSS_USPP_Connect instance='AA1' address='<phone>' uuid='4de17a00-...' ;
 *      which accepts the RFCOMM channel and creates /dev/AA1.
 *   6. Over /dev/AA1 (framing: uint16 BE length, uint16 BE msg_id, protobuf payload):
 *        HU -> Phone: WifiStartRequest (msg_id=1: ip_address, port)
 *        Phone -> HU: WifiInfoRequest  (msg_id=2)
 *        HU -> Phone: WifiInfoResponse (msg_id=3: ssid, key, bssid, WPA2_PERSONAL=8, STATIC=0)
 *        Phone -> HU: WifiStartResponse (msg_id=7) / WifiConnectStatus (msg_id=6)
 *   7. On stop: BSS_USPP_Disconnect + BSS_GAP_SppUuidDeregister + close(/dev/scp_pss).
 *
 * The iPhone's iAP channel over the same stack (2026-12-22, not car-tested), so BTAS_IAP need not be coded: what BMW's
 * Connectivity does with the coding, done by us. The iAP UUID is registered as a service the car connects out to (DevA,
 * uuidCon; next to the one DevB of Android Auto); while nbt_carplay waits (NBT_BT_WAIT) every phone that is ticked and
 * connected to the car is asked for it: BSS_USPP_Connect instance='IAP1', which makes /dev/IAP1 (nbt_iapgate and
 * cp_bt.c as before). Not one that has asked for Android Auto's service once, which no iPhone does: its tick's file
 * says so from then on (nbt_devices.h). Another phone without iAP fails the search and is asked again ever more rarely.
 * With the coding, Connectivity has the UUID registered (BSS_GAP_ERROR_DEFAULT): the channel is left to it.
 *
 * Which program runs (native_service): nbt_carplay waits; a ticked phone that asks for Android Auto's service while it
 * waits is answered at once, and NBT_AA_PHONE says so: native_service then runs Android Auto in its place while the
 * phone joins the Wi-Fi. A running session is left alone. BSS_GAP_Close is never sent (it would end the car's
 * Bluetooth). A restart of the car's Bluetooth forgets the registrations: made again every 30 s, an error when there.
 *
 * A phone that is connected already asks for Android Auto only when the service is registered anew (car 2026-12-22: it
 * asked once, did not get on the Wi-Fi, status -11, and came back over Bluetooth three times without asking; it asked
 * after nbt_btlink was started again). So while a phone is waited for and no link is open, the service is taken out and
 * registered again every 30 s; the iPhone's stays. After a connect that failed, or a phone that left without a word, that
 * comes after 1.5 s, three times at most: the first connect failed in 3 of 6 starts of an F10 (2026-12-30).
 *
 * The phone is often there before iDrive is ready, and before that no program of ours may show a picture. A request that
 * waited for it failed when it was answered at last (car 2026-12-30, both starts that had one). So while the car starts
 * and wireless is what comes (NBT_BTLINK_EARLY, native_service) the phone's request is taken at once, and its link stays
 * open with nothing said until nbt_btlink is active; only then is the phone told where to go.
 *
 * Settings > Connections > Wireless (owner 2026-12-21, nbt_devices.h): only for a phone that is ticked there
 * (bt/<addr>.on); another phone's request gets no answer (aa_bt_allowed).
 *
 * Privacy: phone Bluetooth names, MAC addresses, and Wi-Fi passphrases are never logged.
 *
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 */
#include "aa_bt.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../wifi/wifi_link.h"
#include "nbt_devices.h"

#define AA_BT_SCP_PATH "/dev/scp_pss"
#define AA_BT_CLIENT   "AAWifi"
#define AA_BT_SERVICE  "AAW"
#define AA_BT_INSTANCE "AA1"
#define AA_BT_DEV_PATH "/dev/" AA_BT_INSTANCE
#define AA_BT_UUID     "4de17a00-52cb-11e6-bdf4-0800200c9a66"

/* our own name for the iPhone's service, not Connectivity's "IAP": an error for the UUID then means that it is there
 * under Connectivity's name, once ours (left by a run that was killed) is deregistered */
#define IAP_SERVICE    "NBTIAP"
#define IAP_INSTANCE   "IAP1"
#define IAP_UUID       "00000000-deca-fade-deca-deafdecacafe"
#ifndef IAP_DEV_PATH
#define IAP_DEV_PATH   "/dev/" IAP_INSTANCE
#endif
#ifndef NBT_BT_WAIT
#define NBT_BT_WAIT    "/fs/ram3/nbt-cp-bt-wait"   /* BT_WAIT_FLAG (cp.h): nbt_carplay waits for a phone */
#endif
#ifndef AA_BT_PHONE_FILE
#define AA_BT_PHONE_FILE NBT_AA_PHONE
#endif
#ifndef AA_BT_ACTIVE_FILE
#define AA_BT_ACTIVE_FILE NBT_BTLINK_ACTIVE
#endif
#ifndef AA_BT_EARLY_FILE
#define AA_BT_EARLY_FILE NBT_BTLINK_EARLY
#endif

#define AA_BT_MSG_WIFI_START_REQUEST  1
#define AA_BT_MSG_WIFI_INFO_REQUEST   2
#define AA_BT_MSG_WIFI_INFO_RESPONSE  3
#define AA_BT_MSG_WIFI_CONNECT_STATUS 6
#define AA_BT_MSG_WIFI_START_RESPONSE 7

#ifndef AA_BT_RENEW_MS
#define AA_BT_RENEW_MS 30000   /* the registrations again; after a link of Android Auto's, from its end */
#endif
#ifndef AA_BT_FIRST_RENEW_MS
#define AA_BT_FIRST_RENEW_MS (AA_BT_RENEW_MS < 4000 ? AA_BT_RENEW_MS : 4000)
#endif

/* A connect that failed: the phone asks again only once the service is made anew, so that comes soon, this often in a
 * row, then at the old pace. Not at once: the stack is still done with the request */
#ifndef AA_BT_RETRY_MS
#define AA_BT_RETRY_MS 1500
#endif
#define AA_BT_RETRIES 3

#define AA_BT_SECURITY_WPA2_PERSONAL 8
#define AA_BT_AP_TYPE_STATIC         0

static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_tx_m = PTHREAD_MUTEX_INITIALIZER;
static struct wl_up g_up;
static unsigned short g_port = 5277;
static volatile int g_stop;
static volatile int g_done;                /* bt_thread is over */
static int g_started;
static pthread_t g_bt_thread;

static int g_scp_fd = -1;
static int g_uspp_handle = -1;
static volatile int g_worker_running;
static volatile int g_need_disconnect;

/* under g_m */
static volatile int g_ready;              /* registered: aa_bt_tick() may send */
static int g_iap_ours;                    /* 1 ours, 2 Connectivity's (coded), 0 not registered */
static int g_iap_handle = -1;
static long long g_iap_up_at;
static int g_iap_call = -1, g_aa_call = -1, g_aa_reg_call = -1, g_iap_reg_call = -1;   /* awaited answers, -1 none */
static int g_aa_dereg_call = -1;          /* the service is being renewed */
static int g_aa_fails;                    /* connects that failed in a row; 0 once the phone has said something */
static long long g_aa_fail_at;
static volatile int g_aa_silent;          /* the link ended before the phone had said anything */
static int g_aa_retry;                    /* aa_failed(): the service is to be made anew, passive or not */
static int g_aa_early;                    /* g_aa_call went out while the car starts */
static long long g_aa_off_at;             /* when Android Auto's link was let go */
static int g_renewed;
static long long g_reg_sent;              /* when aa_bt_tick() last sent its registrations */
/* A connect goes out only right after its service was taken out, registered and answered without an error. WICOME's
 * handler of BSS_USPP_Connect reads past its table of 9 when the call's UUID is not registered there (car 2026-12-22:
 * scp ended with SIGSEGV in it on our call for an iPhone's iAP, and the head unit restarted), and "the name exists
 * already" to a register is answered from another table. What stays: a stack that loses the UUID between that answer
 * and the connect. One at a time. */
static struct prep {
    int kind;                             /* 0 none, 1 the iPhone's iAP, 2 Android Auto's */
    int step;                             /* 1 the deregister is awaited, 2 the register */
    int call;
    long long at;
    char address[64];
} g_prep;
static char g_said_iap[48] = "-", g_said_aa[48] = "-";   /* the last answer to a renewal that was logged */
static long long g_iap_call_at, g_aa_call_at, g_aa_ok_at;
static volatile int g_was_active;
static long long g_no_req_since;          /* when active && up && waits first saw a ticked connected phone */
static int g_no_req_logged;
static volatile int g_iap_due;            /* active now: bt_thread registers the iPhone's service */
static int g_aa_again;                    /* active now: the service renewed at once, a connected phone asks then */
static long long g_run_at;                /* bt_run() opened its connection */
static int g_aa_req_seen;                 /* a ticked phone asked for AAW while connected */
static char g_iap_address[64];            /* the phone g_iap_call is for */
static char g_aa_hex[13];                 /* the phone aa_accept() connected, as 12 hex digits; "" = not understood */
static char g_request[64];                /* a phone's request while the programs change over: its address, */
static long long g_request_at;            /* and since when */
static long long g_held_log_at;           /* when AA_BT_SERVICE_REQUEST_HELD was last printed */
static long long g_list_next, g_list_sent, g_reg_next, g_reclaim_next;
static int g_list_bad;                    /* device lists asked for in a row that did not help */
static struct ask {
    char address[64];
    int fails, seen;
    long long next;
} g_asks[16];

static void aa_failed(const char* why);
static void gcf_wake(void);
static void service_request(const char* buf);
static struct ask* ask_of(const char* address);

#define AA_BT_END_MS 3500   /* for the whole end; native_service kills nbt_btlink 5 s after its SIGTERM */

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* a line of the log with the seconds since the head unit's start in front, as native.log and wifi.log have them */
static void say(const char* format, ...) __attribute__((format(printf, 1, 2)));
static void say(const char* format, ...)
{
    const long long t = now_ms();
    char line[640];
    va_list a;
    va_start(a, format);
    vsnprintf(line, sizeof(line), format, a);
    va_end(a);
    printf("%lld.%03lld %s", t / 1000, t % 1000, line);   /* in one go: two threads write here */
}

/* ---- Minimal protobuf for Wireless AA RFCOMM ---- */

static size_t pb_varint(unsigned char* out, size_t cap, uint64_t v)
{
    size_t n = 0;
    while (v >= 0x80u) {
        if (n >= cap)
            return 0;
        out[n++] = (unsigned char)((v & 0x7Fu) | 0x80u);
        v >>= 7;
    }
    if (n >= cap)
        return 0;
    out[n++] = (unsigned char)v;
    return n;
}

static size_t pb_field_varint(unsigned char* out, size_t cap, unsigned field, uint64_t v)
{
    const size_t n1 = pb_varint(out, cap, ((uint64_t)field << 3) | 0u);
    size_t n2;
    if (!n1)
        return 0;
    n2 = pb_varint(out + n1, cap - n1, v);
    return n2 ? n1 + n2 : 0;
}

static size_t pb_field_string(unsigned char* out, size_t cap, unsigned field, const char* s)
{
    const size_t slen = strlen(s);
    const size_t n1 = pb_varint(out, cap, ((uint64_t)field << 3) | 2u);
    size_t n2;
    if (!n1)
        return 0;
    n2 = pb_varint(out + n1, cap - n1, (uint64_t)slen);
    if (!n2 || n1 + n2 + slen > cap)
        return 0;
    memcpy(out + n1 + n2, s, slen);
    return n1 + n2 + slen;
}

/* the varint field of a message: 0, -1 not there */
static int pb_get_varint(const unsigned char* p, size_t len, unsigned field, unsigned long long* v)
{
    const unsigned char* const e = p + len;
    while (p < e) {
        unsigned long long x[2] = {0, 0};
        int i;
        for (i = 0; i < 2; ++i) {   /* the tag, then the value or the length */
            unsigned shift = 0;
            for (;; shift += 7) {
                if (p >= e || shift > 63)
                    return -1;
                x[i] |= (unsigned long long)(*p & 0x7fu) << shift;
                if (!(*p++ & 0x80u))
                    break;
            }
            if (!i && (x[0] & 7) != 0 && (x[0] & 7) != 2)
                return -1;
        }
        if ((x[0] & 7) == 2) {
            if (x[1] > (unsigned long long)(e - p))
                return -1;
            p += x[1];
        } else if (x[0] >> 3 == field) {
            *v = x[1];
            return 0;
        }
    }
    return -1;
}

static size_t wrap_frame(unsigned char* out, size_t cap, unsigned short msg_id, const unsigned char* pb, size_t plen)
{
    if (plen > 0xFFFFu || plen + 4 > cap)
        return 0;
    out[0] = (unsigned char)(plen >> 8);
    out[1] = (unsigned char)(plen & 0xFFu);
    out[2] = (unsigned char)(msg_id >> 8);
    out[3] = (unsigned char)(msg_id & 0xFFu);
    if (plen > 0)
        memcpy(out + 4, pb, plen);
    return plen + 4;
}

static size_t encode_start_request(unsigned char* out, size_t cap, const unsigned char ip[4], unsigned short port)
{
    unsigned char pb[64];
    char ip_str[20];
    size_t n = 0, k;

    snprintf(ip_str, sizeof(ip_str), "%u.%u.%u.%u", (unsigned)ip[0], (unsigned)ip[1], (unsigned)ip[2], (unsigned)ip[3]);
    if (!(k = pb_field_string(pb + n, sizeof(pb) - n, 1, ip_str)))
        return 0;
    n += k;
    if (!(k = pb_field_varint(pb + n, sizeof(pb) - n, 2, (uint64_t)port)))
        return 0;
    n += k;
    return wrap_frame(out, cap, AA_BT_MSG_WIFI_START_REQUEST, pb, n);
}

static size_t encode_info_response(unsigned char* out, size_t cap, const struct wl_up* up)
{
    unsigned char pb[256];
    char bssid_str[20];
    size_t n = 0, k;

    if (!up->ssid[0] || !up->passphrase[0])
        return 0;
    snprintf(bssid_str, sizeof(bssid_str), "%02X:%02X:%02X:%02X:%02X:%02X", (unsigned)up->bssid[0],
             (unsigned)up->bssid[1], (unsigned)up->bssid[2], (unsigned)up->bssid[3], (unsigned)up->bssid[4],
             (unsigned)up->bssid[5]);

    if (!(k = pb_field_string(pb + n, sizeof(pb) - n, 1, up->ssid)))
        return 0;
    n += k;
    if (!(k = pb_field_string(pb + n, sizeof(pb) - n, 2, up->passphrase)))
        return 0;
    n += k;
    if (!(k = pb_field_string(pb + n, sizeof(pb) - n, 3, bssid_str)))
        return 0;
    n += k;
    if (!(k = pb_field_varint(pb + n, sizeof(pb) - n, 4, AA_BT_SECURITY_WPA2_PERSONAL)))
        return 0;
    n += k;
    if (!(k = pb_field_varint(pb + n, sizeof(pb) - n, 5, AA_BT_AP_TYPE_STATIC)))
        return 0;
    n += k;
    return wrap_frame(out, cap, AA_BT_MSG_WIFI_INFO_RESPONSE, pb, n);
}

/* ---- Plain-text GCF helpers ---- */

static const char* gcf_find_key(const char* msg, const char* pat)
{
    const char* p = msg;
    const size_t plen = strlen(pat);
    while ((p = strstr(p, pat)) != NULL) {
        if (p == msg || p[-1] == ' ' || p[-1] == '\t' || p[-1] == ';')
            return p + plen;
        ++p;
    }
    return NULL;
}

static int gcf_quoted(const char* msg, const char* key, char* out, size_t cap)
{
    char pat[64];
    const char *p, *e;
    size_t n;
    snprintf(pat, sizeof(pat), "%s='", key);
    p = gcf_find_key(msg, pat);
    if (!p || !(e = strchr(p, '\'')))
        return -1;
    n = (size_t)(e - p);
    if (n >= cap)
        n = cap - 1;
    memcpy(out, p, n);
    out[n] = '\0';
    return 0;
}

static int gcf_int(const char* msg, const char* key, int* out)
{
    char pat[64];
    const char* p;
    char* end = NULL;
    long v;
    snprintf(pat, sizeof(pat), "%s=", key);
    p = gcf_find_key(msg, pat);
    if (!p)
        return -1;
    v = strtol(p, &end, 10);
    if (end == p)
        return -1;
    *out = (int)v;
    return 0;
}

/* the call a RESP is for ("RESP <client>:<id> ..."): its id, -1 = none */
static int gcf_call_id(const char* msg)
{
    const char* p = strstr(msg, AA_BT_CLIENT ":");
    char* end = NULL;
    long v;
    if (!p)
        return -1;
    p += sizeof(AA_BT_CLIENT ":") - 1;
    v = strtol(p, &end, 10);
    return end == p ? -1 : (int)v;
}

/* the items of a list ("key={'a','b'}" or "key={A,B}"; the separators have not been looked at on a car: commas and
 * spaces are taken): their number, -1 = no such list */
static int gcf_list(const char* msg, const char* key, char out[][64], int max)
{
    char pat[64];
    const char* p;
    int n = 0;
    snprintf(pat, sizeof(pat), "%s=", key);
    p = gcf_find_key(msg, pat);
    if (!p)
        return -1;
    while (*p == ' ')
        ++p;
    if (*p++ != '{')
        return -1;
    while (*p && *p != '}') {
        const char* e;
        size_t len;
        if (*p == ' ' || *p == ',') {
            ++p;
            continue;
        }
        if (*p == '\'') {
            e = strchr(++p, '\'');
            if (!e)
                break;
        } else
            e = p + strcspn(p, " ,}");
        len = (size_t)(e - p);
        if (n < max) {
            if (len > 63)
                len = 63;
            memcpy(out[n], p, len);
            out[n][len] = '\0';
        }
        ++n;
        p = e + (*e == '\'');
    }
    return n < max ? n : max;
}

/* BSS_..._ERROR_... of an answer, for the log ("" = none) */
static const char* gcf_error(const char* msg, char* out, size_t cap)
{
    const char* e = strstr(msg, "_ERROR_");
    out[0] = '\0';
    if (e)
        snprintf(out, cap, "%.*s", (int)strcspn(e + 1, " ;',}"), e + 1);
    return out;
}

static int address_hex(const char* address, char* hex)   /* as the tick's file has it; -1 = not understood */
{
    return nbt_bt_hex(address[0] == '0' && (address[1] == 'x' || address[1] == 'X') ? address + 2 : address, hex);
}

/* ---- whose phone ----
 * 1 = ticked for wireless, 0 = not ticked, -1 = WICOME's address text is not understood (it has not been looked at on
 * a car: taken with or without colons or dashes, and with "0x" in front): such a phone cannot be told apart and is
 * served as before. shape (may be 0): the text with every hex digit as 'h', for the log, never the address itself. */
#ifndef AA_BT_TICK_DIR
#define AA_BT_TICK_DIR NBT_BT_DIR
#endif
static int aa_bt_allowed(const char* address, char* shape, size_t shape_size)
{
    char hex[13];
    size_t i;
    for (i = 0; shape && i + 1 < shape_size && address[i]; ++i)
        shape[i] = isxdigit((unsigned char)address[i]) ? 'h' : address[i] >= 0x21 && address[i] < 0x7f ? address[i] : '?';
    if (shape && shape_size)
        shape[i < shape_size ? i : shape_size - 1] = '\0';
    if (address_hex(address, hex))
        return -1;
    return nbt_bt_on(AA_BT_TICK_DIR, hex);
}

/* A phone that has asked for Android Auto is no iPhone: the search for the iPhone's iAP on it only fails, and has the
 * car's Bluetooth busy meanwhile. Its tick's file keeps that, over a restart too. */
static int android_phone(const char* address)
{
    char hex[13];
    return !address_hex(address, hex) && nbt_bt_android(AA_BT_TICK_DIR, hex);
}
static void android_phone_set(const char* address, int on)
{
    char hex[13];
    const int r = address_hex(address, hex) ? 0 : nbt_bt_android_set(AA_BT_TICK_DIR, hex, on);
    if (r > 0)
        say(on ? "AA_BT_ANDROID_PHONE remembered: not asked for the iPhone's iAP any more\n"
               : "AA_BT_ANDROID_PHONE forgotten: it asks for the iPhone's iAP\n");
    else if (r < 0)
        say("AA_BT_ANDROID_PHONE_NOT_WRITTEN errno=%d\n", errno);
}

/* ---- /dev/AA1 RFCOMM worker ---- */

static int btlink_active(void);
static int btlink_early(void);
static int aa_on_its_way(void);
static void phone_file(void);

static int write_all(int fd, const unsigned char* buf, size_t len)
{
    while (len > 0) {
        const ssize_t w = write(fd, buf, len);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (w == 0)
            return -1;
        buf += w;
        len -= (size_t)w;
    }
    return 0;
}

static void* rfcomm_worker(void* arg)
{
    int fd = -1, tries;
    unsigned char tx[300], rx[1024];
    size_t have = 0, n;
    struct wl_up up;
    unsigned short port;
    int heard = 0, early, lost = 0;
    (void)arg;

    for (tries = 0; tries < 20 && !g_stop; ++tries) {
        fd = open(AA_BT_DEV_PATH, O_RDWR);
        if (fd >= 0)
            break;
        usleep(100000);
    }
    if (fd < 0) {
        say("AA_BT_DEV_OPEN_FAILED path=%s errno=%d\n", AA_BT_DEV_PATH, errno);
        g_need_disconnect = 1;
        goto done;
    }

    for (tries = 0;; ++tries) {   /* the phone may be earlier than the access point, and than iDrive */
        int active;
        pthread_mutex_lock(&g_m);
        up = g_up;
        port = g_port;
        early = g_aa_early;
        pthread_mutex_unlock(&g_m);
        active = !early || btlink_active();
        lost = active || btlink_early() ? 0 : lost + 1;   /* neither: between the two, or no wireless after all (a cable) */
        if (up.ssid[0] && active)
            break;
        if (tries >= 300 || lost > 100 || g_stop) {
            say("%s the phone is let go\n", active ? "AA_BT_NO_ACCESS_POINT" : "AA_BT_NOT_ACTIVE");
            g_need_disconnect = 1;
            goto out;
        }
        usleep(100000);
    }
    if (early && !aa_on_its_way())
        phone_file();   /* native_service: Android Auto, not CarPlay */

    n = encode_start_request(tx, sizeof(tx), up.ip, port);
    if (!n || write_all(fd, tx, n) < 0) {
        say("AA_BT_TX_FAILED msg=1 errno=%d\n", errno);
        g_aa_silent = 1;
        goto out;
    }
    say("AA_BT_START_REQUEST_SENT ip=%u.%u.%u.%u port=%u\n", (unsigned)up.ip[0], (unsigned)up.ip[1],
        (unsigned)up.ip[2], (unsigned)up.ip[3], (unsigned)port);

    while (!g_stop) {
        const ssize_t r = read(fd, rx + have, sizeof(rx) - have);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (r == 0)
            break;
        have += (size_t)r;
        while (have >= 4) {
            const unsigned plen = ((unsigned)rx[0] << 8) | rx[1];
            const unsigned mid = ((unsigned)rx[2] << 8) | rx[3];
            const size_t total = (size_t)plen + 4;
            if (total > sizeof(rx)) {
                have = 0;
                break;
            }
            if (have < total)
                break;
            if (!heard++) {
                pthread_mutex_lock(&g_m);
                g_aa_fails = 0;
                pthread_mutex_unlock(&g_m);
            }

            if (mid == AA_BT_MSG_WIFI_INFO_REQUEST) {
                pthread_mutex_lock(&g_m);
                up = g_up;
                pthread_mutex_unlock(&g_m);
                n = encode_info_response(tx, sizeof(tx), &up);
                if (!n || write_all(fd, tx, n) < 0) {
                    say("AA_BT_TX_FAILED msg=3 errno=%d\n", errno);
                    goto out;
                }
                say("AA_BT_WIFI_INFO_SENT len=%u\n", (unsigned)n);
            } else if (mid == AA_BT_MSG_WIFI_START_RESPONSE) {
                unsigned long long st;
                if (pb_get_varint(rx + 4, plen, 3, &st) == 0)
                    say("AA_BT_START_RESPONSE status=%d\n", (int)st);
            } else if (mid == AA_BT_MSG_WIFI_CONNECT_STATUS) {
                unsigned long long st;
                if (pb_get_varint(rx + 4, plen, 1, &st) == 0) {
                    say("AA_BT_CONNECT_STATUS status=%d\n", (int)st);
                    if ((int)st == 0) {
                        pthread_mutex_lock(&g_m);
                        g_aa_ok_at = now_ms();
                        pthread_mutex_unlock(&g_m);
                    }
                }
                /* Handshake finished (either phone joined Wi-Fi or failed and will retry):
                 * close /dev/AA1 from this same thread and wake bt_thread to disconnect the handle. */
                g_need_disconnect = 1;
                goto out;
            }

            if (have > total)
                memmove(rx, rx + total, have - total);
            have -= total;
        }
    }

    g_aa_silent = !heard && !g_stop;

out:
    g_need_disconnect = 1;
    close(fd);
done:
    g_worker_running = 0;
    if (g_need_disconnect)
        gcf_wake();
    return NULL;
}

/* ---- /dev/scp_pss GCF loop ----
 *
 * RmssService (/dev/scp_pss) does not implement _IO_NOTIFY (select() returns immediately)
 * and ignores O_NONBLOCK (StarRec_RmssSub_RmRead always blocks with _RESMGR_NOREPLY when
 * the queue is empty). Its RmWrite handler is independent, so sending a harmless
 * BSS_GAP_SupportedServicesGet wakes a blocked read() in ~1 ms. */

static int gcf_send(const char* msg)
{
    const size_t len = strlen(msg);
    ssize_t w = -1;
    pthread_mutex_lock(&g_tx_m);
    if (g_scp_fd >= 0)
        w = write(g_scp_fd, msg, len);
    pthread_mutex_unlock(&g_tx_m);
    return (w == (ssize_t)len) ? 0 : -1;
}

static void gcf_wake(void)
{
    gcf_send("CALL " AA_BT_CLIENT ":0 BSS_GAP_SupportedServicesGet ;");
}

static int gcf_read(int scp_fd, char* buf, size_t cap)
{
    ssize_t r;
    do {
        r = read(scp_fd, buf, cap - 1);
    } while (r < 0 && errno == EINTR && !g_stop);
    if (r <= 0)
        return -1;
    buf[r] = '\0';
    return (int)r;
}

/* Read up to `max_msgs` GCF messages until one contains `match`. Returns 1 if matched, 0 if not, -1 on read error.
 * Once g_stop is set nothing more is waited for here (gcf_wait_end() does). */
static int gcf_wait_reply(int scp_fd, const char* match, char* out, size_t cap, int max_msgs)
{
    int i;
    for (i = 0; i < max_msgs && !g_stop; ++i) {
        const int n = gcf_read(scp_fd, out, cap);
        if (n < 0)
            return -1;
        if (strstr(out, match))
            return 1;
        if (strstr(out, "BSS_GAP_SERVICE_REQUEST"))   /* Android Auto's service may be there already */
            service_request(out);
    }
    return 0;
}

/* the same at the end, until a time: aa_bt_stop() keeps sending gcf_wake(), so a read returns also when the answer
 * does not come. 1 answered */
static int gcf_wait_end(int scp_fd, const char* match, char* out, size_t cap, long long until)
{
    if (!g_stop)   /* the connection failed, no stop: nobody wakes a read */
        return gcf_wait_reply(scp_fd, match, out, cap, 8) > 0;
    while (now_ms() < until) {
        if (gcf_read(scp_fd, out, cap) < 0) {
            if (errno != EINTR)
                return 0;
        } else if (strstr(out, match))
            return 1;
    }
    return 0;
}

/* the next call: its id, -1 = not sent */
static int gcf_call(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static int gcf_call(const char* fmt, ...)
{
    static int last;   /* 0 is gcf_wake()'s */
    char text[384], cmd[448];
    va_list ap;
    int id;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&g_tx_m);
    id = last = last < 30000 ? last + 1 : 1;
    pthread_mutex_unlock(&g_tx_m);
    snprintf(cmd, sizeof(cmd), "CALL " AA_BT_CLIENT ":%d %s ;", id, text);
    return gcf_send(cmd) ? -1 : id;
}

#define REGISTER_AA "BSS_GAP_SppUuidRegister name='" AA_BT_SERVICE "' uuidReg='" AA_BT_UUID "' uuidCon='' type=DevB"
#define REGISTER_IAP "BSS_GAP_SppUuidRegister name='" IAP_SERVICE "' uuidReg='' uuidCon='" IAP_UUID "' type=DevA"
/* an NBT of 2012 (NBT_C12341I, discussion 238) refuses the empty uuidReg: the car's own iAP UUID there */
#define REGISTER_IAP_2012 "BSS_GAP_SppUuidRegister name='" IAP_SERVICE "' uuidReg='00000000-deca-fade-deca-deafdecacaff' uuidCon='" IAP_UUID "' type=DevA"
static const char* g_register_iap = REGISTER_IAP;

/* a UUID into the stack; when a killed run left ours there, that one goes first. 1 registered, -1 it is there under
 * another name (BSS_GAP_ERROR_DEFAULT also then), 0 not */
static int register_uuid(int scp_fd, const char* name, const char* call, char* buf, size_t cap, int loud)
{
    int attempt, there = 0;
    for (attempt = 0; attempt < 2 && !g_stop; ++attempt) {
        char err[48];
        int rc;
        if (gcf_call("%s", call) < 0)
            return 0;
        rc = gcf_wait_reply(scp_fd, "BSS_GAP_SppUuidRegister", buf, cap, 8);
        if (rc > 0 && strstr(buf, "BSS_GAP_ERROR_NONE"))
            return 1;
        /* WICOME's error name only: with rc 0 or -1 buf is another message, maybe with a phone's address */
        gcf_error(rc > 0 ? buf : "", err, sizeof(err));
        there = !strcmp(err, "ERROR_DEFAULT");
        if (loud)
            say("AA_BT_UUID_REGISTER_ATTEMPT service=%s n=%d rc=%d err=%s\n", name, attempt + 1, rc, err);
        if (attempt == 0) {
            if (gcf_call("BSS_GAP_SppUuidDeregister name='%s'", name) >= 0)
                gcf_wait_reply(scp_fd, "BSS_GAP_SppUuidDeregister", buf, cap, 8);
        }
    }
    return there ? -1 : 0;
}

/* ---- the phone that asks for Android Auto ---- */

static int carplay_waits(void) { return access(NBT_BT_WAIT, F_OK) == 0; }
static int aa_on_its_way(void) { return access(AA_BT_PHONE_FILE, F_OK) == 0; }
static int btlink_active(void) { return access(AA_BT_ACTIVE_FILE, F_OK) == 0; }
static int btlink_early(void) { return access(AA_BT_EARLY_FILE, F_OK) == 0; }

/* Android Auto's link is open, or about to be. g_m held */
static int aa_link_busy(long long now)
{
    return g_uspp_handle >= 0 || g_worker_running || (g_aa_call >= 0 && now - g_aa_call_at < 10000);
}

/* the iPhone's service: 1 ours, 2 there already (coded), 0 not. Only once active: at the car's start Connectivity comes
 * after us, and where BTAS_IAP is coded the UUID is its own */
static int register_iap(int scp_fd, char* buf, size_t cap, int loud)
{
    int iap = register_uuid(scp_fd, IAP_SERVICE, g_register_iap, buf, cap, loud);
    if (!iap && strstr(buf, "ERROR_INVALID_PARAM")) {
        g_register_iap = REGISTER_IAP_2012;
        iap = register_uuid(scp_fd, IAP_SERVICE, g_register_iap, buf, cap, loud);
    }
    return iap == 1 ? 1 : iap ? 2 : 0;
}
static const char* iap_whose(int iap)
{
    return iap == 1 ? "ours" : iap ? "there already (BTAS_IAP coded: the car connects it)" : "NO";
}

/* the service of a connect taken out, to be registered anew (prep_step() goes on). 0 = not now: another one is on its
 * way, or aa_bt_tick()'s registrations are */
static int prep_start(int kind, const char* address)
{
    const long long now = now_ms();
    pthread_mutex_lock(&g_m);
    if (g_prep.kind || ((g_aa_dereg_call >= 0 || g_aa_reg_call >= 0 || g_iap_reg_call >= 0) && now - g_reg_sent < 3000)) {
        pthread_mutex_unlock(&g_m);
        return 0;
    }
    g_prep.kind = kind;
    g_prep.step = 1;
    g_prep.at = now;
    snprintf(g_prep.address, sizeof(g_prep.address), "%s", address);
    /* sent under g_m, as aa_bt_tick()'s: bt_thread may read the answer before the call returns here */
    g_prep.call = gcf_call("BSS_GAP_SppUuidDeregister name='%s'", kind == 1 ? IAP_SERVICE : AA_BT_SERVICE);
    pthread_mutex_unlock(&g_m);
    return 1;
}

/* a connect that does not go out after all */
static void prep_drop(int kind, const char* why)   /* g_m held */
{
    if (kind == 1) {
        struct ask* a = ask_of(g_iap_address);
        g_iap_call = -1;
        a->next = now_ms() + 15000;
        say("IAP_BT_NOT_ASKED %s\n", why);
    } else {
        g_aa_call = -1;
        say("AA_BT_NOT_ACCEPTED %s\n", why);
    }
}

/* an answer to a deregister (reg 0) or a register (reg 1): 1 = it was the pending connect's */
static int prep_step(const char* buf, int reg)
{
    const int id = gcf_call_id(buf), fine = strstr(buf, "BSS_GAP_ERROR_NONE") != NULL;
    char address[64], err[48], why[96];
    int kind, call;
    pthread_mutex_lock(&g_m);
    kind = g_prep.kind;
    /* an answer without its call's id: this one's when aa_bt_tick() awaits none of that sort */
    if (!kind || g_prep.step != reg + 1 ||
        (id < 0 ? (reg ? g_iap_reg_call >= 0 || g_aa_reg_call >= 0 : g_aa_dereg_call >= 0) : id != g_prep.call)) {
        pthread_mutex_unlock(&g_m);
        return 0;
    }
    snprintf(address, sizeof(address), "%s", g_prep.address);
    if (!reg) {
        g_prep.step = 2;
        g_prep.call = 0;
    } else {
        g_prep.kind = 0;
        if (!fine) {
            snprintf(why, sizeof(why), "its service was not registered anew: %s", gcf_error(buf, err, sizeof(err)));
            prep_drop(kind, why);
        } else if (kind == 1 && android_phone(address)) {
            prep_drop(kind, "the phone has asked for Android Auto meanwhile");
            kind = 0;
        }
    }
    pthread_mutex_unlock(&g_m);
    if (!reg) {
        call = gcf_call("%s", kind == 1 ? g_register_iap : REGISTER_AA);
        pthread_mutex_lock(&g_m);
        if (g_prep.kind == kind && g_prep.step == 2 && g_prep.call == 0)
            g_prep.call = call;
        pthread_mutex_unlock(&g_m);
    } else if (fine && kind) {
        say(kind == 1 ? "IAP_BT_ASKED\n" : "AA_BT_ASKED\n");   /* before it: the last line when scp crashes on it */
        call = kind == 1
            ? gcf_call("BSS_USPP_Connect instance='" IAP_INSTANCE "' address='%s' uuid='" IAP_UUID "'", address)
            : gcf_call("BSS_USPP_Connect instance='" AA_BT_INSTANCE "' address='%s' uuid='" AA_BT_UUID "'", address);
        pthread_mutex_lock(&g_m);
        if (kind == 1) {
            if (g_iap_call == 0)
                g_iap_call = call;
        } else if (g_aa_call == 0)
            g_aa_call = call;
        pthread_mutex_unlock(&g_m);
    }
    return 1;
}

/* 0 = not now (a registration is in flight): the request is kept for aa_bt_tick().
 * AAW is already in WICOME's table when BSS_GAP_SERVICE_REQUEST arrives; deregistering it while a request is pending
 * fails with ERROR_DEFAULT on real WICOME and leaves AAW stuck. */
static int aa_accept(const char* address)
{
    const long long now = now_ms();
    int early;
    pthread_mutex_lock(&g_m);
    if (g_prep.kind || ((g_aa_dereg_call >= 0 || g_aa_reg_call >= 0) && now - g_reg_sent < 3000)) {
        if (strcmp(g_request, address)) {
            snprintf(g_request, sizeof(g_request), "%s", address);
            g_request_at = now;
        }
        pthread_mutex_unlock(&g_m);
        return 0;
    }
    g_aa_call = gcf_call("BSS_USPP_Connect instance='" AA_BT_INSTANCE "' address='%s' uuid='" AA_BT_UUID "'", address);
    g_aa_call_at = now;
    if (nbt_bt_hex(address[0] == '0' && (address[1] == 'x' || address[1] == 'X') ? address + 2 : address, g_aa_hex))
        g_aa_hex[0] = '\0';   /* not understood: its session is not ended by its tick (aa_bt_allowed) */
    g_request[0] = '\0';
    g_held_log_at = 0;
    g_aa_retry = 0;
    early = g_aa_early = !btlink_active();
    pthread_mutex_unlock(&g_m);
    say("AA_BT_SERVICE_REQUEST service=" AA_BT_SERVICE "%s\n", early ? " early: kept on the line until iDrive is ready" : "");
    return 1;
}

static void service_request(const char* buf)
{
    char svc[64] = "", addr[64] = "", shape[32];
    int allowed;
    gcf_quoted(buf, "service", svc, sizeof(svc));
    gcf_quoted(buf, "address", addr, sizeof(addr));
    if (!strcmp(svc, IAP_SERVICE)) {
        say("IAP_BT_SERVICE_REQUEST the iPhone asks by itself: not answered, we connect\n");
        android_phone_set(addr, 0);
    }
    if (strcmp(svc, AA_BT_SERVICE) != 0 || !addr[0])
        return;
    allowed = aa_bt_allowed(addr, shape, sizeof(shape));
    if (!allowed) {
        say("AA_BT_SERVICE_REQUEST_IGNORED reason=not-ticked-for-wireless\n");
        return;
    }
    if (allowed < 0)
        say("AA_BT_ADDRESS_NOT_UNDERSTOOD shape=%s: served without its tick\n", shape);
    else
        android_phone_set(addr, 1);
    pthread_mutex_lock(&g_m);
    g_aa_req_seen = 1;
    pthread_mutex_unlock(&g_m);
    /* not while bt_thread registers the iPhone's service, or is about to: it would read the connect's answer away */
    if (btlink_active() && g_was_active && !g_iap_due && (carplay_waits() || aa_on_its_way())) {
        const long long now = now_ms();
        const int coming = aa_on_its_way();
        int ignore;
        pthread_mutex_lock(&g_m);
        ignore = aa_link_busy(now) || (coming && g_aa_ok_at && now - g_aa_ok_at < 15000);
        pthread_mutex_unlock(&g_m);
        if (ignore) {
            say("AA_BT_SERVICE_REQUEST_IGNORED reason=connect-in-progress\n");
            return;
        }
        aa_accept(addr);
        return;
    }
    /* the car starts (not while bt_thread registers: the connect's answer would be read away) */
    if (g_ready && !btlink_active() && btlink_early()) {
        int busy;
        pthread_mutex_lock(&g_m);
        busy = aa_link_busy(now_ms());
        pthread_mutex_unlock(&g_m);
        if (busy)
            say("AA_BT_SERVICE_REQUEST_IGNORED reason=connect-in-progress\n");
        else
            aa_accept(addr);
        return;
    }
    /* a session, or one program gone and the next not there yet: aa_bt_tick() answers if it is the latter */
    {
        const long long now = now_ms();
        int say_held;
        pthread_mutex_lock(&g_m);
        say_held = !g_request[0] || strcmp(g_request, addr) != 0 || now - g_held_log_at >= 30000;
        snprintf(g_request, sizeof(g_request), "%s", addr);
        g_request_at = now;
        if (say_held)
            g_held_log_at = now;
        pthread_mutex_unlock(&g_m);
        if (say_held)
            say("AA_BT_SERVICE_REQUEST_HELD no program waits for a phone\n");
    }
}

/* The second line: whose phone, as its tick's file has it (nbt_devices.h): native_service ends the session when the
 * phone is unticked in Settings > Connections > Wireless (owner 2026-12-24: CarPlay ended then, Android Auto went on). */
static void phone_file(void)
{
    FILE* f = fopen(AA_BT_PHONE_FILE, "w");
    char hex[13];
    pthread_mutex_lock(&g_m);
    memcpy(hex, g_aa_hex, sizeof(hex));
    pthread_mutex_unlock(&g_m);
    if (f) {
        fprintf(f, "1\n%s\n", hex);   /* its time: native_service gives the phone 90 s from it */
        fclose(f);
    } else
        say("AA_BT_PHONE_FILE_FAILED errno=%d\n", errno);
}

/* ---- the iPhone's iAP channel ---- */

static struct ask* ask_of(const char* address)   /* g_m held */
{
    struct ask* free_one = &g_asks[0];
    size_t i;
    for (i = 0; i < sizeof(g_asks) / sizeof(g_asks[0]); ++i) {
        if (!strcmp(g_asks[i].address, address))
            return &g_asks[i];
        if (!g_asks[i].address[0])
            free_one = &g_asks[i];
    }
    memset(free_one, 0, sizeof(*free_one));
    snprintf(free_one->address, sizeof(free_one->address), "%s", address);
    return free_one;
}

/* the first of these phones whose turn it is gets asked for its iAP */
static void iap_ask(char phones[][64], int count)
{
    const long long now = now_ms();
    char address[64] = "";
    int i;
    pthread_mutex_lock(&g_m);
    for (i = 0; i < count && !address[0] && g_iap_call < 0 && g_iap_handle < 0 && !g_prep.kind; ++i)
        if (now >= ask_of(phones[i])->next)
            snprintf(address, sizeof(address), "%s", phones[i]);
    if (address[0]) {
        snprintf(g_iap_address, sizeof(g_iap_address), "%s", address);
        g_iap_call_at = now;
        g_iap_call = 0;   /* taken */
    }
    pthread_mutex_unlock(&g_m);
    if (!address[0])
        return;
    if (!prep_start(1, address)) {   /* prep_step() sends the connect */
        pthread_mutex_lock(&g_m);
        if (g_iap_call == 0)
            g_iap_call = -1;
        pthread_mutex_unlock(&g_m);
    }
}

static void iap_answer(const char* buf)
{
    char err[48];
    const int ok = strstr(buf, "BSS_USPP_OK") != NULL;
    int h = -1, fails;
    gcf_int(buf, "handle", &h);
    pthread_mutex_lock(&g_m);
    g_iap_call = -1;
    {
        struct ask* a = ask_of(g_iap_address);
        a->fails = ok ? 0 : a->fails + 1;
        a->next = now_ms() + (ok ? 5000 : a->fails > 3 ? 60000 : 5000 << (a->fails - 1));
        fails = a->fails;
    }
    if (ok) {
        g_iap_handle = h;
        g_iap_up_at = now_ms();
        g_no_req_since = 0;   /* an iPhone never asks for Android Auto */
    }
    pthread_mutex_unlock(&g_m);
    if (ok)
        say("IAP_BT_CONNECTED handle=%d dev=%s\n", h, IAP_DEV_PATH);
    else if (fails <= 4 || fails % 20 == 0)
        say("IAP_BT_NOT_CONNECTED n=%d err=%s (a phone without iAP, or not ready yet)\n", fails,
            gcf_error(buf, err, sizeof(err)));
}

/* the car's devices: the ticked ones that are connected are asked, but no Android phone */
static void device_list(const char* buf)
{
    static char address[32][64], state[32][64], phones[32][64];   /* bt_thread only */
    static int said_shape, said_n = -1, said_c = -1;
    const int n = gcf_list(buf, "address_list", address, 32);
    const int k = gcf_list(buf, "connection_list", state, 32);
    int i, count = 0, to_ask = 0, connected = 0;
    const long long now = now_ms();
    if (n < 0 || k != n) {
        if (!said_shape++) {   /* how it looks, without a name or an address */
            char shape[400];
            size_t j;
            int quoted = 0, in_list = 0;   /* a name may have a ' of its own: a list is masked whole */
            for (j = 0; j + 1 < sizeof(shape) && buf[j]; ++j) {
                const char c = buf[j];
                quoted ^= c == '\'';
                in_list |= c == '{';
                shape[j] = ((quoted || in_list) && !strchr("'{},:= _", c)) || isdigit((unsigned char)c) ? 'x' : c;
            }
            shape[j] = '\0';
            say("IAP_BT_DEVICE_LIST_NOT_UNDERSTOOD %s\n", shape);
        }
        pthread_mutex_lock(&g_m);
        ++g_list_bad;
        pthread_mutex_unlock(&g_m);
        return;
    }
    pthread_mutex_lock(&g_m);
    g_list_bad = 0;
    for (i = 0; i < n; ++i) {
        struct ask* a;
        const int on = strstr(state[i], "_CONNECTED") != NULL;
        connected += on;
        if (aa_bt_allowed(address[i], 0, 0) != 1)
            continue;
        a = ask_of(address[i]);
        if (on && !a->seen)
            a->next = now + 1500;   /* just connected: its telephone and audio first */
        if (!on)
            a->fails = 0;
        a->seen = on;
        count += on;
        if (on && !android_phone(address[i]))
            snprintf(phones[to_ask++], 64, "%s", address[i]);
    }
    if (count > 0) {
        if (!g_no_req_since && !g_aa_req_seen)
            g_no_req_since = now;
    } else {
        g_no_req_since = 0;
        g_no_req_logged = 0;
        g_aa_req_seen = 0;
    }
    pthread_mutex_unlock(&g_m);
    if (connected != said_n || count != said_c)
        say("IAP_BT_DEVICES paired=%d connected=%d of them ticked=%d\n", n, connected, count);
    said_n = connected;
    said_c = count;
    if (!aa_on_its_way())
        iap_ask(phones, to_ask);
}

/* no usable device list: every ticked phone that is no Android phone, connected or not, its address as AA:BB:.. and as
 * aabb.. in turn */
static void iap_ask_ticked(void)
{
    static char phones[16][64];
    static int plain;
    int count = 0;
    DIR* d = opendir(AA_BT_TICK_DIR);
    struct dirent* e;
    if (!d)
        return;
    while (count < 16 && (e = readdir(d)) != NULL) {
        char hex[13];
        const char* s = e->d_name;
        if (strlen(s) != 15 || strcmp(s + 12, ".on"))
            continue;
        memcpy(hex, s, 12);
        hex[12] = '\0';
        if (nbt_bt_android(AA_BT_TICK_DIR, hex))
            continue;
        if (plain)
            snprintf(phones[count++], 64, "%s", hex);
        else {
            char* p = phones[count++];
            snprintf(p, 64, "%.2s:%.2s:%.2s:%.2s:%.2s:%.2s", s, s + 2, s + 4, s + 6, s + 8, s + 10);
            for (; *p; ++p)
                *p = (char)toupper((unsigned char)*p);
        }
    }
    closedir(d);
    plain = !plain;
    iap_ask(phones, count);
}

/* every half second, from the program's main thread */
void aa_bt_tick(void)
{
    const long long now = now_ms();
    const int active = btlink_active(), early = !active && btlink_early();
    const int waits = carplay_waits(), coming = aa_on_its_way();
    char request[64] = "";
    int ours, up, idle, iap_go, iap_h = -1, unticked, drop = -1, no_req_hint = 0;
    int do_list = 0, do_ticked = 0, do_reg = 0, renew = 0;
    const int node = access(IAP_DEV_PATH, F_OK) == 0;

    if (!g_ready) {
        int stuck;
        pthread_mutex_lock(&g_m);
        stuck = now - g_run_at > 5000;
        pthread_mutex_unlock(&g_m);
        if (stuck)   /* connected, but the stack answers nothing (still starting?): this ends the read, bt_run() begins anew */
            gcf_wake();
        return;
    }
    pthread_mutex_lock(&g_m);
    if (active && !g_was_active) {
        if (!g_aa_retry)
            g_reg_next = now + AA_BT_FIRST_RENEW_MS;
        memset(g_asks, 0, sizeof(g_asks));   /* the asks that failed before the cable don't count */
        g_list_next = g_list_sent = g_list_bad = 0;
        g_aa_again = !g_request[0] && !g_aa_retry && !aa_link_busy(now);
        g_request_at = now;   /* its 12 s from here: the program that answers starts now */
        g_iap_due = !g_iap_ours;
        g_no_req_since = 0;
        g_no_req_logged = 0;
    }
    g_was_active = active;
    if (g_request[0]) {
        if ((active && !g_iap_due && (waits || coming)) || (early && !aa_link_busy(now)))
            snprintf(request, sizeof(request), "%s", g_request);
        else if (now - g_request_at > 12000) {
            g_request[0] = '\0';
            g_held_log_at = 0;
            say("AA_BT_SERVICE_REQUEST_IGNORED reason=session-active\n");
        }
    }
    up = g_up.ssid[0] != 0;
    ours = g_iap_ours == 1;
    if (g_iap_call >= 0 && now - g_iap_call_at > 45000) {
        g_iap_call = -1;
        ask_of(g_iap_address)->next = now + 15000;
        say("IAP_BT_NO_ANSWER to the connect within 45 s\n");
    }
    if (g_iap_handle >= 0 && !node && now - g_iap_up_at > 3000) {   /* the iPhone went */
        drop = g_iap_handle;
        g_iap_handle = -1;
        say("IAP_BT_GONE\n");
    }
    iap_h = g_iap_handle;
    unticked = iap_h >= 0 && !aa_bt_allowed(g_iap_address, 0, 0);
    if (active && ours && up && waits && !coming && !request[0] && !node && g_iap_call < 0 && g_iap_handle < 0 &&
        now >= g_list_next) {
        if (g_list_sent) {   /* the last one was not answered */
            ++g_list_bad;
            g_list_sent = 0;
        }
        g_list_next = now + 3000;
        if (g_list_bad >= 3) {
            do_ticked = 1;
            g_list_next = now + 10000;
            g_list_bad = 2;   /* the list again after it */
        } else {
            do_list = 1;
            g_list_sent = now;
        }
    }
    if (active && up && waits && g_no_req_since && !g_aa_req_seen && !g_no_req_logged && g_iap_handle < 0 &&
        now - g_no_req_since >= 60000) {
        g_no_req_logged = 1;
        no_req_hint = 1;
    }
    if (g_uspp_handle >= 0 || g_worker_running || (g_aa_call >= 0 && now - g_aa_call_at < 45000))
        g_reg_next = now + AA_BT_RENEW_MS;
    if (g_prep.kind && now - g_prep.at > 10000) {
        const int kind = g_prep.kind;
        g_prep.kind = 0;
        prep_drop(kind, "no answer to its service's registration within 10 s");
    }
    if (g_aa_retry && now - g_aa_fail_at > 10000)
        g_aa_retry = 0;   /* no program waited for a phone meanwhile */
    /* not while bt_thread registers the iPhone's service: it would read the answers away */
    idle = g_uspp_handle < 0 && g_iap_handle < 0 && g_iap_call < 0 && !g_request[0] && !g_prep.kind && !g_iap_due;
    renew = (active && (g_aa_again || (up && (waits || coming)))) ||   /* on its way, but not there yet: it may have failed to join */
            (g_aa_retry && (early || (active && (waits || coming))));
    /* not along with the list: its answer comes before theirs, and prep_start() turns the iPhone down till they are in */
    if (idle && !do_list && (renew || (!coming && !g_aa_retry)) && (g_aa_again || now >= g_reg_next)) {
        do_reg = 1;
        g_aa_again = g_aa_retry = 0;
        g_reg_next = now + AA_BT_RENEW_MS;
    }
    iap_go = g_iap_due && !aa_link_busy(now);
    pthread_mutex_unlock(&g_m);

    if (iap_go)
        gcf_wake();
    if (no_req_hint)
        say("AA_BT_NO_PHONE_REQUEST waited=60s (a ticked phone is connected and has not asked for AAW; an iPhone never does, an Android phone: re-pair Bluetooth or connect once via USB)\n");
    if (request[0])
        aa_accept(request);
    if (drop >= 0)
        gcf_call("BSS_USPP_Disconnect handle=%d", drop);
    if (unticked && now >= g_reclaim_next) {   /* its CarPlay starts went on over it (car 2026-12-25) */
        say("IAP_BT_UNTICKED the iPhone is not ticked for wireless any more: disconnected\n");
        gcf_call("BSS_USPP_Disconnect handle=%d", iap_h);
        g_reclaim_next = now + 20000;
    } else if (iap_h >= 0 && waits && now >= g_reclaim_next) {   /* BMW's iPod driver has our channel open: made anew */
        char b[8] = "";
        FILE* f = fopen(NBT_BT_WAIT, "r");
        if (f) {
            if (!fgets(b, sizeof(b), f))
                b[0] = '\0';
            fclose(f);
        }
        if (!strncmp(b, "busy", 4)) {
            say("IAP_BT_BUSY another program has the channel: disconnected, then connected again\n");
            gcf_call("BSS_USPP_Disconnect handle=%d", iap_h);
            g_reclaim_next = now + 20000;
        }
    }
    if (do_reg) {
        pthread_mutex_lock(&g_m);   /* over the calls too: an answer finds its id */
        g_iap_reg_call = active ? gcf_call("%s", g_register_iap) : -1;
        g_aa_dereg_call = renew ? gcf_call("BSS_GAP_SppUuidDeregister name='" AA_BT_SERVICE "'") : -1;   /* deregister_answer() registers it */
        g_aa_reg_call = renew ? -1 : gcf_call(REGISTER_AA);
        g_reg_sent = now;
        pthread_mutex_unlock(&g_m);
    }
    if (do_list)
        gcf_call("BSS_GAP_DeviceListGet");
    if (do_ticked)
        iap_ask_ticked();
}

/* ---- the answers and events ---- */

static void deregister_answer(const char* buf)   /* aa_bt_tick()'s: registered again, whatever the answer */
{
    const int id = gcf_call_id(buf), removed = strstr(buf, "BSS_GAP_ERROR_NONE") != NULL;
    int ours, call;
    if (prep_step(buf, 0))
        return;
    pthread_mutex_lock(&g_m);
    ours = g_aa_dereg_call >= 0 && (id == g_aa_dereg_call || id < 0);
    if (ours)
        g_aa_dereg_call = -1;
    pthread_mutex_unlock(&g_m);
    if (!ours)
        return;
    call = gcf_call(REGISTER_AA);
    pthread_mutex_lock(&g_m);
    g_aa_reg_call = call;
    if (g_renewed++ % 20 == 0 || g_aa_fails)
        say("AA_BT_SERVICE_RENEWED n=%d removed=%d\n", g_renewed, removed);
    if (!removed && g_aa_fails)
        aa_failed("its service could not be taken out");
    pthread_mutex_unlock(&g_m);
}

static void register_answer(const char* buf)   /* aa_bt_tick()'s: there still, or made again */
{
    const int id = gcf_call_id(buf), ok = strstr(buf, "BSS_GAP_ERROR_NONE") != NULL;
    char err[48];
    if (prep_step(buf, 1))
        return;
    gcf_error(buf, err, sizeof(err));
    pthread_mutex_lock(&g_m);
    if (id >= 0 && id == g_iap_reg_call) {
        if (ok) {
            g_iap_ours = 1;
            say("IAP_BT_REGISTERED again\n");
        }
        if (strcmp(err, g_said_iap)) {   /* each change of the answer, by WICOME's name for it */
            snprintf(g_said_iap, sizeof(g_said_iap), "%s", err);
            say("IAP_BT_RENEWAL answer=%s\n", err);
        }
        g_iap_reg_call = -1;
    } else if (id >= 0 && id == g_aa_reg_call) {
        if (ok && !g_renewed)
            say("AA_BT_REGISTERED again\n");
        if (strcmp(err, g_said_aa)) {
            snprintf(g_said_aa, sizeof(g_said_aa), "%s", err);
            say("AA_BT_RENEWAL answer=%s\n", err);
        }
        g_aa_reg_call = -1;
    }
    pthread_mutex_unlock(&g_m);
}

/* the phone did not get its answer: the service anew soon, it asks again then. g_m held */
static void aa_failed(const char* why)
{
    const long long now = now_ms();
    if (now - g_aa_fail_at > 60000)
        g_aa_fails = 0;   /* another time, not in a row */
    g_aa_fail_at = now;
    if (g_aa_fails++ >= AA_BT_RETRIES)
        return;
    g_reg_next = now + AA_BT_RETRY_MS;
    g_aa_retry = 1;
    say("AA_BT_RETRY n=%d of %d in %d ms: %s\n", g_aa_fails, AA_BT_RETRIES, AA_BT_RETRY_MS, why);
}

static void connect_answer(const char* buf)
{
    const int id = gcf_call_id(buf);
    int iap;
    char err[48];
    pthread_mutex_lock(&g_m);
    iap = g_iap_call >= 0 && (id == g_iap_call || ((id < 0 || g_iap_call == 0) && id != g_aa_call));
    if (!iap)
        g_aa_call = -1;
    pthread_mutex_unlock(&g_m);
    if (iap) {
        iap_answer(buf);
        return;
    }
    if (strstr(buf, "BSS_USPP_OK")) {
        int h = -1, early;
        pthread_t tid;
        gcf_int(buf, "handle", &h);
        pthread_mutex_lock(&g_m);
        g_uspp_handle = h;
        early = g_aa_early;
        pthread_mutex_unlock(&g_m);
        if (carplay_waits() || (early && (btlink_active() || btlink_early())))
            phone_file();   /* native_service: Android Auto now, or as soon as iDrive is ready */
        if (!g_worker_running) {
            g_worker_running = 1;
            if (pthread_create(&tid, NULL, rfcomm_worker, NULL) == 0)
                pthread_detach(tid);
            else
                g_worker_running = 0;
        }
        say("AA_BT_CONNECTED handle=%d dev=%s\n", h, AA_BT_DEV_PATH);
    } else {
        say("AA_BT_CONNECT_FAILED err=%s\n", gcf_error(buf, err, sizeof(err)));
        pthread_mutex_lock(&g_m);
        aa_failed("the connect failed");
        pthread_mutex_unlock(&g_m);
    }
}

/* one run of the connection to the stack: until aa_bt_stop() or an error. 0 = it had been registered, -2 = no stack yet */
static int bt_run(int loud_no_stack, int loud)
{
    static char buf[16384];   /* a device list has every paired device */
    int scp_fd, registered = 0, iap = 0, attempted = 0, open_link = 0, h[2], i;
    const int active = btlink_active();
    long long until;

    scp_fd = open(AA_BT_SCP_PATH, O_RDWR);
    if (scp_fd < 0) {
        if (loud_no_stack)
            say("AA_BT_UNAVAILABLE path=%s errno=%d (%s)\n", AA_BT_SCP_PATH, errno, strerror(errno));
        return -2;
    }
    pthread_mutex_lock(&g_tx_m);
    g_scp_fd = scp_fd;
    pthread_mutex_unlock(&g_tx_m);
    pthread_mutex_lock(&g_m);
    g_run_at = now_ms();
    pthread_mutex_unlock(&g_m);

    if (gcf_send("CTRL REGS " AA_BT_CLIENT " GCF_Version='1.0' INFO='" AA_BT_CLIENT
                 "' VERSION='1.0' CONFIG={};") < 0 ||
        gcf_wait_reply(scp_fd, "CTRL CNFG", buf, sizeof(buf), 4) <= 0) {
        if (loud)
            say("AA_BT_GCF_INIT_FAILED step=REGS\n");
        goto cleanup;
    }
    if (gcf_send("CTRL REGA " AA_BT_CLIENT " ADDR=" AA_BT_CLIENT ";") < 0)
        goto cleanup;
    usleep(50000);
    if (gcf_send("CTRL REGF " AA_BT_CLIENT ";") < 0)
        goto cleanup;
    usleep(50000);
    if (gcf_call("BSS_GAP_RegisterEvents event_list={'BSS_GAP_SERVICE_REQUEST'}") < 0 ||
        gcf_wait_reply(scp_fd, "BSS_GAP_RegisterEvents", buf, sizeof(buf), 8) <= 0 ||
        !strstr(buf, "BSS_GAP_ERROR_NONE")) {
        if (loud)
            say("AA_BT_REGISTER_EVENTS_FAILED\n");
        goto cleanup;
    }

    /* iAP first: once Android Auto's is there a phone may ask, and waiting for an answer would lose that */
    attempted = 1;
    if (active)
        iap = register_iap(scp_fd, buf, sizeof(buf), loud);
    registered = register_uuid(scp_fd, AA_BT_SERVICE, REGISTER_AA, buf, sizeof(buf), loud) == 1;
    if (g_stop || (!registered && iap != 1))   /* two errors say nothing about the coding */
        goto cleanup;   /* the car's Bluetooth is not up yet: again soon */
    say("AA_BT_REGISTERED service=%s: %s; the iPhone's iAP: %s\n", AA_BT_SERVICE, registered ? "yes" : "NO",
        active ? iap_whose(iap) : "not yet (passive)");
    pthread_mutex_lock(&g_m);
    if (!registered)
        g_request[0] = '\0';   /* asked meanwhile: a connect for a UUID that is not there ends scp */
    g_iap_ours = iap;
    g_iap_due = g_aa_again = 0;
    g_reg_next = now_ms() + AA_BT_FIRST_RENEW_MS;
    g_was_active = active;
    g_no_req_since = 0;
    g_no_req_logged = 0;
    g_aa_req_seen = 0;
    g_aa_ok_at = 0;
    g_aa_fails = g_aa_silent = g_aa_retry = 0;
    g_renewed = 0;
    g_list_next = g_list_sent = 0;
    g_ready = 1;
    pthread_mutex_unlock(&g_m);
    registered = 1;

    while (!g_stop) {
        const int n = gcf_read(scp_fd, buf, sizeof(buf));
        int due;
        if (g_need_disconnect && !g_worker_running) {
            int handle;
            g_need_disconnect = 0;
            pthread_mutex_lock(&g_m);
            handle = g_uspp_handle;
            g_uspp_handle = -1;
            g_aa_off_at = now_ms();
            if (g_aa_silent)
                aa_failed("the phone left without a word");
            g_aa_silent = 0;
            pthread_mutex_unlock(&g_m);
            if (handle >= 0)
                gcf_call("BSS_USPP_Disconnect handle=%d", handle);
        }
        if (g_stop)
            break;
        if (n < 0) {
            say("AA_BT_SCP_READ_FAILED\n");
            break;
        }
        if (strstr(buf, "BSS_GAP_DeviceListGet")) {   /* first: it carries the devices' names */
            pthread_mutex_lock(&g_m);
            g_list_sent = 0;
            pthread_mutex_unlock(&g_m);
            device_list(buf);
        } else if (strstr(buf, "BSS_GAP_SERVICE_REQUEST"))
            service_request(buf);
        else if (strstr(buf, "BSS_USPP_Connect"))
            connect_answer(buf);
        else if (strstr(buf, "BSS_GAP_SppUuidDeregister"))
            deregister_answer(buf);
        else if (strstr(buf, "BSS_GAP_SppUuidRegister"))
            register_answer(buf);
        pthread_mutex_lock(&g_m);   /* not with Android Auto's link open, or still closing: both would miss their answers */
        due = g_iap_due && !aa_link_busy(now_ms()) && now_ms() - g_aa_off_at >= 3000;
        pthread_mutex_unlock(&g_m);
        if (due) {
            iap = register_iap(scp_fd, buf, sizeof(buf), 1);
            say("IAP_BT_REGISTERED active: %s\n", iap_whose(iap));
            pthread_mutex_lock(&g_m);
            g_iap_ours = iap;
            g_iap_due = 0;
            pthread_mutex_unlock(&g_m);
        }
    }

cleanup:
    /* The links, then the registrations, each only after the answer to the one before: BMW's stack takes the port
     * (/dev/IAP1) away before it answers the disconnect. Until 2026-12-22 nothing was waited for once stopping, the
     * registrations went while the link was still closing (car: the head unit restarted after the phone was unticked
     * for wireless during CarPlay). A link that does not close: the registrations stay, the next start clears them. */
    pthread_mutex_lock(&g_m);
    g_ready = 0;
    h[0] = g_uspp_handle;
    h[1] = g_iap_handle;
    g_uspp_handle = g_iap_handle = -1;
    g_iap_call = g_aa_call = g_iap_reg_call = g_aa_reg_call = g_aa_dereg_call = -1;
    g_prep.kind = 0;
    iap = g_iap_ours;
    g_iap_ours = 0;
    g_was_active = 0;
    g_no_req_since = 0;
    g_no_req_logged = 0;
    g_aa_req_seen = 0;
    g_held_log_at = 0;
    pthread_mutex_unlock(&g_m);
    until = now_ms() + AA_BT_END_MS;
    for (i = 0; i < 2; ++i)
        if (h[i] >= 0) {
            const int ok = gcf_call("BSS_USPP_Disconnect handle=%d", h[i]) >= 0 &&
                           gcf_wait_end(scp_fd, "BSS_USPP_Disconnect", buf, sizeof(buf), until);
            say("AA_BT_END link=%s closed=%d\n", i ? "iap" : "aa", ok);
            open_link |= !ok;
        }
    if (attempted && !open_link) {
        int ok = gcf_call("BSS_GAP_SppUuidDeregister name='" AA_BT_SERVICE "'") >= 0 &&
                 gcf_wait_end(scp_fd, "BSS_GAP_SppUuidDeregister", buf, sizeof(buf), until);
        if (iap != 2)
            ok &= gcf_call("BSS_GAP_SppUuidDeregister name='" IAP_SERVICE "'") >= 0 &&
                  gcf_wait_end(scp_fd, "BSS_GAP_SppUuidDeregister", buf, sizeof(buf), until);
        if (registered || loud)
            say("AA_BT_END deregistered=%d\n", ok);
    }
    pthread_mutex_lock(&g_tx_m);
    g_scp_fd = -1;
    pthread_mutex_unlock(&g_tx_m);
    close(scp_fd);
    return registered ? 0 : -1;
}

static void* bt_thread(void* arg)
{
    int failed = 0, no_stack = 0;
    (void)arg;
    while (!g_stop) {
        const int r = bt_run(no_stack < 3 || no_stack % 60 == 0, failed < 3 || failed % 60 == 0);
        int i, pause = 50;
        if (r == 0)
            failed = no_stack = 0;
        else {
            ++*(r == -2 ? &no_stack : &failed);
            if (failed + no_stack < 120)
                pause = 10;   /* the car's start: its Bluetooth comes up after 25 to 40 s, the phone right after it */
        }
        for (i = 0; i < pause && !g_stop; ++i)
            usleep(100000);
    }
    say("AA_BT_STOPPED\n");
    g_done = 1;
    return NULL;
}

int aa_bt_start(unsigned short port)
{
    pthread_mutex_lock(&g_m);
    if (g_started) {
        pthread_mutex_unlock(&g_m);
        return 0;
    }
    g_port = port ? port : 5277;
    g_stop = g_done = 0;
    g_uspp_handle = -1;
    g_worker_running = 0;
    g_need_disconnect = 0;
    if (pthread_create(&g_bt_thread, NULL, bt_thread, NULL) != 0) {
        pthread_mutex_unlock(&g_m);
        return -1;
    }
    g_started = 1;
    pthread_mutex_unlock(&g_m);
    return 0;
}

void aa_bt_update(const struct wl_up* up)
{
    pthread_mutex_lock(&g_m);
    if (up)
        g_up = *up;
    else
        memset(&g_up, 0, sizeof(g_up));
    pthread_mutex_unlock(&g_m);
}

void aa_bt_stop(void)
{
    pthread_t t;
    int started;
    pthread_mutex_lock(&g_m);
    started = g_started;
    g_started = 0;
    g_stop = 1;
    t = g_bt_thread;
    pthread_mutex_unlock(&g_m);
    if (started) {
        const long long until = now_ms() + AA_BT_END_MS + 500;
        int n;
        for (n = 0; !g_done && now_ms() < until; ++n) {
            if (n % 10 == 0)
                gcf_wake();
            usleep(20000);
        }
        if (g_done)
            pthread_join(t, NULL);
        else {   /* a stack that answers nothing at all: the program ends without it */
            say("AA_BT_STOP_TIMEOUT\n");
            pthread_detach(t);
        }
    }
}
