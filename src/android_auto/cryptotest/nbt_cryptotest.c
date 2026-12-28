/* nbt_cryptotest: how fast the car's processor decrypts what Android Auto sends. Started by Developer Options > Cluster and car
 * tests > "Encryption speed test" (docs/WORKFLOW.md); it ends by itself after about 5 s.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 *
 * Everything an Android Auto phone sends is encrypted. Measured here is AES-128 in GCM mode, on made-up records; which cipher a
 * phone really picked is in oneplus_native's log ("[TLS] cipher"):
 *   today  Mbed TLS's decryption as every program here links it
 *   table  the same gcm.c with its large table, 4 KB a key instead of 256 bytes
 *   sse2   as table, with the multiplication in SSE2 (ghash_sse2.c)
 *   aes    AES-128 alone, in counter mode: what a faster multiplication cannot save
 *   chacha20-poly1305, in the log only: the other cipher a phone may pick (Mbed TLS offers it first), as every program links it
 * table and sse2 are copies in this program only (scripts/mbedtls_gcm_copies.py): how Android Auto decrypts does not change.
 * First each version has to decrypt records that `today` made and a published one, and to refuse a changed tag; if one does
 * not, no numbers.
 *
 * Counted is the fastest of many chunks of 64 KB, in the processor's clock cycles, so that the other programs disturb little.
 * It runs below iDrive (PRIORITY), keeps to itself, opens no device and writes three files: CRYPTOTEST_STATUS for the menu, one
 * line, CRYPTOTEST_LOG with all numbers, and the lock.
 *
 * usage: nbt_cryptotest        exit status 0: measured (or one is running already)
 * Host test: test_cryptotest_host.c.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(__QNXNTO__)
#include <sys/neutrino.h>
#include <sys/syspage.h>
#endif
#include "mbedtls/aes.h"
#include "mbedtls/chachapoly.h"
#include "mbedtls/gcm.h"

#ifndef CRYPTOTEST_STATUS
#define CRYPTOTEST_STATUS "/fs/ram3/nbt-aa-cryptotest"
#define CRYPTOTEST_LOCK "/fs/ram3/nbt-aa-cryptotest.lock"
#define CRYPTOTEST_LOG "/var/opt/hmi/data/rw/NbtAndroidAutoRT/logs/crypto-test.log"
#define CRYPTOTEST_MS 4000        /* no new pass after this; one takes 0.3 s at 3 MB/s */
#endif
#define LOG_LIMIT (64 * 1024)
#define PRIORITY 8                /* iDrive's threads are at 10 */
#define LIMIT_S 30                /* by then something is wrong, or the processor was never free: ended, "failed" */
#define CHUNK 65536
#define RECORD_MAX 16384          /* TLS's largest */
#define AAD_MAX 64

enum { SIZES = 3, MENU_SIZE = 1 };
static const int kSizes[SIZES] = {1024, 4096, RECORD_MAX};   /* the menu shows 4096 */

/* A version of the decryption. Only its own functions look into its context: the copies' is larger than the library's */
struct version {
    void (*init)(mbedtls_gcm_context*);
    int (*setkey)(mbedtls_gcm_context*, mbedtls_cipher_id_t, const unsigned char*, unsigned);
    int (*crypt)(mbedtls_gcm_context*, int, size_t, const unsigned char*, size_t, const unsigned char*, size_t,
                 const unsigned char*, unsigned char*, size_t, unsigned char*);
    int (*decrypt)(mbedtls_gcm_context*, size_t, const unsigned char*, size_t, const unsigned char*, size_t,
                   const unsigned char*, size_t, const unsigned char*, unsigned char*);
    const size_t *size, *table;   /* of the context; where its table of H is */
};
#define COPY(v) \
    void cryptotest_##v##_init(mbedtls_gcm_context*); \
    int cryptotest_##v##_setkey(mbedtls_gcm_context*, mbedtls_cipher_id_t, const unsigned char*, unsigned); \
    int cryptotest_##v##_crypt_and_tag(mbedtls_gcm_context*, int, size_t, const unsigned char*, size_t, const unsigned char*, \
                                       size_t, const unsigned char*, unsigned char*, size_t, unsigned char*); \
    int cryptotest_##v##_auth_decrypt(mbedtls_gcm_context*, size_t, const unsigned char*, size_t, const unsigned char*, \
                                      size_t, const unsigned char*, size_t, const unsigned char*, unsigned char*); \
    extern const size_t cryptotest_##v##_size, cryptotest_##v##_table;
