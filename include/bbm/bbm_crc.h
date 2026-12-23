/* bbm_crc.h - CRC of any width up to 32 bits, and simple checksums. */
#ifndef BBM_CRC_H
#define BBM_CRC_H

#include "bbm_bits.h"

/* The usual parameter model. poly and init are written in normal (not
 * reflected) form, as in the published catalogues. */
typedef struct {
    uint8_t  width;  /* 3..32 */
    bool     refin;  /* bytes enter LSB first                 */
    bool     refout; /* result is mirrored before the last XOR */
    uint32_t poly;
    uint32_t init;
    uint32_t xorout;
} bbm_crc_params_t;

/*                                                          width refin  refout poly        init        xorout */
static const bbm_crc_params_t BBM_CRC8_SMBUS           = {  8, false, false, 0x07,       0x00,       0x00 };
static const bbm_crc_params_t BBM_CRC8_SAE_J1850       = {  8, false, false, 0x1D,       0xFF,       0xFF };
static const bbm_crc_params_t BBM_CRC8_AUTOSAR         = {  8, false, false, 0x2F,       0xFF,       0xFF };
static const bbm_crc_params_t BBM_CRC8_MAXIM           = {  8, true,  true,  0x31,       0x00,       0x00 }; /* 1-Wire */
static const bbm_crc_params_t BBM_CRC8_SENSIRION       = {  8, false, false, 0x31,       0xFF,       0x00 }; /* = NRSC-5 */
static const bbm_crc_params_t BBM_CRC15_CAN            = { 15, false, false, 0x4599,     0x0000,     0x0000 };
static const bbm_crc_params_t BBM_CRC16_ARC            = { 16, true,  true,  0x8005,     0x0000,     0x0000 };
static const bbm_crc_params_t BBM_CRC16_MODBUS         = { 16, true,  true,  0x8005,     0xFFFF,     0x0000 };
static const bbm_crc_params_t BBM_CRC16_CCITT_FALSE    = { 16, false, false, 0x1021,     0xFFFF,     0x0000 }; /* = IBM-3740 */
static const bbm_crc_params_t BBM_CRC16_XMODEM         = { 16, false, false, 0x1021,     0x0000,     0x0000 };
static const bbm_crc_params_t BBM_CRC16_KERMIT         = { 16, true,  true,  0x1021,     0x0000,     0x0000 };
static const bbm_crc_params_t BBM_CRC16_X25            = { 16, true,  true,  0x1021,     0xFFFF,     0xFFFF }; /* HDLC */
static const bbm_crc_params_t BBM_CRC32                = { 32, true,  true,  0x04C11DB7, 0xFFFFFFFF, 0xFFFFFFFF }; /* Ethernet, zip */
static const bbm_crc_params_t BBM_CRC32_MPEG2          = { 32, false, false, 0x04C11DB7, 0xFFFFFFFF, 0x00000000 };
static const bbm_crc_params_t BBM_CRC32C               = { 32, true,  true,  0x1EDC6F41, 0xFFFFFFFF, 0xFFFFFFFF }; /* iSCSI */
static const bbm_crc_params_t BBM_CRC32_AUTOSAR        = { 32, true,  true,  0xF4ACFB13, 0xFFFFFFFF, 0xFFFFFFFF }; /* E2E P4 */

/* ---- incremental interface: start, update (any number), finish ---------- */

/* While running, a reflected CRC keeps its register mirrored. A normal CRC
 * keeps it left-aligned in 32 bits. That way one loop serves every width. */
static inline uint32_t bbm_crc_start(const bbm_crc_params_t *p)
{
    return p->refin ? bbm_reverse_bits(p->init, p->width) : p->init << (32 - p->width);
}

/* Bit by bit: 8 steps per byte, no table. */
static inline uint32_t bbm_crc_update(const bbm_crc_params_t *p, uint32_t crc,
                                      const uint8_t *data, size_t len)
{
    if (p->refin) {
        const uint32_t poly = bbm_reverse_bits(p->poly, p->width);
        while (len--) {
            crc ^= *data++;
            for (int i = 0; i < 8; i++) crc = (crc & 1u) ? (crc >> 1) ^ poly : crc >> 1;
        }
    } else {
        const uint32_t poly = p->poly << (32 - p->width);
        while (len--) {
            crc ^= (uint32_t)*data++ << 24;
            for (int i = 0; i < 8; i++) crc = (crc & UINT32_C(0x80000000)) ? (crc << 1) ^ poly : crc << 1;
        }
    }
    return crc;
}

