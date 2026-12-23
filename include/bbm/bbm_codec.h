/* bbm_codec.h - BCD, Gray, text, line codes, error correction, whitening,
 * simple compression, quadrature and pulse decoding. */
#ifndef BBM_CODEC_H
#define BBM_CODEC_H

#include "bbm_bitbuf.h"

#define BBM_CODEC_ERROR SIZE_MAX

/* ---- BCD: one decimal digit per nibble ----------------------------------- */

static inline bool bbm_bcd_valid(uint32_t bcd)
{
    for (; bcd != 0; bcd >>= 4)
        if ((bcd & 15u) > 9u) return false;
    return true;
}

/* 0x1234 -> 1234. The input must be valid BCD. */
static inline uint32_t bbm_bcd_to_bin(uint32_t bcd)
{
    uint32_t value = 0, weight = 1;
    for (; bcd != 0; bcd >>= 4, weight *= 10u) value += (bcd & 15u) * weight;
    return value;
}

/* 1234 -> 0x1234, for values up to 99999999. */
static inline uint32_t bbm_bin_to_bcd(uint32_t value)
{
    BBM_ASSERT(value <= 99999999u);
    uint32_t bcd = 0;
    for (unsigned shift = 0; value != 0; shift += 4, value /= 10u) bcd |= (value % 10u) << shift;
    return bcd;
}

/* The same without division ("double dabble"): 16-bit input, 5 digits out. */
static inline uint32_t bbm_bin16_to_bcd(uint16_t value)
{
    uint32_t bcd = 0;
    for (int i = 15; i >= 0; i--) {
        /* A digit >= 5 becomes >= 10 when doubled. Adding 3 first turns that
         * into a carry to the next digit. All five digits in parallel: */
        uint32_t ge5 = ((bcd + UINT32_C(0x33333)) >> 3) & UINT32_C(0x11111);
        bcd += ge5 * 3u;
        bcd = (bcd << 1) | (((uint32_t)value >> i) & 1u);
    }
    return bcd;
}

/* ---- Gray code: neighbours differ in one bit ----------------------------- */

static inline uint32_t bbm_gray_encode(uint32_t v) { return v ^ (v >> 1); }

static inline uint32_t bbm_gray_decode(uint32_t g)
{
    g ^= g >> 1;
    g ^= g >> 2;
    g ^= g >> 4;
    g ^= g >> 8;
    g ^= g >> 16;
    return g;
}

/* ---- zigzag: 0, -1, 1, -2, 2 ... -> 0, 1, 2, 3, 4 ... -------------------- */

static inline uint64_t bbm_zigzag_encode(int64_t v)
{
    return ((uint64_t)v << 1) ^ (v < 0 ? UINT64_MAX : 0u);
}

static inline int64_t bbm_zigzag_decode(uint64_t u)
{
    return bbm_u64_to_i64((u >> 1) ^ (0u - (u & 1u)));
}

/* ---- hex and Base64 text ------------------------------------------------- */

/* -1 if c is not a hex digit. */
static inline int bbm_hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* dst needs 2 * len + 1 characters. */
static inline void bbm_hex_encode(char *dst, const uint8_t *src, size_t len)
{
    static const char digits[] = "0123456789ABCDEF";
    while (len--) {
        *dst++ = digits[*src >> 4];
        *dst++ = digits[*src++ & 15u];
    }
    *dst = '\0';
}

static inline size_t bbm_hex_decode(uint8_t *dst, size_t cap, const char *src, size_t nchars)
{
    if (nchars % 2 != 0 || nchars / 2 > cap) return BBM_CODEC_ERROR;
    for (size_t i = 0; i < nchars; i += 2) {
        int hi = bbm_hex_digit(src[i]), lo = bbm_hex_digit(src[i + 1]);
        if (hi < 0 || lo < 0) return BBM_CODEC_ERROR;
        dst[i / 2] = (uint8_t)(hi * 16 + lo);
    }
    return nchars / 2;
}