COPY(table)
COPY(sse2)
static const size_t kSize = sizeof(mbedtls_gcm_context), kTable = offsetof(mbedtls_gcm_context, MBEDTLS_PRIVATE(H));

static struct version g_today = {mbedtls_gcm_init, mbedtls_gcm_setkey, mbedtls_gcm_crypt_and_tag, mbedtls_gcm_auth_decrypt,
                                 &kSize, &kTable};
static struct version g_table = {cryptotest_table_init, cryptotest_table_setkey, cryptotest_table_crypt_and_tag,
                                 cryptotest_table_auth_decrypt, &cryptotest_table_size, &cryptotest_table_table};
static struct version g_sse2 = {cryptotest_sse2_init, cryptotest_sse2_setkey, cryptotest_sse2_crypt_and_tag,
                                cryptotest_sse2_auth_decrypt, &cryptotest_sse2_size, &cryptotest_sse2_table};

/* The rows of the log. SSE2 twice: Mbed TLS puts a context anywhere on 8 bytes, ghash_sse2.c is faster with the table on 16,
 * and only the car can say by how much */
enum { TODAY, TABLE, SSE2, SSE2_AT_8, GCMS, AES = GCMS, CHACHA, ROWS };
static struct row {
    const char* name;
    const struct version* v;
    unsigned at;                /* its table's address, modulo 16 */
    mbedtls_gcm_context* c;
    uint64_t best[SIZES];       /* the fastest chunk's cycles; 0: none yet */
} g_rows[ROWS] = {{"today", &g_today, 0, 0, {0}},
                  {"table", &g_table, 0, 0, {0}},
                  {"sse2", &g_sse2, 0, 0, {0}},
                  {"sse2, table on 8", &g_sse2, 8, 0, {0}},
                  {"aes alone", 0, 0, 0, {0}},
                  {"chacha20-poly1305", 0, 0, 0, {0}}};

static mbedtls_aes_context g_aes;
static mbedtls_chachapoly_context g_chacha;
static unsigned char g_plain[RECORD_MAX], g_in[SIZES][CHUNK], g_tags[SIZES][CHUNK / 1024][16];
static unsigned char g_chacha_in[SIZES][CHUNK], g_chacha_tags[SIZES][CHUNK / 1024][16];
static unsigned char g_a[RECORD_MAX + 16], g_b[RECORD_MAX + 16];
static const unsigned char kKey[16] = {1, 8, 15, 22, 29, 36, 43, 50, 57, 64, 71, 78, 85, 92, 99, 106};
static long long g_start;
static int g_passes;

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

#if defined(__QNXNTO__)
static uint64_t cycles(void) { return ClockCycles(); }
static uint64_t cycles_per_second(void) { return SYSPAGE_ENTRY(qtime)->cycles_per_sec; }

/* below iDrive, and on one of the two processors only: each has a cycle counter of its own */
static const char* settle(void)
{
    struct sched_param p;
    int policy;
    if (!(SYSPAGE_ENTRY(cpuinfo)->flags & X86_CPU_SSE2) || !(SYSPAGE_ENTRY(cpuinfo)->flags & X86_CPU_FXSR))
        return "no SSE2";
    if (pthread_getschedparam(pthread_self(), &policy, &p))
        return "priority";
    p.sched_priority = PRIORITY;
    if (pthread_setschedparam(pthread_self(), policy, &p))
        return "priority";
    if (ThreadCtl(_NTO_TCTL_RUNMASK, (void*)(1u << (_syspage_ptr->num_cpu - 1))) == -1)
        return "processor";
    return 0;
}
#else
static uint64_t cycles(void)
{
    unsigned lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}
static uint64_t cycles_per_second(void)
{
    const uint64_t c = cycles();
    const long long t = now_ms();
    while (now_ms() - t < 50)
        ;
    return (cycles() - c) * 1000 / (uint64_t)(now_ms() - t);
}
static const char* settle(void) { return 0; }
#endif