static inline uint32_t bbm_crc_finish(const bbm_crc_params_t *p, uint32_t crc)
{
    if (!p->refin) crc >>= 32 - p->width;
    if (p->refin != p->refout) crc = bbm_reverse_bits(crc, p->width);
    return (crc ^ p->xorout) & bbm_mask32(p->width);
}

static inline uint32_t bbm_crc(const bbm_crc_params_t *p, const uint8_t *data, size_t len)
{
    return bbm_crc_finish(p, bbm_crc_update(p, bbm_crc_start(p), data, len));
}

/* ---- table versions ----------------------------------------------------- */

/* table[b] = what 8 steps do to a register that holds only the byte b. */
static inline void bbm_crc_make_table(const bbm_crc_params_t *p, uint32_t table[256])
{
    for (unsigned b = 0; b < 256; b++) {
        const uint8_t byte = (uint8_t)b;
        table[b] = bbm_crc_update(p, 0, &byte, 1);
    }
}

/* One lookup per byte. Interchangeable with bbm_crc_update. */
static inline uint32_t bbm_crc_update_table(const bbm_crc_params_t *p, const uint32_t table[256],
                                            uint32_t crc, const uint8_t *data, size_t len)
{
    if (p->refin) {
        while (len--) crc = (crc >> 8) ^ table[(crc ^ *data++) & 0xFFu];
    } else {
        while (len--) crc = (crc << 8) ^ table[(crc >> 24) ^ *data++];
    }
    return crc;
}

/* CRC-32 with 16 constants: two lookups per byte. Pass 0 to start, and the
 * previous result to continue. */
static inline uint32_t bbm_crc32_nibble(uint32_t crc, const uint8_t *data, size_t len)
{
    static const uint32_t t[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C
    };
    crc = ~crc;
    while (len--) {
        crc ^= *data++;
        crc = (crc >> 4) ^ t[crc & 15u];
        crc = (crc >> 4) ^ t[crc & 15u];
    }
    return ~crc;
}

/* CRC-16 with poly 0x1021, no table and no inner loop. crc = 0xFFFF for
 * CCITT-FALSE, 0 for XMODEM. */
static inline uint16_t bbm_crc16_1021(uint16_t crc, const uint8_t *data, size_t len)
{
    uint32_t c = crc;
    while (len--) {
        c = ((c >> 8) | (c << 8)) & 0xFFFFu;
        c ^= *data++;
        c ^= (c & 0xFFu) >> 4;
        c ^= (c << 12) & 0xFFFFu;
        c ^= (c & 0xFFu) << 5;
    }
    return (uint16_t)c;
}

/* ---- checksums ---------------------------------------------------------- */

static inline uint8_t bbm_sum8(const uint8_t *data, size_t len)
{
    uint32_t s = 0;
    while (len--) s += *data++;
    return (uint8_t)s;
}

/* Data plus this byte sums to 0 mod 256 (Intel HEX, Modbus ASCII LRC). */
static inline uint8_t bbm_sum8_negated(const uint8_t *data, size_t len)
{
    return (uint8_t)(0u - bbm_sum8(data, len));
}

/* XOR of all bytes (NMEA 0183). */
static inline uint8_t bbm_xor8(const uint8_t *data, size_t len)
{
    uint8_t x = 0;
    while (len--) x ^= *data++;
    return x;
}

/* LIN: 8-bit sum with the carry added back, then inverted. Pass seed = 0 for
 * the classic checksum and seed = protected ID for the enhanced one. */
static inline uint8_t bbm_lin_checksum(uint8_t seed, const uint8_t *data, size_t len)
{
    uint32_t s = seed;
    while (len--) {
        s += *data++;
        if (s > 0xFFu) s -= 0xFFu;
    }
    return (uint8_t)~s;
}

/* Internet checksum, RFC 1071 (IPv4, UDP, TCP). Store the result big-endian. */
static inline uint16_t bbm_inet_checksum(const uint8_t *data, size_t len)
{
    uint32_t s = 0;
    for (; len >= 2; data += 2, len -= 2) {
        s += ((uint32_t)data[0] << 8) | data[1];
        s = (s & 0xFFFFu) + (s >> 16);
    }
    if (len) s += (uint32_t)data[0] << 8;
    s = (s & 0xFFFFu) + (s >> 16);
    return (uint16_t)~s;
}

static inline uint16_t bbm_fletcher16(const uint8_t *data, size_t len)
{
    uint32_t a = 0, b = 0;
    while (len--) {
        a = (a + *data++) % 255u;
        b = (b + a) % 255u;
    }
    return (uint16_t)((b << 8) | a);
}

static inline uint32_t bbm_adler32(const uint8_t *data, size_t len)
{
    uint32_t a = 1, b = 0;
    while (len--) {
        a = (a + *data++) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

#endif /* BBM_CRC_H */
