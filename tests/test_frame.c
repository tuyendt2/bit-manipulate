#include "check.h"
#include "bbm_frame.h"

static void cobs(const uint8_t *plain, size_t n, const uint8_t *coded, size_t m)
{
    uint8_t out[600];
    CHECK(bbm_cobs_encode(out, sizeof out, plain, n) == m && memcmp(out, coded, m) == 0);
    CHECK(bbm_cobs_decode(out, sizeof out, coded, m) == n && memcmp(out, plain, n) == 0);
}

int main(void)
{
    uint8_t a[600], b[600], c[600], ramp[256];
    for (unsigned i = 0; i < 256; i++) ramp[i] = (uint8_t)i;

    /* Published COBS examples. */
    cobs((const uint8_t *)"", 0, (const uint8_t *)"\x01", 1);
    cobs((const uint8_t *)"\0", 1, (const uint8_t *)"\1\1", 2);
    cobs((const uint8_t *)"\0\0", 2, (const uint8_t *)"\1\1\1", 3);
    cobs((const uint8_t *)"\x11\x22\0\x33", 4, (const uint8_t *)"\3\x11\x22\2\x33", 5);
    cobs((const uint8_t *)"\x11\0\0\0", 4, (const uint8_t *)"\2\x11\1\1\1", 5);
    a[0] = 0xFF; memcpy(a + 1, ramp + 1, 254);
    cobs(ramp + 1, 254, a, 255);                               /* 01..FE */
    a[0] = 0x01; a[1] = 0xFF; memcpy(a + 2, ramp + 1, 254);
    cobs(ramp, 255, a, 256);                                   /* 00..FE */
    a[0] = 0xFF; memcpy(a + 1, ramp + 1, 254); a[255] = 2; a[256] = 0xFF;
    cobs(ramp + 1, 255, a, 257);                               /* 01..FF */

    for (int i = 0; i < 20000; i++) {
        size_t n = rng_below(530);
        rng_fill(a, n);
        if (i % 3 == 0) for (size_t k = 0; k < n; k++) a[k] |= 1;       /* long blocks */
        if (i % 3 == 1) for (size_t k = 0; k < n; k++) a[k] &= 3;       /* many zeros */
        size_t m = bbm_cobs_encode(b, sizeof b, a, n);
        CHECK(m != BBM_FRAME_ERROR && m <= BBM_COBS_MAX(n) && memchr(b, 0, m) == NULL);
        CHECK(bbm_cobs_encode(c, m - 1, a, n) == BBM_FRAME_ERROR);      /* one byte short */
        CHECK(bbm_cobs_encode(c, m, a, n) == m);
        if (n) CHECK(bbm_cobs_decode(c, n - 1, b, m) == BBM_FRAME_ERROR);
        CHECK(bbm_cobs_decode(b, sizeof b, b, m) == n && memcmp(a, b, n) == 0); /* in place */
        rng_fill(b, 40);                                                  /* garbage must not crash */
        bbm_cobs_decode(c, rng_below(40), b, rng_below(40));
    }

    uint8_t frame[64];
    for (int i = 0; i < 5000; i++) {
        size_t n = 1 + rng_below(64), got = 0;
        for (size_t k = 0; k < n; k++) a[k] = i % 2 ? (uint8_t)rng32() : (uint8_t)(0xDA + rng_below(4) + (rng_below(3) == 0 ? 0xE6 : 0));
        size_t m = bbm_slip_encode(b, sizeof b, a, n);
        CHECK(m <= 2 * n + 1 && b[m - 1] == BBM_SLIP_END && memchr(b, BBM_SLIP_END, m - 1) == NULL);
        CHECK(bbm_slip_encode(c, m - 1, a, n) == BBM_FRAME_ERROR);
        bbm_slip_rx_t rx = bbm_slip_rx_init(frame, sizeof frame);
        CHECK(bbm_slip_rx_push(&rx, BBM_SLIP_END) == 0);                  /* empty frame ignored */
        for (size_t k = 0; k < m; k++) got = bbm_slip_rx_push(&rx, b[k]);
        CHECK(got == n && memcmp(frame, a, n) == 0);
        /* A bad frame is dropped and the next one is received. */
        bbm_slip_rx_push(&rx, BBM_SLIP_ESC);
        bbm_slip_rx_push(&rx, 0x00);
        CHECK(bbm_slip_rx_push(&rx, BBM_SLIP_END) == 0);
        for (size_t k = 0; k < m; k++) got = bbm_slip_rx_push(&rx, b[k]);
        CHECK(got == n && memcmp(frame, a, n) == 0);
    }
    bbm_slip_rx_t small = bbm_slip_rx_init(frame, 2);
    bbm_slip_rx_push(&small, 1); bbm_slip_rx_push(&small, 2); bbm_slip_rx_push(&small, 3);
    CHECK(bbm_slip_rx_push(&small, BBM_SLIP_END) == 0);                   /* too long */

    const bbm_stuff_rule_t *rules[3] = { &BBM_STUFF_HDLC, &BBM_STUFF_USB, &BBM_STUFF_CAN };
    for (int i = 0; i < 6000; i++) {
        const bbm_stuff_rule_t *r = rules[i % 3];
        size_t nbits = rng_below(400);
        rng_fill(a, 50);
        if (i % 2) for (size_t k = 0; k < 50; k++) a[k] = rng_below(4) ? (rng_below(2) ? 0xFF : 0x00) : a[k];
        size_t m = bbm_stuff_bits(r, b, 100, a, nbits);
        CHECK(m != BBM_FRAME_ERROR && m >= nbits);
        unsigned run = 0, last = 2;
        for (size_t p = 0; p < m; p++) {                                  /* no run is too long */
            unsigned bit = (unsigned)(r->order == BBM_MSB0 ? bbm_get_msb0(b, p, 1) : bbm_get_lsb0(b, p, 1));
            run = bit == last ? run + 1 : 1;
            last = bit;
            CHECK(run <= r->run || (r->ones_only && bit == 0));
        }
        memset(c, 0, 50);
        CHECK(bbm_unstuff_bits(r, c, 50, b, m) == nbits);
        for (size_t p = 0; p < nbits; p++)
            CHECK((r->order == BBM_MSB0 ? bbm_get_msb0(c, p, 1) ^ bbm_get_msb0(a, p, 1)
                                        : bbm_get_lsb0(c, p, 1) ^ bbm_get_lsb0(a, p, 1)) == 0);
    }
    const uint8_t zeros[2] = { 0, 0 }, flag = 0x7E;
    CHECK(bbm_stuff_bits(&BBM_STUFF_CAN, b, 10, zeros, 10) == 12 && b[0] == 0x04 && (b[1] & 0xF0) == 0x10);
    CHECK(bbm_unstuff_bits(&BBM_STUFF_CAN, b, 10, zeros, 6) == BBM_FRAME_ERROR);
    CHECK(bbm_unstuff_bits(&BBM_STUFF_HDLC, b, 10, &flag, 8) == BBM_FRAME_ERROR);
    return check_report("frame");
}
