/* Host test of nbt_cryptotest: its three versions of AES-128-GCM decrypt alike and refuse a changed tag, and the program's
 * status line, log, lock and failures.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 *
 * Linux with gcc -m32, in src/android_auto/cryptotest of a build's work folder (build/qnx-build-<time>/work; there are the
 * copies of gcm.c too, scripts/mbedtls_gcm_copies.py). It writes test-crypto-* into the current folder.
 *   M=../../../mbedtls-3.6.7
 *   F="-m32 -march=i686 -O2 -std=gnu99 -fno-strict-aliasing -Wall -Wextra -I$M/library -I$M/include"
 *   gcc $F -msse2 -c ghash_sse2.c
 *   gcc $F test_cryptotest_host.c cryptotest_gcm_table.c cryptotest_gcm_sse2.c ghash_sse2.o \
 *       $(ls $M/library/{gcm,aes,cipher,cipher_wrap,constant_time,platform_util,chachapoly,chacha20,poly1305}.c) \
 *       -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all -o test_cryptotest && ./test_cryptotest
 * The toolchain's objects can be linked instead of the .c files: with them the car compiler's output is tested.
 */
#define CRYPTOTEST_STATUS "test-crypto-status"
#define CRYPTOTEST_LOCK "test-crypto-lock"
#define CRYPTOTEST_LOG "test-crypto-logs/crypto-test.log"
#define CRYPTOTEST_MS g_ms
static int g_ms = 300;
#include <errno.h>
#include <fcntl.h>
static int g_no_locks;   /* a file system that has none */
static int set_lock(int fd, int what, struct flock* l)
{
    errno = ENOSYS;
    return g_no_locks ? -1 : fcntl(fd, what, l);
}
#define fcntl set_lock
#define main cryptotest_main
#include "nbt_cryptotest.c"
#undef main
#undef fcntl
#include <sys/wait.h>

static int g_fail, g_n;
static void check(const char* what, int ok)
{
    ++g_n;
    if (!ok) {
        ++g_fail;
        printf("FAIL %s\n", what);
    }
}

static unsigned g_seed = 4711;
static unsigned rnd(void)
{
    g_seed = g_seed * 1103515245u + 12345u;
    return g_seed >> 8;
}

/* random keys, numbers, sizes, addresses: every version against `today`, and `today` against the published case */
static void versions(int random_ones)
{
    unsigned char key[16], iv[12], aad[AAD_MAX];
    int i, k, bad = 0;
    for (i = 0; i < RECORD_MAX; ++i)
        g_plain[i] = (unsigned char)rnd();
    mbedtls_aes_init(&g_aes);
    for (i = 0; i < GCMS; ++i) {
        check("a context", place(&g_rows[i]));
        check("its table's address", (((uintptr_t)g_rows[i].c + *g_rows[i].v->table) & 15) == g_rows[i].at);
        check(g_rows[i].name, published(&g_rows[i]));
    }
    check("the program's own records", all_right());
    for (i = 0; i < 600 + random_ones; ++i) {
        /* first every size to 599 in turn, then any */
        const unsigned n = i < 600 ? (unsigned)i : rnd() % (RECORD_MAX + 1);
        const unsigned aad_n = i < 600 ? n % (AAD_MAX + 1) : rnd() % (AAD_MAX + 1);
        const unsigned off = i < 600 ? n / 5 & 15 : rnd() & 15;
        for (k = 0; k < 16; ++k)
            key[k] = (unsigned char)rnd();
        for (k = 0; k < 12; ++k)
            iv[k] = (unsigned char)rnd();
        for (k = 0; k < AAD_MAX; ++k)
            aad[k] = (unsigned char)rnd();
        if (!agree(key, iv, aad, aad_n, n, off) && !bad++)
            printf("first wrong one: %d, %u bytes, %u beside them, moved by %u\n", i, n, aad_n, off);
    }
    check("the largest record", agree(key, iv, aad, AAD_MAX, RECORD_MAX, 15));
    check("every record", !bad);
    /* the multiplication alone, its table on every address uint64_t can have (4 of 16 here), output in place or not */
    for (i = 0; i < 2000; ++i) {
        static uint64_t room[4 + 512];
        uint64_t(*h)[2] = (uint64_t(*)[2])((unsigned char*)room + (16 - ((uintptr_t)room & 15)) % 16 + 4 * (i & 3));
        void cryptotest_ghash_sse2(uint8_t*, const uint8_t*, uint64_t[256][2]);
        unsigned char x[17], y[17], z[17];
        mbedtls_gcm_context* c = g_rows[TABLE].c;
        for (k = 0; k < 16; ++k)
            key[k] = (unsigned char)rnd();
        for (k = 0; k < 17; ++k)
            x[k] = y[k] = (unsigned char)rnd();
        g_table.setkey(c, MBEDTLS_CIPHER_ID_AES, key, 128);
        memcpy(h, (unsigned char*)c + *g_table.table, 4096);
        cryptotest_ghash_sse2(z + 1, x + 1, h);
        cryptotest_ghash_sse2(y + 1, y + 1, h);
        bad += memcmp(y + 1, z + 1, 16) != 0;
    }
    check("the multiplication on every address, and in place", !bad);
}

static char g_text[4096];
static const char* text(const char* path)
{
    FILE* f = fopen(path, "r");
    size_t n = 0;
    if (f) {
        n = fread(g_text, 1, sizeof(g_text) - 1, f);
        fclose(f);
    }
    g_text[n] = 0;
    return g_text;
}