/* RFC 4648 Base64 with padding. dst needs (len + 2) / 3 * 4 + 1 characters. */
static inline size_t bbm_base64_encode(char *dst, const uint8_t *src, size_t len)
{
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t out = 0;
    for (size_t i = 0; i < len; i += 3) {
        size_t   n = len - i; /* bytes left; 3 or more is a full group */
        uint32_t g = (uint32_t)src[i] << 16;
        if (n > 1) g |= (uint32_t)src[i + 1] << 8;
        if (n > 2) g |= src[i + 2];
        dst[out++] = abc[g >> 18];
        dst[out++] = abc[(g >> 12) & 63u];
        dst[out++] = n > 1 ? abc[(g >> 6) & 63u] : '=';
        dst[out++] = n > 2 ? abc[g & 63u] : '=';
    }
    dst[out] = '\0';
    return out;
}

static inline int bbm_base64_digit(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* Strict: length must be a multiple of 4, no spaces, unused bits must be 0. */
static inline size_t bbm_base64_decode(uint8_t *dst, size_t cap, const char *src, size_t nchars)
{
    size_t out = 0;
    if (nchars % 4 != 0) return BBM_CODEC_ERROR;
    for (size_t i = 0; i < nchars; i += 4) {
        unsigned pad = 0;
        if (i + 4 == nchars && src[i + 3] == '=') pad = src[i + 2] == '=' ? 2 : 1;
        uint32_t g = 0;
        for (unsigned k = 0; k < 4; k++) {
            int d = k >= 4 - pad ? 0 : bbm_base64_digit(src[i + k]);
            if (d < 0) return BBM_CODEC_ERROR;
            g = (g << 6) | (uint32_t)d;
        }
        if ((g & bbm_mask32(8 * pad)) != 0) return BBM_CODEC_ERROR;
        for (unsigned k = 0; k < 3 - pad; k++) {
            if (out >= cap) return BBM_CODEC_ERROR;
            dst[out++] = (uint8_t)(g >> (16 - 8 * k));
        }
    }
    return out;
}

/* ---- Intel HEX record ":LLAAAATTDD..CC" ---------------------------------- */

typedef struct { uint8_t len; uint16_t addr; uint8_t type; uint8_t data[255]; } bbm_ihex_t;

/* line without CR/LF. */
static inline bool bbm_ihex_parse(bbm_ihex_t *rec, const char *line, size_t nchars)
{
    uint8_t raw[260]; /* len + addr(2) + type + 255 data + checksum */
    if (nchars < 11 || line[0] != ':') return false;
    size_t n = bbm_hex_decode(raw, sizeof raw, line + 1, nchars - 1);
    if (n == BBM_CODEC_ERROR || n != (size_t)raw[0] + 5u) return false;
    uint8_t sum = 0;
    for (size_t i = 0; i < n; i++) sum = (uint8_t)(sum + raw[i]);
    if (sum != 0) return false;
    rec->len  = raw[0];
    rec->addr = bbm_load_be16(raw + 1);
    rec->type = raw[3];
    memcpy(rec->data, raw + 4, rec->len);
    return true;
}

/* ---- line codes ----------------------------------------------------------- */

/* Put zeros between the bits of a byte: abcdefgh -> 0a0b0c0d0e0f0g0h. */
static inline uint16_t bbm_spread8(uint8_t v)
{
    uint32_t x = v;
    x = (x | (x << 4)) & 0x0F0Fu;
    x = (x | (x << 2)) & 0x3333u;
    x = (x | (x << 1)) & 0x5555u;
    return (uint16_t)x;
}

static inline uint8_t bbm_unspread8(uint16_t v)
{
    uint32_t x = v & 0x5555u;
    x = (x | (x >> 1)) & 0x3333u;
    x = (x | (x >> 2)) & 0x0F0Fu;
    x = (x | (x >> 4)) & 0x00FFu;
    return (uint8_t)x;
}

/* Manchester, IEEE 802.3 polarity: 1 -> 01 (rising), 0 -> 10 (falling). The
 * first half-bit on the wire is the MSB. XOR with 0xFFFF for G.E. Thomas. */
static inline uint16_t bbm_manchester_encode(uint8_t v)
{
    uint32_t second = bbm_spread8(v);
    return (uint16_t)(second | ((second ^ 0x5555u) << 1));
}

/* False if any bit has no edge in the middle (00 or 11). */
static inline bool bbm_manchester_decode(uint16_t code, uint8_t *out)
{
    if ((((uint32_t)code >> 1 ^ code) & 0x5555u) != 0x5555u) return false;
    *out = bbm_unspread8(code);
    return true;
}

/* NRZI as in USB: a 0 toggles the line, a 1 keeps it. LSB is sent first.
 * *level is the line state (0 or 1) before and after the byte. */
static inline uint8_t bbm_nrzi_encode(uint8_t data, uint8_t *level)
{
    uint32_t out = 0, now = *level;
    for (unsigned i = 0; i < 8; i++) {
        now ^= (~((uint32_t)data >> i)) & 1u;
        out |= now << i;
    }
    *level = (uint8_t)now;
    return (uint8_t)out;
}

/* Each bit compared with the one before it: equal means 1. No loop needed. */
static inline uint8_t bbm_nrzi_decode(uint8_t line, uint8_t *level)
{
    uint32_t previous = ((uint32_t)line << 1) | *level;
    *level = (uint8_t)(line >> 7);
    return (uint8_t)~(line ^ previous);
}

/* 4B5B as in 100BASE-TX, FDDI and USB Power Delivery. */
static const uint8_t bbm_4b5b_table[16] = {
    0x1E, 0x09, 0x14, 0x15, 0x0A, 0x0B, 0x0E, 0x0F, 0x12, 0x13, 0x16, 0x17, 0x1A, 0x1B, 0x1C, 0x1D
};

static inline uint8_t bbm_4b5b_encode(uint8_t nibble) { return bbm_4b5b_table[nibble & 15u]; }

/* -1 for a control or invalid symbol. */
static inline int bbm_4b5b_decode(uint8_t symbol)
{
    for (int i = 0; i < 16; i++)
        if (bbm_4b5b_table[i] == symbol) return i;
    return -1;
}

/* ---- error correction: Hamming(7,4) plus overall parity (SECDED) --------- */

/* Bit p-1 of the code byte is position p = 1..7. Positions 1, 2, 4 are parity
 * and 3, 5, 6, 7 are data. Bit 7 is the parity of everything. */
static inline uint8_t bbm_hamming84_syndrome(uint8_t code)
{
    uint8_t s = 0;
    for (uint8_t p = 1; p <= 7; p++)
        if ((code >> (p - 1)) & 1) s ^= p;
    return s;
}

static inline uint8_t bbm_hamming84_encode(uint8_t nibble)
{
    uint8_t code = (uint8_t)bbm_scatter32(nibble & 15u, 0x74); /* positions 3, 5, 6, 7 */
    uint8_t s    = bbm_hamming84_syndrome(code);
    code |= (uint8_t)bbm_scatter32(s, 0x0B);                    /* positions 1, 2, 4 */
    return (uint8_t)(code | (bbm_parity32(code) << 7));
}

/* Returns 0 = clean, 1 = one bit corrected, -1 = two bits wrong. */
static inline int bbm_hamming84_decode(uint8_t code, uint8_t *nibble)
{
    uint8_t  s   = bbm_hamming84_syndrome(code);
    unsigned odd = bbm_parity32(code);
    if (s != 0 && !odd) return -1;
    if (s != 0) code ^= (uint8_t)(1u << (s - 1));
    *nibble = (uint8_t)bbm_gather32(code, 0x74);
    return odd ? 1 : 0;
}

/* Repetition: the value that at least two of three copies agree on, per bit. */
static inline uint32_t bbm_majority3(uint32_t a, uint32_t b, uint32_t c)
{
    return (a & b) | (a & c) | (b & c);
}

/* ---- whitening: XOR with a pseudo-random sequence (PN9, x^9 + x^5 + 1) --- */

/* Applying it twice restores the data. Start each packet with state 0x1FF. */
static inline uint16_t bbm_pn9_whiten(uint16_t state, uint8_t *data, size_t len)
{
    while (len--) {
        *data++ ^= (uint8_t)state;
        for (int i = 0; i < 8; i++) {
            uint32_t feedback = (state ^ (state >> 5)) & 1u;
            state = (uint16_t)((state >> 1) | (feedback << 8));
        }
    }
    return state;
}

/* ---- run-length encoding (PackBits) --------------------------------------- */

/* Header 0..127: header + 1 literal bytes follow.
 * Header 129..255: the next byte repeats 257 - header times. 128: ignored.
 * Worst case output: len + (len + 127) / 128. */
static inline size_t bbm_packbits_encode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0, i = 0;
    while (i < len) {
        size_t run = 1;
        while (run < 128 && i + run < len && src[i + run] == src[i]) run++;
        if (run >= 2) {
            if (cap - out < 2) return BBM_CODEC_ERROR;
            dst[out++] = (uint8_t)(257u - run);
            dst[out++] = src[i];
            i += run;
            continue;
        }
        /* Literals, until three equal bytes make a run worthwhile. */
        size_t n = 1;
        while (n < 128 && i + n < len &&
               !(i + n + 2 < len && src[i + n] == src[i + n + 1] && src[i + n] == src[i + n + 2])) n++;
        if (cap - out < n + 1) return BBM_CODEC_ERROR;
        dst[out++] = (uint8_t)(n - 1);
        memcpy(dst + out, src + i, n);
        out += n;
        i += n;
    }
    return out;
}