/* cycles per byte times 10 */
static unsigned tenths(int row, int size)
{
    return (unsigned)((g_rows[row].best[size] * 10 + CHUNK / 2) / CHUNK);
}

/* the menu's line. numbers: only with "done" */
static void status(const char* state, int numbers)
{
    const long long now = now_ms();
    char s[200];
    int fd, n, ok;
    n = snprintf(s, sizeof(s), "crypto at=%lld took=%lld today=%u table=%u sse2=%u aes=%u state=%s\n", now / 1000,
                 strcmp(state, "running") ? now - g_start : 0, numbers ? tenths(TODAY, MENU_SIZE) : 0,
                 numbers ? tenths(TABLE, MENU_SIZE) : 0, numbers ? tenths(SSE2, MENU_SIZE) : 0,
                 numbers ? tenths(AES, MENU_SIZE) : 0, state);
    fd = open(CRYPTOTEST_STATUS ".new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return;
    ok = write(fd, s, (size_t)n) == n;
    ok = close(fd) == 0 && ok;
    if (!ok || rename(CRYPTOTEST_STATUS ".new", CRYPTOTEST_STATUS))
        unlink(CRYPTOTEST_STATUS ".new");
}

/* a crash or LIMIT_S: the menu is told, no core file */
static void ended(int sig)
{
    status("failed", 0);
    _exit(128 + sig);
}

/* 0: another one is running. The file's lock goes with its process, also after a crash */
static int only_one(void)
{
    struct flock l;
    char pid[16] = "";
    int n, other;
    const int fd = open(CRYPTOTEST_LOCK, O_RDWR | O_CREAT, 0600);   /* open until the end: closing it would unlock */
    if (fd < 0)
        return 1;
    memset(&l, 0, sizeof(l));
    l.l_type = F_WRLCK;
    l.l_whence = SEEK_SET;
    if (fcntl(fd, F_SETLK, &l) == 0)
        return 1;
    if (errno == EAGAIN || errno == EACCES)
        return 0;
    /* a file system without locks: the process named in the file */
    n = (int)read(fd, pid, sizeof(pid) - 1);
    other = n > 0 ? atoi(pid) : 0;
    if (other > 0 && other != (int)getpid() && (kill(other, 0) == 0 || errno == EPERM))
        return 0;
    n = snprintf(pid, sizeof(pid), "%d\n", (int)getpid());
    if (lseek(fd, 0, SEEK_SET) || ftruncate(fd, 0) || write(fd, pid, (size_t)n) != n)
        printf("%s: not written: %s\n", CRYPTOTEST_LOCK, strerror(errno));
    return 1;
}

/* a context for the row, its table on `at` modulo 16; 64 bytes to spare */
static int place(struct row* r)
{
    unsigned char* p = (unsigned char*)calloc(1, *r->v->size + 64);
    if (!p)
        return 0;
    p += (r->at + 32 - (unsigned)((uintptr_t)(p + *r->v->table) & 15)) & 15;
    r->c = (mbedtls_gcm_context*)p;
    r->v->init(r->c);
    return 1;
}

/* Whether every version decrypts a record of n bytes and refuses it with one bit of the tag changed. `today` makes the
 * record; `off` moves the buffers off their addresses */
static int agree(const unsigned char key[16], const unsigned char iv[12], const unsigned char* aad, size_t aad_n, size_t n,
                 unsigned off)
{
    unsigned char tag[16], counter[16], stream[16];
    unsigned char *a = g_a + off, *b = g_b + (off ^ 5);
    size_t used = 0;
    int i;
    for (i = 0; i < GCMS; ++i)
        if (g_rows[i].v->setkey(g_rows[i].c, MBEDTLS_CIPHER_ID_AES, key, 128))
            return 0;
    if (g_today.crypt(g_rows[TODAY].c, MBEDTLS_GCM_ENCRYPT, n, iv, 12, aad, aad_n, g_plain, a, 16, tag))
        return 0;
    for (i = 0; i < GCMS; ++i) {
        const struct row* r = &g_rows[i];
        memset(b, 0xa5, n);
        if (r->v->decrypt(r->c, n, iv, 12, aad, aad_n, tag, 16, a, b) || memcmp(b, g_plain, n))
            return 0;
        tag[(n + i) & 15] ^= (unsigned char)(1 << (n / 16 + i) % 8);
        if (r->v->decrypt(r->c, n, iv, 12, aad, aad_n, tag, 16, a, b) != MBEDTLS_ERR_GCM_AUTH_FAILED)
            return 0;
        tag[(n + i) & 15] ^= (unsigned char)(1 << (n / 16 + i) % 8);
    }
    /* GCM encrypts in counter mode from 2 on: AES alone must give the same */
    memcpy(counter, iv, 12);
    memcpy(counter + 12, "\0\0\0\2", 4);
    return !mbedtls_aes_setkey_enc(&g_aes, key, 128) &&
           !mbedtls_aes_crypt_ctr(&g_aes, n, &used, counter, stream, a, b) && !memcmp(b, g_plain, n);
}

/* test case 4 of the GCM specification (McGrew and Viega), the one with 20 bytes beside the text */
static int published(const struct row* r)
{
    static const unsigned char key[16] = {0xfe, 0xff, 0xe9, 0x92, 0x86, 0x65, 0x73, 0x1c,
                                          0x6d, 0x6a, 0x8f, 0x94, 0x67, 0x30, 0x83, 0x08};
    static const unsigned char iv[12] = {0xca, 0xfe, 0xba, 0xbe, 0xfa, 0xce, 0xdb, 0xad, 0xde, 0xca, 0xf8, 0x88};
    static const unsigned char aad[20] = {0xfe, 0xed, 0xfa, 0xce, 0xde, 0xad, 0xbe, 0xef, 0xfe, 0xed,
                                          0xfa, 0xce, 0xde, 0xad, 0xbe, 0xef, 0xab, 0xad, 0xda, 0xd2};
    static const unsigned char plain[60] = {
        0xd9, 0x31, 0x32, 0x25, 0xf8, 0x84, 0x06, 0xe5, 0xa5, 0x59, 0x09, 0xc5, 0xaf, 0xf5, 0x26, 0x9a, 0x86, 0xa7, 0xa9, 0x53,
        0x15, 0x34, 0xf7, 0xda, 0x2e, 0x4c, 0x30, 0x3d, 0x8a, 0x31, 0x8a, 0x72, 0x1c, 0x3c, 0x0c, 0x95, 0x95, 0x68, 0x09, 0x53,
        0x2f, 0xcf, 0x0e, 0x24, 0x49, 0xa6, 0xb5, 0x25, 0xb1, 0x6a, 0xed, 0xf5, 0xaa, 0x0d, 0xe6, 0x57, 0xba, 0x63, 0x7b, 0x39};
    static const unsigned char crypt[60] = {
        0x42, 0x83, 0x1e, 0xc2, 0x21, 0x77, 0x74, 0x24, 0x4b, 0x72, 0x21, 0xb7, 0x84, 0xd0, 0xd4, 0x9c, 0xe3, 0xaa, 0x21, 0x2f,
        0x2c, 0x02, 0xa4, 0xe0, 0x35, 0xc1, 0x7e, 0x23, 0x29, 0xac, 0xa1, 0x2e, 0x21, 0xd5, 0x14, 0xb2, 0x54, 0x66, 0x93, 0x1c,
        0x7d, 0x8f, 0x6a, 0x5a, 0xac, 0x84, 0xaa, 0x05, 0x1b, 0xa3, 0x0b, 0x39, 0x6a, 0x0a, 0xac, 0x97, 0x3d, 0x58, 0xe0, 0x91};
    static const unsigned char tag[16] = {0x5b, 0xc9, 0x4f, 0xbc, 0x32, 0x21, 0xa5, 0xdb,
                                          0x94, 0xfa, 0xe9, 0x5a, 0xe7, 0x12, 0x1a, 0x47};
    unsigned char out[60];
    return !r->v->setkey(r->c, MBEDTLS_CIPHER_ID_AES, key, 128) &&
           !r->v->decrypt(r->c, 60, iv, 12, aad, 20, tag, 16, crypt, out) && !memcmp(out, plain, 60);
}

static int all_right(void)
{
    static const unsigned short n[] = {0, 1, 15, 16, 17, 31, 64, 255, 1024, 1389, 4096, RECORD_MAX};
    unsigned char key[16], iv[12], aad[AAD_MAX];
    unsigned i, k;
    for (i = 0; i < GCMS; ++i)
        if (!published(&g_rows[i]))
            return 0;
    for (i = 0; i < sizeof(n) / sizeof(n[0]); ++i) {
        for (k = 0; k < AAD_MAX; ++k)
            aad[k] = (unsigned char)(k * 11 + i);
        for (k = 0; k < 16; ++k)
            key[k] = (unsigned char)(kKey[k] * (2 * i + 3));
        for (k = 0; k < 12; ++k)
            iv[k] = (unsigned char)(k * 5 + i * 17);
        if (!agree(key, iv, aad, i * 23 % (AAD_MAX + 1), n[i], i * 7 & 15))
            return 0;
    }
    return 1;
}

/* ChaCha20-Poly1305 likewise: the published case (the library's own self-test, RFC 8439), a record there and back, a changed
 * tag refused */
static int chacha_right(void)
{
    unsigned char key[32], tag[16];
    int i;
    for (i = 0; i < 32; ++i)
        key[i] = (unsigned char)(i * 7 + 1);
    if (mbedtls_chachapoly_self_test(0) || mbedtls_chachapoly_setkey(&g_chacha, key) ||
        mbedtls_chachapoly_encrypt_and_tag(&g_chacha, 4095, key, key, 13, g_plain, g_a, tag))
        return 0;
    memset(g_b, 0xa5, 4095);
    if (mbedtls_chachapoly_auth_decrypt(&g_chacha, 4095, key, key, 13, tag, g_a, g_b) || memcmp(g_b, g_plain, 4095))
        return 0;
    tag[9] ^= 16;
    return mbedtls_chachapoly_auth_decrypt(&g_chacha, 4095, key, key, 13, tag, g_a, g_b) == MBEDTLS_ERR_CHACHAPOLY_AUTH_FAILED;
}

/* the i-th record's number and header, as long as TLS 1.2's */
static void head(int i, unsigned char iv[12], unsigned char aad[13])
{
    memset(iv, 3, 12);
    iv[11] = (unsigned char)i;
    memset(aad, 9, 13);
    aad[7] = (unsigned char)i;
}

static int prepare(void)
{
    unsigned char iv[12], aad[13];
    int s, i;
    for (i = 0; i < GCMS; ++i)
        if (g_rows[i].v->setkey(g_rows[i].c, MBEDTLS_CIPHER_ID_AES, kKey, 128))
            return 0;
    if (mbedtls_aes_setkey_enc(&g_aes, kKey, 128))
        return 0;
    for (s = 0; s < SIZES; ++s)
        for (i = 0; i < CHUNK / kSizes[s]; ++i) {
            head(i, iv, aad);
            if (g_today.crypt(g_rows[TODAY].c, MBEDTLS_GCM_ENCRYPT, kSizes[s], iv, 12, aad, 13, g_plain,
                              g_in[s] + i * kSizes[s], 16, g_tags[s][i]) ||
                mbedtls_chachapoly_encrypt_and_tag(&g_chacha, kSizes[s], iv, aad, 13, g_plain, g_chacha_in[s] + i * kSizes[s],
                                                   g_chacha_tags[s][i]))
                return 0;
        }
    return 1;
}

/* one chunk, a record after the other; the result goes to one place, as in Mbed TLS's record buffer. 0: decrypted wrongly */
static int chunk(int row, int s)
{
    struct row* r = &g_rows[row];
    const int n = kSizes[s];
    unsigned char iv[12], aad[13], counter[16], stream[16];
    size_t used;
    uint64_t t = cycles();
    int i, bad = 0;
    for (i = 0; i < CHUNK / n; ++i) {
        const unsigned char* in = g_in[s] + i * n;
        head(i, iv, aad);
        if (row == CHACHA) {
            bad |= mbedtls_chachapoly_auth_decrypt(&g_chacha, n, iv, aad, 13, g_chacha_tags[s][i], g_chacha_in[s] + i * n, g_a);
        } else if (row != AES) {
            bad |= r->v->decrypt(r->c, n, iv, 12, aad, 13, g_tags[s][i], 16, in, g_a);
        } else {
            used = 0;
            memcpy(counter, iv, 12);
            memcpy(counter + 12, "\0\0\0\2", 4);
            bad |= mbedtls_aes_crypt_ctr(&g_aes, n, &used, counter, stream, in, g_a);
        }
    }
    t = cycles() - t;
    if (!r->best[s] || t < r->best[s])
        r->best[s] = t;
    return !bad && !memcmp(g_a, g_plain, n);
}

static const char* run(void)
{
    unsigned x = 12345;
    int i, s;
    for (i = 0; i < RECORD_MAX; ++i) {
        x = x * 1103515245u + 12345u;
        g_plain[i] = (unsigned char)(x >> 16);
    }
    mbedtls_aes_init(&g_aes);
    mbedtls_chachapoly_init(&g_chacha);
    for (i = 0; i < GCMS; ++i)
        if (!place(&g_rows[i]))
            return "failed";
    if (!all_right() || !chacha_right())
        return "wrong";
    if (!prepare())
        return "failed";
    do {
        for (s = 0; s < SIZES; ++s)
            for (i = 0; i < ROWS; ++i)
                if (!chunk(i, s))
                    return "wrong";
        ++g_passes;
    } while (now_ms() - g_start < CRYPTOTEST_MS);
    return "done";
}

/* all numbers to stdout and to the log, if its folder is there and it is not full */
static void report(const char* state, const char* why)
{
    char s[1500], day[32];
    const time_t t = time(0);
    const double hz = (double)cycles_per_second();
    struct stat st;
    FILE* f;
    size_t n;
    int i, k;
    strftime(day, sizeof(day), "%Y-%m-%d %H:%M:%S", localtime(&t));
    n = (size_t)snprintf(s, sizeof(s), "%s encryption speed test: %s%s%s, %d passes in %lld ms, processor %.1f MHz\n", day,
                         state, why ? ", " : "", why ? why : "", g_passes, now_ms() - g_start, hz / 1e6);
    if (!strcmp(state, "done")) {
        n += (size_t)snprintf(s + n, sizeof(s) - n, "  %-18s", "cycles/byte (MB/s)");
        for (k = 0; k < SIZES; ++k)
            n += (size_t)snprintf(s + n, sizeof(s) - n, " %8d bytes", kSizes[k]);
        for (i = 0; i < ROWS; ++i) {
            n += (size_t)snprintf(s + n, sizeof(s) - n, "\n  %-18s", g_rows[i].name);
            for (k = 0; k < SIZES; ++k)
                n += (size_t)snprintf(s + n, sizeof(s) - n, " %6.1f (%5.1f)", tenths(i, k) / 10.0,
                                      hz * CHUNK / (double)g_rows[i].best[k] / 1e6);
        }
        n += (size_t)snprintf(s + n, sizeof(s) - n, "\n");
    }
    fputs(s, stdout);
    if (stat(CRYPTOTEST_LOG, &st) == 0 && st.st_size >= LOG_LIMIT)
        return;
    f = fopen(CRYPTOTEST_LOG, "a");
    if (f) {
        fputs(s, f);
        fclose(f);
    }
}

int main(void)
{
    static const int kEnds[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGALRM, SIGTERM, SIGHUP, SIGINT};
    struct rlimit none;
    const char *state = "failed", *why;
    unsigned i;
    memset(&none, 0, sizeof(none));
    setrlimit(RLIMIT_CORE, &none);   /* first of all: a core file can restart the head unit */
    if (!only_one()) {
        printf("one is running already\n");
        return 0;
    }
    g_start = now_ms();
    for (i = 0; i < sizeof(kEnds) / sizeof(kEnds[0]); ++i)
        signal(kEnds[i], ended);
    alarm(LIMIT_S);
    status("running", 0);
    why = settle();
    if (!why)
        state = run();
    alarm(0);
    status(state, !strcmp(state, "done"));
    report(state, why);
    return strcmp(state, "done") != 0;
}
