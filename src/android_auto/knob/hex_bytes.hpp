// hex_bytes.hpp - nbt_cluster --textraw: the bytes of a text command as typed in hex ("00 01 0D 00 00", "00,010D,0000").
// Spaces and commas may stand between bytes, not inside one.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace hexb {

const size_t kMax = 255;   // TextareaSetText takes a String(255) (docs/CLUSTER-HUDTERMINAL.md)

inline int digit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}
// false (out empty): no byte at all, half a byte, more than kMax, or a character that is neither hex nor a separator
inline bool parse(const char* s, std::vector<uint8_t>& out) {
    out.clear();
    std::vector<uint8_t> v;
    while (s && *s) {
        if (*s == ' ' || *s == ',') { ++s; continue; }
        const int hi = digit(s[0]), lo = hi < 0 ? -1 : digit(s[1]);
        if (lo < 0 || v.size() == kMax) return false;
        v.push_back((uint8_t)(hi << 4 | lo));
        s += 2;
    }
    if (v.empty()) return false;
    out.swap(v);
    return true;
}
inline std::string text(const std::vector<uint8_t>& v) {   // "00 01 0D"
    static const char d[] = "0123456789ABCDEF";
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) s += ' ';
        s += d[v[i] >> 4]; s += d[v[i] & 15];
    }
    return s;
}

}  // namespace hexb
