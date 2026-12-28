// Host test of aa.chacha20 (Developer Options > "Android Auto: only ChaCha20 (test)"): the head unit's TLS client, AACryptor,
// against a phone made with Mbed TLS (the TLS server, as in Android Auto). SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
//
// Build and run on a PC (Linux, Mbed TLS 3.6.7 built with "make lib" in $M, openssl for a certificate):
//   openssl req -x509 -newkey rsa:2048 -nodes -subj /CN=test -days 30 -keyout /tmp/tk.pem -out /tmp/tc.pem
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/android_auto -I$M/include '-DAA_CHACHA_FILE="/tmp/tch-on"'
//       '-DAA_CHACHA_TRIED="/tmp/tch-tried"' src/android_auto/test_cryptor_chacha_host.cpp $M/library/libmbedtls.a
//       $M/library/libmbedx509.a $M/library/libmbedcrypto.a -o /tmp/tch && /tmp/tch /tmp/tc.pem /tmp/tk.pem
#include "aa_cryptor_mbedtls.cpp"
#include <string>

static int checks, failed;
static void check(const char* what, bool ok) {
    ++checks;
    if (!ok) { ++failed; printf("FAIL %s\n", what); }
}
static bool there(const char* path) { return access(path, F_OK) == 0; }
static void put(const char* path, bool on) {
    if (on) { const int fd = open(path, O_WRONLY | O_CREAT, 0600); if (fd >= 0) close(fd); }
    else unlink(path);
}

typedef std::vector<uint8_t> Bytes;
static const int kAes128[] = { MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, 0 };
static const int kAesFirst[] = { MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
                                 MBEDTLS_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256, 0 };

struct Phone {
    mbedtls_ssl_context ssl; mbedtls_ssl_config config; mbedtls_x509_crt cert; mbedtls_pk_context key;
    mbedtls_entropy_context entropy; mbedtls_ctr_drbg_context rng;
    Bytes in, out;
    static int send(void* c, const unsigned char* d, size_t n) {
        Phone* p = static_cast<Phone*>(c); p->out.insert(p->out.end(), d, d + n); return static_cast<int>(n);
    }
    static int receive(void* c, unsigned char* d, size_t n) {
        Phone* p = static_cast<Phone*>(c);
        if (p->in.empty()) return MBEDTLS_ERR_SSL_WANT_READ;
        if (n > p->in.size()) n = p->in.size();
        memcpy(d, &p->in[0], n); p->in.erase(p->in.begin(), p->in.begin() + n); return static_cast<int>(n);
    }
    Phone(const char* certFile, const char* keyFile, const int* suites) {
        mbedtls_ssl_init(&ssl); mbedtls_ssl_config_init(&config); mbedtls_x509_crt_init(&cert); mbedtls_pk_init(&key);
        mbedtls_entropy_init(&entropy); mbedtls_ctr_drbg_init(&rng);
        int rc = psa_crypto_init();
        rc |= mbedtls_ctr_drbg_seed(&rng, mbedtls_entropy_func, &entropy, NULL, 0);
        rc |= mbedtls_x509_crt_parse_file(&cert, certFile);
        rc |= mbedtls_pk_parse_keyfile(&key, keyFile, NULL, mbedtls_ctr_drbg_random, &rng);
        rc |= mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &rng);
        mbedtls_ssl_conf_ciphersuites(&config, suites);
        mbedtls_ssl_conf_preference_order(&config, MBEDTLS_SSL_SRV_CIPHERSUITE_ORDER_SERVER);   // the phone's own order
        rc |= mbedtls_ssl_conf_own_cert(&config, &cert, &key);
        rc |= mbedtls_ssl_setup(&ssl, &config);
        mbedtls_ssl_set_bio(&ssl, this, send, receive, NULL);
        check("the pretend phone is set up", rc == 0);
    }
    ~Phone() {
        mbedtls_ssl_free(&ssl); mbedtls_ssl_config_free(&config); mbedtls_x509_crt_free(&cert); mbedtls_pk_free(&key);
        mbedtls_ctr_drbg_free(&rng); mbedtls_entropy_free(&entropy);
    }
};

