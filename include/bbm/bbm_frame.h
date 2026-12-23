/* bbm_frame.h - finding message boundaries in a byte or bit stream.
 *
 * Every function returns the number of bytes (or bits) written, or
 * BBM_FRAME_ERROR if dst is too small or the input is malformed.
 */
#ifndef BBM_FRAME_H
#define BBM_FRAME_H

#include "bbm_bitbuf.h"

#define BBM_FRAME_ERROR SIZE_MAX

/* ---- COBS: removes every 0x00, so 0x00 can mark the end of a frame ------- */

/* Worst case size of an encoded payload, without the 0x00 delimiter. */
#define BBM_COBS_MAX(n) ((n) + (n) / 254u + 1u)

static inline size_t bbm_cobs_encode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t  code_at = 0; /* where the current block's code byte goes */
    size_t  out     = 1;
    uint8_t code    = 1; /* distance to the next zero */
    if (cap == 0) return BBM_FRAME_ERROR;
    for (size_t i = 0; i < len; i++) {
        if (src[i] != 0) {
            if (out >= cap) return BBM_FRAME_ERROR;
            dst[out++] = src[i];
            code++;
        }
        /* Close the block at a zero, or when full and more data follows. */
        if (src[i] == 0 || (code == 0xFF && i + 1 < len)) {
            if (out >= cap) return BBM_FRAME_ERROR;
            dst[code_at] = code;
            code_at = out++;
            code = 1;
        }
    }
    dst[code_at] = code;
    return out;
}

/* src excludes the 0x00 delimiter. dst == src is allowed: the output never
 * overtakes the input. */
static inline size_t bbm_cobs_decode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0, i = 0;
    while (i < len) {
        uint8_t code = src[i++];
        if (code == 0 || (size_t)(code - 1u) > len - i) return BBM_FRAME_ERROR;
        for (uint8_t k = 1; k < code; k++) {
            if (src[i] == 0 || out >= cap) return BBM_FRAME_ERROR;
            dst[out++] = src[i++];
        }
        if (code != 0xFF && i < len) { /* a zero was here, except at the very end */
            if (out >= cap) return BBM_FRAME_ERROR;
            dst[out++] = 0;
        }
    }
    return out;
}

/* ---- SLIP (RFC 1055): escape the two special bytes ----------------------- */

enum { BBM_SLIP_END = 0xC0, BBM_SLIP_ESC = 0xDB, BBM_SLIP_ESC_END = 0xDC, BBM_SLIP_ESC_ESC = 0xDD };

/* Writes the escaped payload and the END byte. Worst case 2 * len + 1. */
static inline size_t bbm_slip_encode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0;
    for (size_t i = 0; i < len; i++) {
        bool escape = src[i] == BBM_SLIP_END || src[i] == BBM_SLIP_ESC;
        if (cap - out < (escape ? 2u : 1u)) return BBM_FRAME_ERROR;
        if (escape) {
            dst[out++] = BBM_SLIP_ESC;
            dst[out++] = src[i] == BBM_SLIP_END ? BBM_SLIP_ESC_END : BBM_SLIP_ESC_ESC;
        } else {
            dst[out++] = src[i];
        }
    }
    if (out >= cap) return BBM_FRAME_ERROR;
    dst[out++] = BBM_SLIP_END;
    return out;
}

/* Receiver that takes one byte at a time, for a UART interrupt. */
typedef struct { uint8_t *buf; size_t cap; size_t len; bool escaped; bool bad; } bbm_slip_rx_t;

static inline bbm_slip_rx_t bbm_slip_rx_init(uint8_t *buf, size_t cap)
{
    bbm_slip_rx_t rx;
    rx.buf = buf; rx.cap = cap; rx.len = 0; rx.escaped = false; rx.bad = false;
    return rx;
}

/* Returns the frame length when `byte` completes a good, non-empty frame, and
 * 0 otherwise. The frame is in rx->buf until the next call. */
static inline size_t bbm_slip_rx_push(bbm_slip_rx_t *rx, uint8_t byte)
{
    if (byte == BBM_SLIP_END) {
        size_t n = rx->bad || rx->escaped ? 0 : rx->len;
        rx->len = 0;
        rx->escaped = false;
        rx->bad = false;
        return n;
    }
    if (rx->escaped) {
        rx->escaped = false;
        if (byte == BBM_SLIP_ESC_END)      byte = BBM_SLIP_END;
        else if (byte == BBM_SLIP_ESC_ESC) byte = BBM_SLIP_ESC;
        else                               rx->bad = true;
    } else if (byte == BBM_SLIP_ESC) {
        rx->escaped = true;
        return 0;
    }
    if (rx->len < rx->cap) rx->buf[rx->len++] = byte;
    else                   rx->bad = true;
    return 0;
}

/* ---- bit stuffing -------------------------------------------------------- */

/* Shared rule: after `run` equal bits the sender inserts one opposite bit.
 * ones_only = true:  HDLC, a 0 after five 1s.
 * ones_only = false: CAN, a complement after five equal bits; the inserted
 *                    bit counts as the first bit of the next run.
 * order: HDLC and USB send the LSB of each byte first, CAN the MSB. */
typedef struct { uint8_t run; bool ones_only; bbm_bit_order_t order; } bbm_stuff_rule_t;

static const bbm_stuff_rule_t BBM_STUFF_HDLC = { 5, true,  BBM_LSB0 };
static const bbm_stuff_rule_t BBM_STUFF_USB  = { 6, true,  BBM_LSB0 };
static const bbm_stuff_rule_t BBM_STUFF_CAN  = { 5, false, BBM_MSB0 };

static inline size_t bbm_stuff_bits(const bbm_stuff_rule_t *rule, uint8_t *dst, size_t dst_bytes,
                                    const uint8_t *src, size_t nbits)
{
    bbm_bitrd_t r = bbm_bitrd_init(src, (nbits + 7u) >> 3, rule->order);
    bbm_bitwr_t w = bbm_bitwr_init(dst, dst_bytes, rule->order);
    unsigned last = 2, count = 0; /* 2: no bit seen yet */
    while (nbits--) {
        unsigned bit = (unsigned)bbm_bitrd_get(&r, 1);
        count = bit == last ? count + 1 : 1;
        last  = bit;
        bbm_bitwr_put(&w, bit, 1);
        if (count == rule->run && (bit == 1 || !rule->ones_only)) {
            last  = bit ^ 1u;
            count = 1;
            bbm_bitwr_put(&w, last, 1);
        }
    }
    return w.ok ? w.pos : BBM_FRAME_ERROR;
}

static inline size_t bbm_unstuff_bits(const bbm_stuff_rule_t *rule, uint8_t *dst, size_t dst_bytes,
                                      const uint8_t *src, size_t nbits)
{
    bbm_bitrd_t r = bbm_bitrd_init(src, (nbits + 7u) >> 3, rule->order);
    bbm_bitwr_t w = bbm_bitwr_init(dst, dst_bytes, rule->order);
    unsigned last = 2, count = 0;
    while (nbits--) {
        unsigned bit = (unsigned)bbm_bitrd_get(&r, 1);
        if (count == rule->run && (last == 1 || !rule->ones_only)) {
            if (bit == last) return BBM_FRAME_ERROR; /* stuff error, or a flag/abort */
            last  = bit;
            count = 1;
            continue; /* drop the stuffed bit */
        }
        count = bit == last ? count + 1 : 1;
        last  = bit;
        bbm_bitwr_put(&w, bit, 1);
    }
    return w.ok ? w.pos : BBM_FRAME_ERROR;
}

#endif /* BBM_FRAME_H */