static inline size_t bbm_packbits_decode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0, i = 0;
    while (i < len) {
        uint8_t h = src[i++];
        if (h == 128) continue;
        size_t n = h < 128 ? h + 1u : 257u - h;
        if (n > cap - out || (h < 128 ? n : 1u) > len - i) return BBM_CODEC_ERROR;
        if (h < 128) {
            memcpy(dst + out, src + i, n);
            i += n;
        } else {
            memset(dst + out, src[i++], n);
        }
        out += n;
    }
    return out;
}

/* ---- decoding input signals ----------------------------------------------- */

/* Quadrature encoder: states are (A << 1) | B. Returns -1, 0 or +1 steps;
 * 0 also for the impossible change of both inputs at once. */
static inline int bbm_quadrature_step(unsigned previous, unsigned now)
{
    static const int8_t step[16] = { 0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0 };
    return step[((previous & 3u) << 2) | (now & 3u)];
}

/* Debounce 32 inputs at once. A pin's output changes after four equal samples
 * that differ from it. Two bit planes form a 2-bit counter per pin. */
typedef struct { uint32_t state, c0, c1; } bbm_debounce_t;

static inline uint32_t bbm_debounce(bbm_debounce_t *d, uint32_t sample)
{
    uint32_t diff = sample ^ d->state;
    d->c1 = (d->c1 ^ d->c0) & diff; /* count up while different, clear when equal */
    d->c0 = ~d->c0 & diff;
    uint32_t flip = diff & ~(d->c0 | d->c1); /* wrapped 3 -> 0: fourth sample */
    d->state ^= flip;
    return flip; /* pins that changed now */
}

/* Pulse-distance code (NEC infrared remote and others): the gap after each
 * mark is short for 0 and long for 1. LSB first, up to 32 bits. */
static inline uint32_t bbm_pulse_distance_decode(const uint16_t *gap_us, unsigned nbits, uint16_t threshold_us)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < nbits && i < 32; i++)
        if (gap_us[i] > threshold_us) v |= BBM_BIT32(i);
    return v;
}

#endif /* BBM_CODEC_H */
