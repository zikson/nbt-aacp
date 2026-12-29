# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Two copies of Mbed TLS's gcm.c for nbt_cryptotest only (src/android_auto/cryptotest): the car measures them beside the
library's own.
  table  with MBEDTLS_GCM_LARGE_TABLE: 4 KB of table a key instead of 256 bytes
  sse2   the same, its multiplication replaced by src/android_auto/cryptotest/ghash_sse2.c
Their functions have names of their own (mbedtls_gcm_setkey is cryptotest_table_setkey), so all three are in one program.
The library itself stays as it is: every other program links the unchanged gcm.c.
"""
import re

NAMES = {"table": "cryptotest_gcm_table.c", "sse2": "cryptotest_gcm_sse2.c"}
FUNCTIONS = ["init", "setkey", "starts", "update_ad", "update", "finish", "crypt_and_tag", "auth_decrypt", "free"]


def _one(source, text):
    if source.count(text) != 1:
        raise ValueError("Mbed TLS gcm.c changed: " + text.strip().split("\n")[0])
    return source.index(text)


def copy(source, version):
    """gcm.c's text as the copy "table" or "sse2"; its licence header stays."""
    names = re.findall(r"^(?:int|void) mbedtls_gcm_(\w+)\(", source, re.M)
    if names != FUNCTIONS + ["self_test"]:
        raise ValueError("Mbed TLS gcm.c changed: its functions are " + ", ".join(names))
    if version == "sse2":
        a = _one(source, "static const uint16_t last8[256] = {\n")
        b = _one(source, "#else\n/*\n * Shoup's method for multiplication use this table with\n")
        source = (source[:a] + "void cryptotest_ghash_sse2(uint8_t *output, const uint8_t *x, uint64_t H[256][2]);\n"
                  "#define gcm_mult_largetable cryptotest_ghash_sse2\n" + source[b:])
    a = _one(source, '#include "common.h"\n')
    prefix = "cryptotest_%s_" % version
    return (source[:a] + "/* nbt_cryptotest's copy \"%s\", made by scripts/mbedtls_gcm_copies.py */\n" % version
            + "#define MBEDTLS_GCM_LARGE_TABLE\n"
            + "".join("#define mbedtls_gcm_%s %s%s\n" % (name, prefix, name) for name in FUNCTIONS)
            + '#include "common.h"\n#undef MBEDTLS_SELF_TEST\n#include <stddef.h>\n'
            + source[a + len('#include "common.h"\n'):]
            + "\n/* for nbt_cryptotest, which sees the library's smaller context: this one's size, and where its table is */\n"
              "const size_t %ssize = sizeof(mbedtls_gcm_context);\n"
              "const size_t %stable = offsetof(mbedtls_gcm_context, MBEDTLS_PRIVATE(H));\n" % (prefix, prefix))
