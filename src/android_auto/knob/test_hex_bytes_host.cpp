// Host test of hex_bytes.hpp: the hex of nbt_cluster --textraw.
//   g++ -std=gnu++98 -Wall -Wextra -I. test_hex_bytes_host.cpp -o /tmp/thb && /tmp/thb
#include "hex_bytes.hpp"
#include <stdio.h>

static int g_fail = 0, g_n = 0;

// want: the bytes as hexb::text writes them, "" = refused
static void check(const char* in, const std::string& want) {
    std::vector<uint8_t> v(3, 0xEE);
    const bool ok = hexb::parse(in, v);
    const std::string got = hexb::text(v);
    ++g_n;
    if (ok == !want.empty() && got == want) return;
    ++g_fail;
    printf("FAIL '%s': %s '%s', wanted '%s'\n", in ? in : "(null)", ok ? "taken" : "refused", got.c_str(), want.c_str());
}

int main() {
    check("01414200", "01 41 42 00");
    check("01 41 42 00", "01 41 42 00");
    check("01,41,42,00", "01 41 42 00");
    check(" 00, 010D,  0107 0000 ", "00 01 0D 01 07 00 00");
    check("fF Af", "FF AF");
    check("00", "00");
    check("", "");
    check(0, "");
    check(" , ", "");
    check("0", "");
    check("01 4", "");         // an odd count of digits
    check("014", "");
    check("0 1", "");          // a separator inside a byte
    check("01 4G", "");
    check("01 G4", "");
    check("0x41", "");
    check("01;41", "");
    check("01\n", "");
    check("01-41", "");
    std::string most, want;
    for (size_t i = 0; i < hexb::kMax; ++i) { most += "5A"; want += i ? " 5A" : "5A"; }
    check(most.c_str(), want);
    check((most + "5A").c_str(), "");
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