// one connection; the cipher's name, "" when it failed. silent: the phone never answers (it hangs up)
static std::string connect(const char* certFile, const char* keyFile, const int* suites, bool silent = false) {
    nbt::AACryptor unit;
    Phone phone(certFile, keyFile, suites);
    Bytes out;
    check("the unit's side is set up", unit.init());
    if (!unit.startHandshake(out)) return "";
    if (silent) return "";
    bool phoneDone = false;
    for (int i = 0; i < 20 && !(phoneDone && unit.isHandshakeComplete()); ++i) {
        phone.in.insert(phone.in.end(), out.begin(), out.end());
        const int rc = phoneDone ? 0 : mbedtls_ssl_handshake(&phone.ssl);
        if (rc == 0) phoneDone = true;
        const Bytes reply = phone.out;
        phone.out.clear();
        if (!reply.empty() && !unit.isHandshakeComplete() && !unit.processHandshakeData(&reply[0], reply.size(), out)) return "";
        if (rc != 0 && rc != MBEDTLS_ERR_SSL_WANT_READ) return "";
    }
    if (!phoneDone || !unit.isHandshakeComplete()) return "";
    // data both ways, up to a whole record
    for (size_t n = 1; n <= 16384; n = n * 4 + 3) {
        Bytes plain(n), wire, back;
        for (size_t i = 0; i < n; ++i) plain[i] = static_cast<uint8_t>(i * 7 + n);
        check("the phone's record is sent", mbedtls_ssl_write(&phone.ssl, &plain[0], n) == static_cast<int>(n));
        wire = phone.out; phone.out.clear();
        check("the unit reads the phone's data", unit.decrypt(&wire[0], wire.size(), back) && back == plain);
        check("the unit's record is sent", unit.encrypt(&plain[0], n, wire));
        phone.in.insert(phone.in.end(), wire.begin(), wire.end());
        Bytes got(n);
        check("the phone reads the unit's data", mbedtls_ssl_read(&phone.ssl, &got[0], n) == static_cast<int>(n) && got == plain);
    }
    return mbedtls_ssl_get_ciphersuite(&phone.ssl);
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: test certificate key\n"); return 2; }
    const char *c = argv[1], *k = argv[2];
    setenv("NBT_AA_TLS_CERT", c, 1); setenv("NBT_AA_TLS_KEY", k, 1); setenv("NBT_AA_TLS_CA", c, 1);
    setenv("NBT_AA_TLS_PEER", "chain", 1);
    const std::string aes = "TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256", chacha = "TLS-ECDHE-RSA-WITH-CHACHA20-POLY1305-SHA256";
    put(AA_CHACHA_FILE, false); put(AA_CHACHA_TRIED, false);

    check("box off: the phone's own first choice", connect(c, k, kAesFirst) == aes);
    check("box off: a phone with AES alone", connect(c, k, kAes128) == aes);
    check("box off: nothing left behind", !there(AA_CHACHA_TRIED));

    put(AA_CHACHA_FILE, true);
    check("box on: ChaCha20 although the phone would rather have AES", connect(c, k, kAesFirst) == chacha);
    check("box on: nothing left after a good handshake", !there(AA_CHACHA_TRIED));
    check("box on: again", connect(c, k, kAesFirst) == chacha);

    check("box on, a phone without ChaCha20: refused", connect(c, k, kAes128).empty());
    check("... and that is kept", there(AA_CHACHA_TRIED));
    check("... the next connection works, with AES", connect(c, k, kAes128) == aes);
    check("... and the ones after it", connect(c, k, kAesFirst) == aes && there(AA_CHACHA_TRIED));

    put(AA_CHACHA_FILE, false);
    check("unticked: as usual", connect(c, k, kAesFirst) == aes);
    check("... and forgotten", !there(AA_CHACHA_TRIED));
    put(AA_CHACHA_FILE, true);
    check("ticked again: tried again", connect(c, k, kAesFirst) == chacha);

    check("a phone that hangs up without a word", connect(c, k, kAesFirst, true).empty() && there(AA_CHACHA_TRIED));
    check("... the next connection offers everything", connect(c, k, kAesFirst) == aes);
    put(AA_CHACHA_FILE, false); put(AA_CHACHA_TRIED, false);
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
