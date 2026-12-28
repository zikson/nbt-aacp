/* GHASH's multiplication by the key's H with SSE2, for nbt_cryptotest's copy of Mbed TLS's gcm.c
 * (scripts/mbedtls_gcm_copies.py).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 *
 * Built with -msse2, this file only. H is the table Mbed TLS makes with MBEDTLS_GCM_LARGE_TABLE: H[b] = H times the byte b.
 *
 * The large table's method (Shoup, 8 bits at a time) is: from the last byte to the first, z = z times x^8 + H[byte]. In
 * memory order "times x^8" moves every byte to the next place. The byte that falls out at the end has to be put back at the
 * front, reduced by the field's polynomial; Mbed TLS does that at each of the 15 steps. Here the bytes that fall out are
 * collected in a second register and reduced once at the end.
 *
 * Nothing is assumed about addresses: gcm.c's table is an array of uint64_t, on 8 bytes. On a 16-byte address the loads are
 * the aligned ones, else two halves each (the Atom takes several times longer for movdqu than for either). QNX's stacks are
 * not on 16 bytes, so the function aligns its own.
 */
#include <emmintrin.h>
#include <stdint.h>

void cryptotest_ghash_sse2(uint8_t* output, const uint8_t* x, uint64_t H[256][2]);

#define HALVES(p) \
    _mm_castps_si128(_mm_loadh_pi(_mm_castsi128_ps(_mm_loadl_epi64((const __m128i*)(p))), (const __m64*)(p) + 1))
#define WHOLE(p) _mm_load_si128((const __m128i*)(p))

/* One step: z's last byte to the front of out, z times x^8, plus the entry of byte i. An entry's place (counted in 8-byte
 * numbers) is worked out one step ahead: the Atom runs instructions in their order and waits 3 cycles for an address made
 * just before. The compiler would put that off until it is needed; KEEP and -fno-schedule-insns2 (build_qnx.py) stop it. */
#define KEEP(v) __asm__("" : "+r"(v))
#define STEP(LOAD, i) \
    here = ahead; \
    ahead = x[(i) ? (i) - 1 : 0]; \
    KEEP(ahead); \
    last = _mm_srli_si128(z, 15); \
    ahead += ahead; \
    KEEP(ahead); \
    out = _mm_slli_si128(out, 1); \
    z = _mm_slli_si128(z, 1); \
    out = _mm_xor_si128(out, last); \
    z = _mm_xor_si128(z, LOAD(h + here));
#define STEPS(LOAD) \
    z = LOAD(h + 2u * x[15]); \
    STEP(LOAD, 14) STEP(LOAD, 13) STEP(LOAD, 12) STEP(LOAD, 11) STEP(LOAD, 10) STEP(LOAD, 9) STEP(LOAD, 8) \
    STEP(LOAD, 7) STEP(LOAD, 6) STEP(LOAD, 5) STEP(LOAD, 4) STEP(LOAD, 3) STEP(LOAD, 2) STEP(LOAD, 1) STEP(LOAD, 0)

/* output may be x */
__attribute__((force_align_arg_pointer, noinline))
void cryptotest_ghash_sse2(uint8_t* output, const uint8_t* x, uint64_t H[256][2])
{
    const uint64_t* h = H[0];
    unsigned here, ahead = 2u * x[14];
    __m128i z, out = _mm_setzero_si128(), last, next, twice, half;
    if (((uintptr_t)H & 15) == 0) {
        STEPS(WHOLE)
    } else {
        STEPS(HALVES)
    }
    /* out times x^128, which is 1 + x + x^2 + x^7. Its 15 bytes leave room, so nothing falls out again. "Times x" moves
     * every bit one place to the right, a byte's lowest one to the next byte's highest: >> 1, 2 and 7 in the byte, and
     * << 7, 6 and 1 of the byte before (next). SSE2 shifts no bytes, hence the masks. */
    next = _mm_slli_si128(out, 1);
    twice = _mm_add_epi8(next, next);
    half = _mm_and_si128(_mm_srli_epi16(out, 1), _mm_set1_epi8(0x7f));
    half = _mm_xor_si128(half, _mm_and_si128(_mm_srli_epi16(half, 1), _mm_set1_epi8(0x3f)));   /* >> 1 and >> 2 */
    z = _mm_xor_si128(z, _mm_xor_si128(out, half));
    z = _mm_xor_si128(z, _mm_and_si128(_mm_srli_epi16(out, 7), _mm_set1_epi8(0x01)));
    z = _mm_xor_si128(z, twice);
    z = _mm_xor_si128(z, _mm_and_si128(_mm_slli_epi16(_mm_xor_si128(next, twice), 6), _mm_set1_epi8((char)0xc0)));
    _mm_storel_epi64((__m128i*)output, z);
    _mm_storeh_pi((__m64*)output + 1, _mm_castsi128_ps(z));
}
