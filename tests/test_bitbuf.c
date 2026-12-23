#include "check.h"
#include "bbm_bitbuf.h"

/* One bit at a time, straight from the definitions in the header comment. */
static unsigned bit_lsb0(const uint8_t *b, size_t p) { return ((unsigned)b[p / 8] >> (p % 8)) & 1u; }
static unsigned bit_msb0(const uint8_t *b, size_t p) { return ((unsigned)b[p / 8] >> (7 - p % 8)) & 1u; }

/* Motorola signal from the DBC rule: begin at the MSB, go down inside the
 * byte, continue at bit 7 of the next byte. */
static uint64_t motorola_walk(const uint8_t *d, unsigned start, unsigned len)
{
    uint64_t v = 0;
    while (len--) {
        v = v * 2 + bit_lsb0(d, start);
        start = start % 8 == 0 ? start + 15 : start - 1;
    }
    return v;
}

static bbm_signal_t sig(unsigned start, unsigned len, bbm_byte_order_t order, bool is_signed, float f, float o)
{
    bbm_signal_t s;
    s.start = (uint16_t)start; s.len = (uint8_t)len; s.order = order;
    s.is_signed = is_signed; s.factor = f; s.offset = o;
    return s;
}

int main(void)
{
    uint8_t buf[24], old[24];
    for (int i = 0; i < 60000; i++) {
        unsigned len = rng_below(65), pos = rng_below((unsigned)(192 - len) + 1);
        uint64_t v = rng64(), l = 0, m = 0;
        rng_fill(buf, sizeof buf);
        for (unsigned k = 0; k < len; k++) {
            l |= (uint64_t)bit_lsb0(buf, pos + k) << k;
            m = m * 2 + bit_msb0(buf, pos + k);
        }
        CHECK(bbm_get_lsb0(buf, pos, len) == l);
        CHECK(bbm_get_msb0(buf, pos, len) == m);

        memcpy(old, buf, sizeof buf);
        bbm_put_lsb0(buf, pos, len, v);
        CHECK(bbm_get_lsb0(buf, pos, len) == (v & bbm_mask64(len)));
        bbm_put_lsb0(buf, pos, len, l);
        CHECK(memcmp(old, buf, sizeof buf) == 0); /* nothing else changed */
        bbm_put_msb0(buf, pos, len, v);
        CHECK(bbm_get_msb0(buf, pos, len) == (v & bbm_mask64(len)));
        bbm_put_msb0(buf, pos, len, m);
        CHECK(memcmp(old, buf, sizeof buf) == 0);
    }

    /* Every start bit and length in an 8-byte frame, both byte orders. */
    unsigned fits_i = 0, fits_m = 0;
    for (unsigned start = 0; start < 64; start++)
        for (unsigned len = 1; len <= 64; len++) {
            bbm_signal_t a = sig(start, len, BBM_INTEL, false, 1, 0), b = sig(start, len, BBM_MOTOROLA, false, 1, 0);
            rng_fill(buf, 8);
            CHECK(bbm_signal_fits(&a, 8) == (start + len <= 64));
            if (bbm_signal_fits(&a, 8)) {
                fits_i++;
                CHECK(bbm_can8_get_intel(bbm_load_le64(buf), start, len) == bbm_signal_get_raw(&a, buf));
            }
            if (bbm_signal_fits(&b, 8)) {
                fits_m++;
                uint64_t want = motorola_walk(buf, start, len);
                CHECK(bbm_signal_get_raw(&b, buf) == want);
                CHECK(bbm_can8_get_motorola(bbm_load_be64(buf), start, len) == want);
                unsigned lsb = start;
                for (unsigned k = 1; k < len; k++) lsb = lsb % 8 == 0 ? lsb + 15 : lsb - 1;
                CHECK(bbm_motorola_start_from_lsb((uint16_t)lsb, len) == start);
                memset(buf, 0, 8);
                bbm_signal_put_raw(&b, buf, want);
                CHECK(motorola_walk(buf, start, len) == want);
            }
        }
    CHECK(fits_i == 64 * 65 / 2 && fits_m == 64 * 65 / 2);

    /* Example message of the cantools documentation (motohawk.dbc). */
    bbm_signal_t temp = sig(0, 12, BBM_MOTOROLA, true, 0.01f, 250.0f);
    bbm_signal_t radius = sig(6, 6, BBM_MOTOROLA, false, 0.1f, 0.0f);
    bbm_signal_t enable = sig(7, 1, BBM_MOTOROLA, false, 1.0f, 0.0f);
    memset(buf, 0, 8);
    bbm_signal_encode(&temp, buf, 250.55f);
    bbm_signal_encode(&radius, buf, 3.2f);
    bbm_signal_encode(&enable, buf, 1.0f);
    CHECK(memcmp(buf, "\xC0\x06\xE0\0\0\0\0\0", 8) == 0);
    CHECK(bbm_signal_decode(&temp, buf) > 250.549f && bbm_signal_decode(&temp, buf) < 250.551f);

    for (uint8_t n = 0; n <= 64; n++) {
        uint8_t dlc = bbm_canfd_len_to_dlc(n);
        CHECK(bbm_canfd_dlc_to_len(dlc) >= n && (dlc == 0 || bbm_canfd_dlc_to_len((uint8_t)(dlc - 1)) < n));
    }

    /* Encoding: rounding, saturation, NaN. */
    bbm_signal_t s8 = sig(3, 8, BBM_INTEL, true, 1, 0), u8 = sig(3, 8, BBM_INTEL, false, 1, 0);
    bbm_signal_t s64 = sig(0, 64, BBM_INTEL, true, 1, 0), u64 = sig(0, 64, BBM_INTEL, false, 1, 0);
    bbm_signal_t s1 = sig(5, 1, BBM_MOTOROLA, true, 1, 0), u24 = sig(0, 24, BBM_INTEL, false, 1, 0);
    float nan = bbm_f32_from_bits(0x7FC00000);
#define ENC(s, x) (bbm_signal_encode(&(s), buf, (x)), bbm_signal_get_raw(&(s), buf))
#define ENCS(s, x) bbm_sext64(ENC(s, x), (s).len)
    CHECK(ENCS(s8, 126.4f) == 126 && ENCS(s8, 126.5f) == 127 && ENCS(s8, 1e9f) == 127);
    CHECK(ENCS(s8, -127.5f) == -128 && ENCS(s8, -1e9f) == -128 && ENCS(s8, -0.4f) == 0 && ENCS(s8, nan) == -128);
    CHECK(ENC(u8, 254.5f) == 255 && ENC(u8, 300.0f) == 255 && ENC(u8, -3.0f) == 0 && ENC(u8, nan) == 0);
    CHECK(ENC(u8, 0.49999997f) == 0);          /* x + 0.5f would give 1 */
    CHECK(ENC(u24, 8388609.0f) == 8388609);    /* x + 0.5f would give 8388610 */
    CHECK(ENCS(s64, 1e30f) == INT64_MAX && ENCS(s64, -1e30f) == INT64_MIN && ENCS(s64, -5.0f) == -5);
    CHECK(ENC(u64, 1e30f) == UINT64_MAX && ENC(u64, 9223372036854775808.0f) == UINT64_C(1) << 63);
    CHECK(ENCS(s1, 5.0f) == 0 && ENCS(s1, -1.0f) == -1);

    /* Streams: write random fields, read them back, both orders. */
    for (int round = 0; round < 400; round++) {
        bbm_bit_order_t order = round % 2 ? BBM_MSB0 : BBM_LSB0;
        uint64_t vals[40];
        unsigned lens[40], n = 0, total = 0;
        bbm_bitwr_t w = bbm_bitwr_init(buf, sizeof buf, order);
        for (; n < 40; n++) {
            lens[n] = rng_below(30);
            vals[n] = rng64() & bbm_mask64(lens[n]);
            if (total + lens[n] > 192) break;
            total += lens[n];
            bbm_bitwr_put(&w, vals[n], lens[n]);
        }
        CHECK(w.ok && w.pos == total && bbm_bitwr_bytes(&w) == (total + 7) / 8);
        bbm_bitrd_t r = bbm_bitrd_init(buf, sizeof buf, order);
        for (unsigned k = 0; k < n; k++) CHECK(bbm_bitrd_get(&r, lens[k]) == vals[k]);
        CHECK(r.ok);
        bbm_bitrd_get(&r, 193 - total > 64 ? 64 : 193 - total);
        if (192 - total < 64) CHECK(!r.ok && bbm_bitrd_get(&r, 0) == 0);
        if (192 - total < 64) { bbm_bitwr_put(&w, 0, 193 - total); CHECK(!w.ok && w.pos == total); }
    }

    /* Buffer operations against single-bit versions. */
    for (int i = 0; i < 20000; i++) {
        uint8_t src[24], l[24], r[24];
        size_t len = rng_below(9), n = rng_below(80);
        rng_fill(src, sizeof src);
        memcpy(l, src, sizeof src);
        memcpy(r, src, sizeof src);
        bbm_buf_shl(l, len, n);
        bbm_buf_shr(r, len, n);
        for (size_t p = 0; p < len * 8; p++) {
            CHECK(bit_msb0(l, p) == (p + n < len * 8 ? bit_msb0(src, p + n) : 0));
            CHECK(bit_msb0(r, p) == (p >= n ? bit_msb0(src, p - n) : 0));
        }
        CHECK(memcmp(l + len, src + len, 24 - len) == 0 && memcmp(r + len, src + len, 24 - len) == 0);

        size_t nb = rng_below(150), sp = rng_below((unsigned)(193 - nb)), dp = rng_below((unsigned)(193 - nb));
        rng_fill(old, sizeof old);
        memcpy(buf, old, sizeof buf);
        bbm_bitcpy_msb0(buf, dp, src, sp, nb);
        for (size_t p = 0; p < 192; p++)
            CHECK(bit_msb0(buf, p) == (p >= dp && p < dp + nb ? bit_msb0(src, sp + p - dp) : bit_msb0(old, p)));
    }
    return check_report("bitbuf");
}