/* the status line, exactly as the menu reads it */
static int line(const char* state, int numbers)
{
    const char* s = text(CRYPTOTEST_STATUS);
    char again[200], word[20];
    long at;
    int took, today, table, sse2, aes, zero;
    if (sscanf(s, "crypto at=%ld took=%d today=%d table=%d sse2=%d aes=%d state=%19s", &at, &took, &today, &table, &sse2, &aes,
               word) != 7)
        return 0;
    snprintf(again, sizeof(again), "crypto at=%ld took=%d today=%d table=%d sse2=%d aes=%d state=%s\n", at, took, today, table,
             sse2, aes, state);
    zero = !today && !table && !sse2 && !aes;
    return !strcmp(s, again) && at <= now_ms() / 1000 && at >= now_ms() / 1000 - 5 && took >= 0 && took < 20000 &&
           (numbers ? today > 0 && table > 0 && sse2 > 0 && aes > 0 && took >= g_ms : zero);
}

/* the program in a process of its own; before(): what is different there. Returns its exit status, -1 if it was killed */
static int program(void (*before)(void))
{
    int st;
    pid_t p;
    fflush(stdout);
    p = fork();
    if (!p) {
        if (!freopen("test-crypto-out", "w", stdout))
            _exit(99);
        if (before)
            before();
        exit(cryptotest_main());
    }
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int lazy(mbedtls_gcm_context* c, size_t n, const unsigned char* iv, size_t iv_n, const unsigned char* aad, size_t aad_n,
                const unsigned char* tag, size_t tag_n, const unsigned char* in, unsigned char* out)
{
    cryptotest_table_auth_decrypt(c, n, iv, iv_n, aad, aad_n, tag, tag_n, in, out);
    return 0;   /* takes every tag */
}
static int crash(mbedtls_gcm_context* c, mbedtls_cipher_id_t id, const unsigned char* key, unsigned bits)
{
    (void)c, (void)id, (void)key, (void)bits;
    raise(SIGSEGV);
    return 0;
}
static int endless(mbedtls_gcm_context* c, mbedtls_cipher_id_t id, const unsigned char* key, unsigned bits)
{
    (void)c, (void)id, (void)key, (void)bits;
    alarm(1);
    pause();
    return 0;
}
static void takes_every_tag(void) { g_table.decrypt = lazy; }
static void crashes(void) { g_sse2.setkey = crash; }
static void never_ends(void) { g_sse2.setkey = endless; }

/* a second one is refused while the first runs, not after the first was killed */
static void two(void)
{
    struct stat st;
    int pipes[2];
    char c;
    pid_t p;
    if (pipe(pipes))
        return;
    fflush(stdout);
    p = fork();
    if (!p) {
        c = only_one() ? '1' : '0';
        while (write(pipes[1], &c, 1) == 1)
            pause();
    }
    check("the first may run", read(pipes[0], &c, 1) == 1 && c == '1');
    unlink(CRYPTOTEST_STATUS);
    check("the second ends", program(0) == 0 && strstr(text("test-crypto-out"), "one is running already"));
    check("and leaves the status alone", stat(CRYPTOTEST_STATUS, &st) != 0);
    kill(p, SIGKILL);
    waitpid(p, 0, 0);
    check("after the first was killed", program(0) == 0 && line("done", 1));
}

static void whole(void)
{
    struct stat st;
    int i;
    FILE* f;
    unlink(CRYPTOTEST_LOG);
    rmdir("test-crypto-logs");
    unlink(CRYPTOTEST_STATUS);

    check("without the log's folder: measured", program(0) == 0 && line("done", 1));
    check("no log then", stat(CRYPTOTEST_LOG, &st) != 0);
    printf("%s", text(CRYPTOTEST_STATUS));
    printf("%s", text("test-crypto-out"));
    check("no .new left", access(CRYPTOTEST_STATUS ".new", F_OK) != 0);

    mkdir("test-crypto-logs", 0700);
    check("with it", program(0) == 0 && line("done", 1));
    check("the log is what it prints", strlen(text(CRYPTOTEST_LOG)) > 300 && strstr(g_text, "sse2, table on 8") != 0);
    check("the log has the other cipher too", strstr(g_text, "\n  chacha20-poly1305 ") != 0);
    check("a wrong version", program(takes_every_tag) == 1 && line("wrong", 0));
    check("a crash", program(crashes) == 128 + SIGSEGV && line("failed", 0));
    check("no end", program(never_ends) == 128 + SIGALRM && line("failed", 0));

    two();
    unlink(CRYPTOTEST_LOCK);
    g_no_locks = 1;
    two();

    f = fopen(CRYPTOTEST_LOG, "w");
    for (i = 0; f && i < LOG_LIMIT; ++i)
        fputc('x', f);
    if (f)
        fclose(f);
    check("a full log", program(0) == 0 && stat(CRYPTOTEST_LOG, &st) == 0 && st.st_size == LOG_LIMIT);

    status("running", 0);
    check("running", line("running", 0) && strstr(g_text, " took=0 "));
    unlink(CRYPTOTEST_LOG);
    rmdir("test-crypto-logs");
    unlink(CRYPTOTEST_STATUS);
    unlink(CRYPTOTEST_LOCK);
    unlink("test-crypto-out");
}

int main(void)
{
    versions(2000);
    whole();
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
