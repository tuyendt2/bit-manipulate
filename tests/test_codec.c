#include "check.h"
#include "bbm_codec.h"

int main(void)
{
    uint8_t a[400], b[900], c[400];
    char    text[900];

    for (uint32_t v = 0; v < 65536; v++) {
        char dec[9];
        snprintf(dec, sizeof dec, "%lu", (unsigned long)v);
        uint32_t want = 0;
        for (const char *p = dec; *p; p++) want = want * 16 + (uint32_t)(*p - '0');
        CHECK(bbm_bin_to_bcd(v) == want && bbm_bin16_to_bcd((uint16_t)v) == want && bbm_bcd_to_bin(want) == v);
        CHECK(bbm_popcount32(bbm_gray_encode(v) ^ bbm_gray_encode(v + 1)) == 1);
        CHECK(bbm_gray_decode(bbm_gray_encode(v)) == v);
    }
    CHECK(bbm_bin_to_bcd(99999999) == 0x99999999 && bbm_bcd_to_bin(0x99999999) == 99999999);
    CHECK(bbm_bcd_valid(0x1990) && !bbm_bcd_valid(0x1A) && !bbm_bcd_valid(0xF0000000));
    CHECK(bbm_gray_decode(bbm_gray_encode(0xDEADBEEF)) == 0xDEADBEEF);

    CHECK(bbm_zigzag_encode(0) == 0 && bbm_zigzag_encode(-1) == 1 && bbm_zigzag_encode(1) == 2);
    CHECK(bbm_zigzag_encode(INT64_MIN) == UINT64_MAX && bbm_zigzag_decode(UINT64_MAX) == INT64_MIN);
    for (int i = 0; i < 5000; i++) {
        int64_t v = bbm_u64_to_i64(rng64() >> rng_below(64));
        CHECK(bbm_zigzag_decode(bbm_zigzag_encode(v)) == v);
    }

    /* RFC 4648 test vectors. */
    static const char *const b64[7] = { "", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy" };
    for (size_t n = 0; n < 7; n++) {
        CHECK(bbm_base64_encode(text, (const uint8_t *)"foobar", n) == strlen(b64[n]) && strcmp(text, b64[n]) == 0);
        CHECK(bbm_base64_decode(b, 6, b64[n], strlen(b64[n])) == n && memcmp(b, "foobar", n) == 0);
    }
    CHECK(bbm_base64_decode(b, 9, "Zg=", 3) == BBM_CODEC_ERROR && bbm_base64_decode(b, 9, "Z===", 4) == BBM_CODEC_ERROR);
    CHECK(bbm_base64_decode(b, 9, "Zh==", 4) == BBM_CODEC_ERROR); /* unused bits not zero */
    CHECK(bbm_base64_decode(b, 9, "Zg==Zg==", 8) == BBM_CODEC_ERROR && bbm_base64_decode(b, 1, "Zm9v", 4) == BBM_CODEC_ERROR);

    for (int i = 0; i < 4000; i++) {
        size_t n = rng_below(400);
        rng_fill(a, n);
        if (i % 2) for (size_t k = 1; k < n; k++) if (rng_below(5)) a[k] = a[k - 1];
        bbm_hex_encode(text, a, n);
        CHECK(strlen(text) == 2 * n && bbm_hex_decode(c, n, text, 2 * n) == n && memcmp(a, c, n) == 0);
        size_t m = bbm_base64_encode(text, a, n);
        CHECK(m == (n + 2) / 3 * 4 && bbm_base64_decode(c, n, text, m) == n && memcmp(a, c, n) == 0);
        m = bbm_packbits_encode(b, sizeof b, a, n);
        CHECK(m <= n + (n + 127) / 128 && bbm_packbits_decode(c, n, b, m) == n && memcmp(a, c, n) == 0);
        if (m) CHECK(bbm_packbits_encode(b, m - 1, a, n) == BBM_CODEC_ERROR);
        if (n) CHECK(bbm_packbits_decode(c, n - 1, b, bbm_packbits_encode(b, sizeof b, a, n)) == BBM_CODEC_ERROR);
        rng_fill(b, 30);
        bbm_packbits_decode(c, rng_below(200), b, rng_below(30)); /* garbage must not crash */
        memcpy(c, a, n);
        bbm_pn9_whiten(0x1FF, c, n);
        bbm_pn9_whiten(0x1FF, c, n);
        CHECK(memcmp(a, c, n) == 0);
    }
    CHECK(bbm_hex_decode(a, 9, "0g", 2) == BBM_CODEC_ERROR && bbm_hex_decode(a, 9, "abc", 3) == BBM_CODEC_ERROR);
    CHECK(bbm_hex_decode(a, 9, "aB", 2) == 1 && a[0] == 0xAB);

    /* The classic PackBits example (Apple TN1023). */
    static const uint8_t plain[24] = { 0xAA, 0xAA, 0xAA, 0x80, 0x00, 0x2A, 0xAA, 0xAA, 0xAA, 0xAA, 0x80, 0x00, 0x2A, 0x22,
                                       0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA };
    static const uint8_t packed[15] = { 0xFE, 0xAA, 0x02, 0x80, 0x00, 0x2A, 0xFD, 0xAA, 0x03, 0x80, 0x00, 0x2A, 0x22, 0xF7, 0xAA };
    CHECK(bbm_packbits_encode(b, sizeof b, plain, 24) == 15 && memcmp(b, packed, 15) == 0);

    memset(a, 0, 8); /* start of the PN9 sequence */
    bbm_pn9_whiten(0x1FF, a, 8);
    CHECK(memcmp(a, "\xFF\xE1\x1D\x9A\xED\x85\x33\x24", 8) == 0);
    uint16_t state = 0x1FF;                              /* period 511 = 2^9 - 1 bytes */
    unsigned period = 0;
    do { state = bbm_pn9_whiten(state, a, 1); period++; } while (state != 0x1FF && period < 600);
    CHECK(period == 511);

    bbm_ihex_t rec;
    CHECK(bbm_ihex_parse(&rec, ":0300300002337A1E", 17) && rec.len == 3 && rec.addr == 0x30 && rec.type == 0);
    CHECK(rec.data[0] == 0x02 && rec.data[2] == 0x7A);
    CHECK(bbm_ihex_parse(&rec, ":00000001FF", 11) && rec.type == 1 && rec.len == 0);
    CHECK(!bbm_ihex_parse(&rec, ":0300300002337A1F", 17) && !bbm_ihex_parse(&rec, ":0400300002337A1E", 17));
    CHECK(!bbm_ihex_parse(&rec, ":00", 3) && !bbm_ihex_parse(&rec, "00000001FF", 10));

    CHECK(bbm_manchester_encode(0x00) == 0xAAAA && bbm_manchester_encode(0xFF) == 0x5555);
    CHECK(bbm_manchester_encode(0x80) == 0x6AAA); /* MSB 1 -> 01 first */
    unsigned valid = 0;
    for (uint32_t w = 0; w < 65536; w++) {
        uint8_t v;
        if (bbm_manchester_decode((uint16_t)w, &v)) { valid++; CHECK(bbm_manchester_encode(v) == w); }
    }
    CHECK(valid == 256);

    /* NRZI: compare with toggling bit by bit; USB sync 0x80 is KJKJKJKK. */
    uint8_t enc = 1, dec = 1, level = 1;
    CHECK(bbm_nrzi_encode(0x80, &level) == 0x2A && level == 0);
    for (int i = 0; i < 2000; i++) {
        uint8_t v = (uint8_t)rng32();
        CHECK(bbm_nrzi_decode(bbm_nrzi_encode(v, &enc), &dec) == v && enc == dec);
    }
    for (uint8_t n = 0; n < 16; n++) {
        uint8_t s = bbm_4b5b_encode(n);
        CHECK(bbm_4b5b_decode(s) == n && bbm_popcount32(s) >= 2);
    }
    CHECK(bbm_4b5b_decode(0x00) == -1 && bbm_4b5b_decode(0x1F) == -1);

    for (uint8_t n = 0; n < 16; n++) {
        uint8_t code = bbm_hamming84_encode(n), out = 0xFF;
        CHECK(bbm_hamming84_decode(code, &out) == 0 && out == n);
        for (unsigned i = 0; i < 8; i++) {
            CHECK(bbm_hamming84_decode((uint8_t)(code ^ (1u << i)), &out) == 1 && out == n);
            for (unsigned k = 0; k < i; k++)
                CHECK(bbm_hamming84_decode((uint8_t)(code ^ (1u << i) ^ (1u << k)), &out) == -1);
        }
    }
    CHECK(bbm_majority3(0xF0, 0xCC, 0xAA) == 0xE8);

    static const unsigned forward[5] = { 0, 2, 3, 1, 0 };
    for (int i = 0; i < 4; i++) {
        CHECK(bbm_quadrature_step(forward[i], forward[i + 1]) == 1);
        CHECK(bbm_quadrature_step(forward[i + 1], forward[i]) == -1);
        CHECK(bbm_quadrature_step(forward[i], forward[i]) == 0 && bbm_quadrature_step(forward[i], forward[i] ^ 3) == 0);
    }

    bbm_debounce_t d = { 0, 0, 0 };
    unsigned count[32] = { 0 };
    uint32_t model = 0;
    for (int i = 0; i < 20000; i++) {
        uint32_t s = rng32() & rng32() & rng32();       /* mostly 0 ... */
        if (i / 50 % 2) s = ~s;                         /* ... or mostly 1 */
        uint32_t flips = 0;
        for (unsigned p = 0; p < 32; p++) {
            count[p] = bbm_bit_test32(s, p) != bbm_bit_test32(model, p) ? count[p] + 1 : 0;
            if (count[p] == 4) { flips |= BBM_BIT32(p); count[p] = 0; }
        }
        model ^= flips;
        CHECK(bbm_debounce(&d, s) == flips && d.state == model);
    }

    /* NEC frame: address 0x04, command 0x08, each followed by its complement. */
    uint16_t gaps[33];
    gaps[32] = 1690; /* bit 33 must be ignored */
    for (unsigned i = 0; i < 32; i++) gaps[i] = (UINT32_C(0xF708FB04) >> i) & 1u ? 1690 : 560;
    CHECK(bbm_pulse_distance_decode(gaps, 32, 1125) == 0xF708FB04 && bbm_pulse_distance_decode(gaps, 33, 1125) == 0xF708FB04);
    return check_report("codec");
}
