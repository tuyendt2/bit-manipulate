/* bbm_bitbuf.h - fields that cross byte boundaries, CAN signals, bit streams.
 *
 * Two ways to number the bits of a byte buffer:
 *   LSB0: position p is bit (p % 8) of byte (p / 8), bit 0 = LSB. "Intel".
 *   MSB0: position p is bit 7 - (p % 8) of byte (p / 8).          "Motorola".
 * In LSB0 a field's first position holds its LSB. In MSB0 it holds its MSB.
 *
 * The get/put functions do not know the buffer size: the caller guarantees
 * start + len <= 8 * size. bbm_signal_* and the bit streams check it.
 */
#ifndef BBM_BITBUF_H
#define BBM_BITBUF_H

#include "bbm_bits.h"
#include "bbm_endian.h"

typedef enum { BBM_LSB0 = 0, BBM_MSB0 = 1 } bbm_bit_order_t;

/* ---- fields of 0..64 bits at any position ------------------------------- */

static inline uint64_t bbm_get_lsb0(const uint8_t *buf, size_t start, unsigned len)
{
    BBM_ASSERT(len <= 64);
    uint64_t v = 0;
    for (unsigned done = 0; done < len; ) {
        size_t   pos  = start + done;
        unsigned off  = (unsigned)(pos & 7u);
        unsigned take = 8u - off;
        if (take > len - done) take = len - done;
        uint64_t part = ((uint32_t)buf[pos >> 3] >> off) & bbm_mask32(take);
        v |= part << done;
        done += take;
    }
    return v;
}

static inline void bbm_put_lsb0(uint8_t *buf, size_t start, unsigned len, uint64_t v)
{
    BBM_ASSERT(len <= 64);
    for (unsigned done = 0; done < len; ) {
        size_t   pos  = start + done;
        unsigned off  = (unsigned)(pos & 7u);
        unsigned take = 8u - off;
        if (take > len - done) take = len - done;
        uint32_t mask = bbm_mask32(take) << off;
        uint32_t part = (uint32_t)(v >> done) << off;
        buf[pos >> 3] = (uint8_t)((buf[pos >> 3] & ~mask) | (part & mask));
        done += take;
    }
}

static inline uint64_t bbm_get_msb0(const uint8_t *buf, size_t start, unsigned len)
{
    BBM_ASSERT(len <= 64);
    uint64_t v = 0;
    while (len > 0) {
        unsigned avail = 8u - (unsigned)(start & 7u); /* bits left in this byte */
        unsigned take  = avail < len ? avail : len;
        v = (v << take) | (((uint32_t)buf[start >> 3] >> (avail - take)) & bbm_mask32(take));
        start += take;
        len -= take;
    }
    return v;
}

static inline void bbm_put_msb0(uint8_t *buf, size_t start, unsigned len, uint64_t v)
{
    BBM_ASSERT(len <= 64);
    while (len > 0) {
        unsigned avail = 8u - (unsigned)(start & 7u);
        unsigned take  = avail < len ? avail : len;
        unsigned shift = avail - take;
        uint32_t mask  = bbm_mask32(take) << shift;
        uint32_t part  = (uint32_t)(v >> (len - take)) << shift;
        buf[start >> 3] = (uint8_t)((buf[start >> 3] & ~mask) | (part & mask));
        start += take;
        len -= take;
    }
}

/* ---- CAN signals -------------------------------------------------------- */

typedef enum {
    BBM_INTEL    = 0, /* DBC "@1": start = position of the LSB */
    BBM_MOTOROLA = 1  /* DBC "@0": start = position of the MSB */
} bbm_byte_order_t;

typedef struct {
    uint16_t         start;     /* start bit exactly as written in the DBC file */
    uint8_t          len;       /* 1..64 */
    bbm_byte_order_t order;
    bool             is_signed;
    float            factor;    /* physical = raw * factor + offset */
    float            offset;
} bbm_signal_t;

/* DBC numbers bits as byte * 8 + bit with bit 0 = LSB. Mirroring the position
 * inside its byte (0<->7, 1<->6, ...) is XOR 7 and gives the MSB0 position. */
static inline uint16_t bbm_dbc_to_msb0(uint16_t dbc_bit) { return (uint16_t)(dbc_bit ^ 7u); }

