/* aa_wifi_tcp.c host test: the phone is gone (Wi-Fi lost), the session ends: its reader, which waits for the phone for up
 * to 20 s, ends at once (aa_tcp_wake). On lwIP as on the head unit; the "air" is an interface that hands each packet back.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Linux; L = local/lwip-STABLE-2_2_1_RELEASE/src, its files as scripts/build_qnx.py's LWIP list:
 *   gcc -std=gnu99 -w -pthread -Isrc/carplay -Isrc/carplay/lwip_port -I$L/include \
 *       src/android_auto/test_aa_tcp_wake_host.c src/android_auto/aa_wifi_tcp.c src/carplay/lwip_port/sys_arch.c \
 *       <lwIP files> -o test_aa_tcp_wake && ./test_aa_tcp_wake
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/sockets.h"
#include "lwip/tcpip.h"

int aa_tcp_listen(unsigned short port);
int aa_tcp_accept(int lfd, unsigned char peer_ip[4], unsigned short* peer_port);
int aa_tcp_connect(const unsigned char ip[4], unsigned short port);
void aa_tcp_setup_session(int fd);
int aa_tcp_transfer(void* context, int input, unsigned char* data, unsigned* size);
void aa_tcp_wake(void* context);
void aa_tcp_close(int fd);

/* what sys_arch.c takes from nbt_carplay or aa_wifi.c */
void cond_init_mono(pthread_cond_t* c)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
}
void deadline_mono(struct timespec* t, unsigned ms)
{
    clock_gettime(CLOCK_MONOTONIC, t);
    t->tv_sec += ms / 1000;
    t->tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t->tv_nsec >= 1000000000L) {
        ++t->tv_sec;
        t->tv_nsec -= 1000000000L;
    }
}
unsigned int cp_rand32(void) { return (unsigned)rand(); }

static volatile int g_air = 1, g_bad;
static struct netif g_if;

static long ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static void check(int ok, const char* what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    g_bad += !ok;
}

static err_t air(struct netif* n, struct pbuf* p, const ip4_addr_t* to)
{
    struct pbuf* q;
    (void)to;
    if (!g_air || !(q = pbuf_alloc(PBUF_RAW, p->tot_len, PBUF_RAM)))
        return ERR_OK;
    pbuf_copy(q, p);
    if (n->input(q, n) != ERR_OK)
        pbuf_free(q);
    return ERR_OK;
}

static err_t setup(struct netif* n)
{
    n->name[0] = n->name[1] = 't';
    n->mtu = 1500;
    n->output = air;
    return ERR_OK;
}

static void ready(void* v) { *(volatile int*)v = 1; }

static int g_car = -1;
static volatile int g_bytes, g_ended;

static void* reader(void* v)
{
    unsigned char b[4096];
    (void)v;
    for (;;) {
        unsigned n = sizeof(b);
        if (!aa_tcp_transfer(&g_car, 1, b, &n))
            break;
        g_bytes += (int)n;
    }
    g_ended = 1;
    return 0;
}

int main(void)
{
    static const unsigned char me[4] = {192, 168, 105, 1};
    static volatile int up;
    ip4_addr_t ip, mask, gw;
    int round, listener;
    setvbuf(stdout, 0, _IOLBF, 0);
    alarm(60);
    tcpip_init(ready, (void*)&up);
    while (!up)
        usleep(1000);
    IP4_ADDR(&ip, 192, 168, 105, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&gw, 0, 0, 0, 0);
    LOCK_TCPIP_CORE();
    netif_add(&g_if, &ip, &mask, &gw, 0, setup, tcpip_input);
    netif_set_default(&g_if);
    netif_set_up(&g_if);
    netif_set_link_up(&g_if);
    UNLOCK_TCPIP_CORE();
    listener = aa_tcp_listen(5277);
    check(listener >= 0, "listening");
    for (round = 0; round < 3; ++round) {   /* the phone there; gone; gone with data of ours it never took */
        pthread_t t;
        long at, woke, closed;
        unsigned n = 3000;
        static unsigned char data[60000];
        unsigned char peer[4];
        unsigned short port;
        int phone;
        g_air = 1;
        g_ended = g_bytes = 0;
        phone = aa_tcp_connect(me, 5277);
        g_car = aa_tcp_accept(listener, peer, &port);
        if (phone < 0 || g_car < 0) {
            check(0, "connected");
            break;
        }
        aa_tcp_setup_session(g_car);
        pthread_create(&t, 0, reader, 0);
        aa_tcp_transfer(&phone, 0, data, &n);
        for (at = ms(); g_bytes < 3000 && ms() - at < 2000;)
            usleep(1000);
        g_air = round == 0;
        if (round == 2) {
            n = 20000;
            aa_tcp_transfer(&g_car, 0, data, &n);
        }
        usleep(700000);
        check(g_bytes == 3000 && !g_ended, "the reader waits for the phone");
        at = ms();
        aa_tcp_wake(&g_car);
        woke = ms() - at;
        pthread_join(t, 0);
        closed = ms() - at;
        aa_tcp_close(g_car);
        printf("     %s: aa_tcp_wake() %ld ms, the reader ended after %ld ms, closed after %ld ms\n",
               round == 0 ? "phone there" : round == 1 ? "phone gone" : "phone gone, 20 KB on their way", woke, closed, ms() - at);
        check(ms() - at < 500, "the session's end does not wait for the phone");
        aa_tcp_close(phone);
    }
    g_air = 1;
    g_car = -1;
    aa_tcp_wake(&g_car);
    check(1, "no connection: nothing to wake");
    puts(g_bad ? "FAILED" : "ALL PASSED");
    return g_bad != 0;
}
