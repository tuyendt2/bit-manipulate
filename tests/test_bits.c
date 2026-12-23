#include "check.h"
#include "bbm_bits.h"

/* Constant-expression use must compile. */
enum { MASK_OK = BBM_GENMASK32(7, 4) == 0xF0 };

static void check_value(uint32_t v)
{
    unsigned pop = 0, clz = 32, ctz = 32;
    uint32_t mirrored = 0;
    for (unsigned i = 0; i < 32; i++) {
        if (bbm_bit_test32(v, i)) {
            pop++;
            clz = 31 - i;
            if (ctz == 32) ctz = i;
            mirrored |= UINT32_C(1) << (31 - i);
        }
    }
    CHECK(bbm_popcount32(v) == pop);
    CHECK(bbm_parity32(v) == (pop & 1));
    CHECK(bbm_clz32(v) == clz);
    CHECK(bbm_clz32_portable(v) == clz);
    CHECK(bbm_ctz32(v) == ctz);
    CHECK(bbm_reverse32(v) == mirrored);
    CHECK(bbm_is_pow2_32(v) == (pop == 1));
    if (v) CHECK(bbm_log2_32(v) == 31 - clz);

    for (unsigned n = 0; n < 70; n++) {
        uint32_t l = v, r = v;
        for (unsigned k = 0; k < n % 32; k++) {
            l = l * 2u + (l >> 31);
            r = r / 2u + (r % 2u) * UINT32_C(0x80000000);
        }
        CHECK(bbm_rotl32(v, n) == l);
        CHECK(bbm_rotr32(v, n) == r);
        CHECK(bbm_shl32(v, n) == (n < 32 ? (uint32_t)((uint64_t)v << n) : 0));
        CHECK(bbm_shr32(v, n) == (n < 32 ? v >> n : 0));
        int64_t s = bbm_u32_to_i32(v), p = INT64_C(1) << (n > 31 ? 31 : n);
        int64_t floor = s >= 0 ? s / p : -((-s + p - 1) / p);
        CHECK(bbm_asr32((int32_t)s, n) == floor);
    }
}

int main(void)
{
    static const uint32_t edge[] = { 0, 1, 2, 3, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFE, 0xFFFFFFFF,
                                     0x0000FFFF, 0x00010000, 0x55555555, 0xAAAAAAAA };
    CHECK(MASK_OK);
    CHECK(BBM_GENMASK32(31, 0) == UINT32_MAX && BBM_GENMASK32(31, 31) == 0x80000000u && BBM_GENMASK32(0, 0) == 1);
    CHECK(bbm_mask32(0) == 0 && bbm_mask32(1) == 1 && bbm_mask32(31) == 0x7FFFFFFF && bbm_mask32(32) == UINT32_MAX);
    CHECK(bbm_mask64(0) == 0 && bbm_mask64(33) == UINT64_C(0x1FFFFFFFF) && bbm_mask64(64) == UINT64_MAX);
    for (size_t i = 0; i < sizeof edge / sizeof edge[0]; i++) check_value(edge[i]);
    for (int i = 0; i < 3000; i++) check_value(rng32() >> rng_below(32));

    for (int i = 0; i < 100000; i++) {
        uint32_t w = rng32(), v = rng32();
        unsigned pos = rng_below(32), width = 1 + rng_below(32 - pos);
        uint32_t out = bbm_field_set32(w, pos, width, v);
        CHECK(bbm_field_get32(out, pos, width) == (v & bbm_mask32(width)));
        CHECK(((out ^ w) & ~(bbm_mask32(width) << pos)) == 0); /* neighbours untouched */
        uint32_t m = BBM_GENMASK32(pos + width - 1, pos);
        CHECK(m == bbm_mask32(width) << pos);
        CHECK(BBM_FIELD_GET(m, w) == bbm_field_get32(w, pos, width));
        CHECK(((w & ~m) | BBM_FIELD_PREP(m, v)) == out);

        CHECK(bbm_bit_set32(w, pos) == bbm_bit_write32(w, pos, true));
        CHECK(bbm_bit_clear32(w, pos) == bbm_bit_write32(w, pos, false));
        CHECK(bbm_bit_test32(bbm_bit_toggle32(w, pos), pos) != bbm_bit_test32(w, pos));
        CHECK(bbm_merge32(w, v, m) == ((w & ~m) | (v & m)));

        uint32_t low = w & bbm_mask32(width), rot = low;
        unsigned n = rng_below(80);
        for (unsigned k = 0; k < n; k++) rot = ((rot << 1) | (rot >> (width - 1))) & bbm_mask32(width);
        CHECK(bbm_rotl(w, width, n) == rot);
        CHECK(bbm_rotr(rot, width, n) == low);
        CHECK(bbm_reverse_bits(bbm_reverse_bits(w, width), width) == low);

        uint32_t g = 0, s = 0;
        for (unsigned b = 0, k = 0; b < 32; b++) {
            if (!bbm_bit_test32(v, b)) continue;
            g |= (uint32_t)bbm_bit_test32(w, b) << k;
            s |= (uint32_t)bbm_bit_test32(w, k) << b;
            k++;
        }
        CHECK(bbm_gather32(w, v) == g);
        CHECK(bbm_scatter32(w, v) == s);

        uint32_t c = bbm_ceil_pow2_32(w);
        if (w > 0x80000000u) CHECK(c == 0);
        else                 CHECK(bbm_is_pow2_32(c) && c >= w && c / 2 < w);
    }
    CHECK(bbm_ceil_pow2_32(0) == 1 && bbm_ceil_pow2_32(1) == 1 && bbm_ceil_pow2_32(5) == 8);
    CHECK(bbm_swap_fields32(0x12345678, 0, 24, 8) == 0x78345612);
    CHECK(bbm_reverse8(0x01) == 0x80 && bbm_reverse8(0xD0) == 0x0B);

    for (unsigned width = 1; width <= 16; width++)
        for (uint32_t v = 0; v < UINT32_C(1) << width; v++) {
            int32_t want = v >> (width - 1) ? (int32_t)v - (INT32_C(1) << width) : (int32_t)v;
            CHECK(bbm_sext32(v | ~bbm_mask32(width), width) == want);
            CHECK(bbm_sext64(v | ~bbm_mask64(width), width) == want);
        }
    CHECK(bbm_sext32(0x80000000u, 32) == INT32_MIN && bbm_sext32(UINT32_MAX, 32) == -1);
    CHECK(bbm_sext64(UINT64_C(1) << 63, 64) == INT64_MIN && bbm_sext64(UINT64_MAX, 64) == -1);
    return check_report("bits");
}