/* Some tools give the LSB position of a Motorola signal. Convert it to the
 * MSB position that DBC files use. */
static inline uint16_t bbm_motorola_start_from_lsb(uint16_t lsb_bit, unsigned len)
{
    return (uint16_t)(((lsb_bit ^ 7u) - (len - 1u)) ^ 7u);
}

/* Does the signal lie completely inside a payload of nbytes? Call it once per
 * signal at start-up, or per frame when the frame length comes from the bus. */
static inline bool bbm_signal_fits(const bbm_signal_t *s, size_t nbytes)
{
    size_t first = s->order == BBM_MOTOROLA ? bbm_dbc_to_msb0(s->start) : s->start;
    return s->len >= 1 && s->len <= 64 && first + s->len <= nbytes * 8u;
}

static inline uint64_t bbm_signal_get_raw(const bbm_signal_t *s, const uint8_t *data)
{
    return s->order == BBM_MOTOROLA
               ? bbm_get_msb0(data, bbm_dbc_to_msb0(s->start), s->len)
               : bbm_get_lsb0(data, s->start, s->len);
}

static inline void bbm_signal_put_raw(const bbm_signal_t *s, uint8_t *data, uint64_t raw)
{
    if (s->order == BBM_MOTOROLA)
        bbm_put_msb0(data, bbm_dbc_to_msb0(s->start), s->len, raw);
    else
        bbm_put_lsb0(data, s->start, s->len, raw);
}

/* float holds 24 significant bits. For longer signals use the raw value. */
static inline float bbm_signal_decode(const bbm_signal_t *s, const uint8_t *data)
{
    uint64_t raw = bbm_signal_get_raw(s, data);
    float    x   = s->is_signed ? (float)bbm_sext64(raw, s->len) : (float)raw;
    return x * s->factor + s->offset;
}

/* Round half away from zero. The usual (int)(x + 0.5f) is wrong for some
 * inputs because the addition itself rounds: 8388609.0f + 0.5f == 8388610.0f. */
static inline int64_t bbm_round_f32(float x)
{
    int64_t t    = (int64_t)x;
    float   frac = x - (float)t;
    if (frac >= 0.5f)  t++;
    if (frac <= -0.5f) t--;
    return t;
}

/* Rounds to nearest and saturates at the limits of the signal. NaN gives the
 * lowest raw value. */
static inline void bbm_signal_encode(const bbm_signal_t *s, uint8_t *data, float phys)
{
    float    x = (phys - s->offset) / s->factor;
    uint64_t raw;
    if (s->is_signed) {
        int64_t max = (int64_t)bbm_mask64(s->len - 1u);
        int64_t min = -max - 1;
        if (x >= (float)max)      raw = (uint64_t)max;
        else if (x > (float)min)  raw = (uint64_t)bbm_round_f32(x);
        else                      raw = (uint64_t)min;
    } else {
        uint64_t max = bbm_mask64(s->len);
        if (x >= (float)max)                     raw = max;
        else if (x >= 9223372036854775808.0f)    raw = (uint64_t)x; /* 2^63: no fraction left */
        else if (x > 0.0f)                       raw = (uint64_t)bbm_round_f32(x);
        else                                     raw = 0;
    }
    bbm_signal_put_raw(s, data, raw);
}

/* For 8-byte frames: load the frame as one integer in its own byte order.
 * Every signal is then one shift and one mask. */
static inline uint64_t bbm_can8_get_intel(uint64_t frame_le, unsigned start, unsigned len)
{
    return (frame_le >> start) & bbm_mask64(len);
}

static inline uint64_t bbm_can8_get_motorola(uint64_t frame_be, unsigned start, unsigned len)
{
    return (frame_be >> (64u - (start ^ 7u) - len)) & bbm_mask64(len);
}

/* CAN FD: the 4-bit DLC field stands for these payload lengths. */
static inline uint8_t bbm_canfd_dlc_to_len(uint8_t dlc)
{
    static const uint8_t len[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64 };
    return len[dlc & 15u];
}

