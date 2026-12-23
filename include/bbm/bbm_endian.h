/* bbm_endian.h - byte swap, byte-order load/store, register-pair word orders.
 *
 * load/store work on bytes with shifts. They give the same result on every
 * CPU, at every address, so they need no #if on the host byte order.
 */
#ifndef BBM_ENDIAN_H
#define BBM_ENDIAN_H

#include "bbm_bits.h"

/* ---- reversing the bytes of a value ------------------------------------ */

static inline uint16_t bbm_bswap16(uint16_t v)
{
    return (uint16_t)(((uint32_t)v >> 8) | ((uint32_t)v << 8));
}

static inline uint32_t bbm_bswap32(uint32_t v)
{
    return (v >> 24) | ((v >> 8) & UINT32_C(0x0000FF00)) |
           ((v << 8) & UINT32_C(0x00FF0000)) | (v << 24);
}

static inline uint64_t bbm_bswap64(uint64_t v)
{
    return ((uint64_t)bbm_bswap32((uint32_t)v) << 32) | bbm_bswap32((uint32_t)(v >> 32));
}

/* ---- big-endian (Motorola, network order): most significant byte first -- */

static inline uint16_t bbm_load_be16(const uint8_t *p)
{
    return (uint16_t)(((uint32_t)p[0] << 8) | p[1]);
}

static inline uint32_t bbm_load_be24(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static inline uint32_t bbm_load_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static inline uint64_t bbm_load_be64(const uint8_t *p)
{
    return ((uint64_t)bbm_load_be32(p) << 32) | bbm_load_be32(p + 4);
}

static inline void bbm_store_be16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void bbm_store_be24(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 16);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)v;
}

static inline void bbm_store_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static inline void bbm_store_be64(uint8_t *p, uint64_t v)
{
    bbm_store_be32(p, (uint32_t)(v >> 32));
    bbm_store_be32(p + 4, (uint32_t)v);
}

/* ---- little-endian (Intel): least significant byte first ---------------- */

static inline uint16_t bbm_load_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint32_t)p[1] << 8));
}

static inline uint32_t bbm_load_le24(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

static inline uint32_t bbm_load_le32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t bbm_load_le64(const uint8_t *p)
{
    return bbm_load_le32(p) | ((uint64_t)bbm_load_le32(p + 4) << 32);
}

static inline void bbm_store_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static inline void bbm_store_le24(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
}

static inline void bbm_store_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline void bbm_store_le64(uint8_t *p, uint64_t v)
{
    bbm_store_le32(p, (uint32_t)v);
    bbm_store_le32(p + 4, (uint32_t)(v >> 32));
}

/* ---- values already copied from the wire into a variable ---------------- */

/* htonl/ntohl style. Swaps on a little-endian CPU, does nothing on a
 * big-endian one, without asking which one it is. */
static inline uint32_t bbm_be32_to_cpu(uint32_t raw)
{
    uint8_t b[4];
    memcpy(b, &raw, sizeof b);
    return bbm_load_be32(b);
}

static inline uint16_t bbm_be16_to_cpu(uint16_t raw)
{
    uint8_t b[2];
    memcpy(b, &raw, sizeof b);
    return bbm_load_be16(b);
}

static inline bool bbm_host_is_little_endian(void)
{
    const uint16_t probe = 1;
    uint8_t first;
    memcpy(&first, &probe, 1);
    return first == 1;
}

/* ---- float bits --------------------------------------------------------- */

static inline uint32_t bbm_f32_to_bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}

static inline float bbm_f32_from_bits(uint32_t u)
{
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

/* ---- 32-bit values in pairs of 16-bit registers (Modbus) ---------------- */

/* A is the most significant byte. The enum value is the XOR that maps
 * "n-th most significant byte" to its index in the buffer. */
typedef enum {
    BBM_ORDER_ABCD = 0, /* big-endian                         */
    BBM_ORDER_BADC = 1, /* bytes swapped inside each register */
    BBM_ORDER_CDAB = 2, /* registers swapped ("word swap")    */
    BBM_ORDER_DCBA = 3  /* little-endian                      */
} bbm_order32_t;

static inline uint32_t bbm_load32_order(const uint8_t *p, bbm_order32_t order)
{
    unsigned k = (unsigned)order;
    return ((uint32_t)p[0 ^ k] << 24) | ((uint32_t)p[1 ^ k] << 16) |
           ((uint32_t)p[2 ^ k] << 8) | p[3 ^ k];
}

static inline void bbm_store32_order(uint8_t *p, uint32_t v, bbm_order32_t order)
{
    unsigned k = (unsigned)order;
    p[0 ^ k] = (uint8_t)(v >> 24);
    p[1 ^ k] = (uint8_t)(v >> 16);
    p[2 ^ k] = (uint8_t)(v >> 8);
    p[3 ^ k] = (uint8_t)v;
}

/* ---- buffers ------------------------------------------------------------ */

/* Reverse len bytes in place. */
static inline void bbm_reverse_bytes(uint8_t *buf, size_t len)
{
    for (size_t i = 0, j = len; i + 1 < j; i++) {
        j--;
        uint8_t t = buf[i];
        buf[i] = buf[j];
        buf[j] = t;
    }
}

/* Swap the byte order of `count` elements of `elem_size` bytes in place. */
static inline void bbm_swap_elements(uint8_t *buf, size_t elem_size, size_t count)
{
    for (size_t i = 0; i < count; i++) bbm_reverse_bytes(buf + i * elem_size, elem_size);
}

#endif /* BBM_ENDIAN_H */