/* Smallest DLC that holds len bytes (len <= 64). Pad the rest. */
static inline uint8_t bbm_canfd_len_to_dlc(uint8_t len)
{
    uint8_t dlc = 0;
    while (dlc < 15 && bbm_canfd_dlc_to_len(dlc) < len) dlc++;
    return dlc;
}

/* ---- bit streams -------------------------------------------------------- */

/* Same idea as the byte cursors in bbm_pack.h: after the first access outside
 * the buffer, ok is false and every later call does nothing. */
typedef struct { uint8_t *buf;       size_t nbits; size_t pos; bbm_bit_order_t order; bool ok; } bbm_bitwr_t;
typedef struct { const uint8_t *buf; size_t nbits; size_t pos; bbm_bit_order_t order; bool ok; } bbm_bitrd_t;

static inline bbm_bitwr_t bbm_bitwr_init(uint8_t *buf, size_t nbytes, bbm_bit_order_t order)
{
    bbm_bitwr_t w;
    w.buf = buf; w.nbits = nbytes * 8u; w.pos = 0; w.order = order; w.ok = true;
    return w;
}

static inline bbm_bitrd_t bbm_bitrd_init(const uint8_t *buf, size_t nbytes, bbm_bit_order_t order)
{
    bbm_bitrd_t r;
    r.buf = buf; r.nbits = nbytes * 8u; r.pos = 0; r.order = order; r.ok = true;
    return r;
}

/* Append the low n bits of v, n 0..64. */
static inline void bbm_bitwr_put(bbm_bitwr_t *w, uint64_t v, unsigned n)
{
    if (!w->ok || n > 64 || n > w->nbits - w->pos) {
        w->ok = false;
        return;
    }
    if (w->order == BBM_MSB0) bbm_put_msb0(w->buf, w->pos, n, v);
    else                      bbm_put_lsb0(w->buf, w->pos, n, v);
    w->pos += n;
}

static inline uint64_t bbm_bitrd_get(bbm_bitrd_t *r, unsigned n)
{
    if (!r->ok || n > 64 || n > r->nbits - r->pos) {
        r->ok = false;
        return 0;
    }
    size_t at = r->pos;
    r->pos += n;
    return r->order == BBM_MSB0 ? bbm_get_msb0(r->buf, at, n) : bbm_get_lsb0(r->buf, at, n);
}

/* Bytes touched so far, the last one possibly only in part. */
static inline size_t bbm_bitwr_bytes(const bbm_bitwr_t *w) { return (w->pos + 7u) >> 3; }

/* ---- whole buffers ------------------------------------------------------ */

/* memcpy with bit positions (MSB0). The two areas must not overlap. */
static inline void bbm_bitcpy_msb0(uint8_t *dst, size_t dpos,
                                   const uint8_t *src, size_t spos, size_t nbits)
{
    while (nbits > 0) {
        unsigned n = nbits < 32 ? (unsigned)nbits : 32u;
        bbm_put_msb0(dst, dpos, n, bbm_get_msb0(src, spos, n));
        dpos += n;
        spos += n;
        nbits -= n;
    }
}

/* Treat the buffer as one long big-endian number and shift it by n bits.
 * Zeros come in. Left walks up, right walks down, so no byte is read after
 * it was overwritten. */
static inline void bbm_buf_shl(uint8_t *buf, size_t len, size_t n)
{
    size_t   skip = n >> 3;
    unsigned bits = (unsigned)(n & 7u);
    for (size_t i = 0; i < len; i++) {
        uint32_t hi = skip < len - i ? buf[i + skip] : 0u;
        uint32_t lo = len - i > 1 && skip < len - i - 1 ? buf[i + skip + 1] : 0u;
        buf[i] = (uint8_t)(((hi << 8 | lo) << bits) >> 8);
    }
}

static inline void bbm_buf_shr(uint8_t *buf, size_t len, size_t n)
{
    size_t   skip = n >> 3;
    unsigned bits = (unsigned)(n & 7u);
    for (size_t i = len; i-- > 0; ) {
        uint32_t lo = i >= skip ? buf[i - skip] : 0u;
        uint32_t hi = i > skip ? buf[i - skip - 1] : 0u;
        buf[i] = (uint8_t)((hi << 8 | lo) >> bits);
    }
}

#endif /* BBM_BITBUF_H */
