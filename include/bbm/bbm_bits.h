/* bbm_bits.h - masks, fields, shifts, rotates, bit counting, bit permutation.
 *
 * Conventions used by every bbm header:
 *  - bit 0 is the least significant bit;
 *  - values are unsigned until the last step;
 *  - a BBM_ASSERT states a precondition. It is empty by default. Build with
 *    -DBBM_ASSERT=assert (and <assert.h>) while developing.
 */
#ifndef BBM_BITS_H
#define BBM_BITS_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef BBM_ASSERT
#define BBM_ASSERT(cond) ((void)0)
#endif

/* ---- masks ------------------------------------------------------------- */

#define BBM_BIT32(n) (UINT32_C(1) << (n))
#define BBM_BIT64(n) (UINT64_C(1) << (n))

/* Bits hi..lo set, both inclusive, 31 >= hi >= lo >= 0. Constant expression. */
#define BBM_GENMASK32(hi, lo) \
    ((UINT32_MAX << (lo)) & (UINT32_MAX >> (31 - (hi))))

/* Low `width` bits set, width 0..32 (0..64). */
static inline uint32_t bbm_mask32(unsigned width)
{
    BBM_ASSERT(width <= 32);
    return width >= 32 ? UINT32_MAX : (UINT32_C(1) << width) - 1u;
}

static inline uint64_t bbm_mask64(unsigned width)
{
    BBM_ASSERT(width <= 64);
    return width >= 64 ? UINT64_MAX : (UINT64_C(1) << width) - 1u;
}

/* ---- single bits ------------------------------------------------------- */

static inline uint32_t bbm_bit_set32(uint32_t v, unsigned n)    { return v | BBM_BIT32(n); }
static inline uint32_t bbm_bit_clear32(uint32_t v, unsigned n)  { return v & ~BBM_BIT32(n); }
static inline uint32_t bbm_bit_toggle32(uint32_t v, unsigned n) { return v ^ BBM_BIT32(n); }
static inline bool     bbm_bit_test32(uint32_t v, unsigned n)   { return ((v >> n) & 1u) != 0; }

static inline uint32_t bbm_bit_write32(uint32_t v, unsigned n, bool on)
{
    return (v & ~BBM_BIT32(n)) | ((uint32_t)on << n);
}

/* Take bits from b where mask is 1 and from a where mask is 0. */
static inline uint32_t bbm_merge32(uint32_t a, uint32_t b, uint32_t mask)
{
    return a ^ ((a ^ b) & mask);
}

/* ---- fields inside one word -------------------------------------------- */

static inline uint32_t bbm_field_get32(uint32_t word, unsigned pos, unsigned width)
{
    BBM_ASSERT(pos < 32 && width >= 1 && width <= 32 - pos);
    return (word >> pos) & bbm_mask32(width);
}

/* Bits of `val` above `width` are dropped, so neighbours are never damaged. */
static inline uint32_t bbm_field_set32(uint32_t word, unsigned pos, unsigned width, uint32_t val)
{
    BBM_ASSERT(pos < 32 && width >= 1 && width <= 32 - pos);
    uint32_t mask = bbm_mask32(width) << pos;
    return (word & ~mask) | ((val << pos) & mask);
}

/* The same, described by the mask alone (as vendor headers do).
 * mask & (~mask + 1) is the lowest set bit; multiplying or dividing by it is
 * a shift by the field position. With a constant mask it compiles to one. */
#define BBM_LOWBIT32(mask)        ((uint32_t)(mask) & (~(uint32_t)(mask) + 1u))
#define BBM_FIELD_GET(mask, word) (((uint32_t)(word) & (uint32_t)(mask)) / BBM_LOWBIT32(mask))
#define BBM_FIELD_PREP(mask, val) (((uint32_t)(val) * BBM_LOWBIT32(mask)) & (uint32_t)(mask))

/* ---- signed values ----------------------------------------------------- */

/* Reinterpret two's complement bits as signed, with no implementation-defined
 * conversion. Compilers reduce these to nothing. */
static inline int32_t bbm_u32_to_i32(uint32_t v)
{
    return v <= (uint32_t)INT32_MAX ? (int32_t)v : -(int32_t)(UINT32_MAX - v) - 1;
}

static inline int64_t bbm_u64_to_i64(uint64_t v)
{
    return v <= (uint64_t)INT64_MAX ? (int64_t)v : -(int64_t)(UINT64_MAX - v) - 1;
}

/* Sign-extend the low `width` bits of v, width 1..32 (1..64). */
static inline int32_t bbm_sext32(uint32_t v, unsigned width)
{
    BBM_ASSERT(width >= 1 && width <= 32);
    uint32_t sign = UINT32_C(1) << (width - 1);
    v &= bbm_mask32(width);
    return bbm_u32_to_i32((v ^ sign) - sign);
}

static inline int64_t bbm_sext64(uint64_t v, unsigned width)
{
    BBM_ASSERT(width >= 1 && width <= 64);
    uint64_t sign = UINT64_C(1) << (width - 1);
    v &= bbm_mask64(width);
    return bbm_u64_to_i64((v ^ sign) - sign);
}

/* ---- shifts defined for every count ------------------------------------ */

static inline uint32_t bbm_shl32(uint32_t v, unsigned n) { return n < 32 ? v << n : 0; }
static inline uint32_t bbm_shr32(uint32_t v, unsigned n) { return n < 32 ? v >> n : 0; }

/* Arithmetic shift right: copies of the sign bit come in from the left. */
static inline int32_t bbm_asr32(int32_t v, unsigned n)
{
    if (n > 31) n = 31;
    return v < 0 ? ~(~v >> n) : v >> n;
}

/* ---- rotates ----------------------------------------------------------- */

static inline uint32_t bbm_rotl32(uint32_t v, unsigned n)
{
    n &= 31;
    return (v << n) | (v >> ((32 - n) & 31));
}

static inline uint32_t bbm_rotr32(uint32_t v, unsigned n)
{
    n &= 31;
    return (v >> n) | (v << ((32 - n) & 31));
}

/* Rotate the low `width` bits (1..32) left by n; higher bits come out as 0.
 * bbm_rotl(v, 8, n) and bbm_rotl(v, 16, n) are the 8- and 16-bit rotates. */
static inline uint32_t bbm_rotl(uint32_t v, unsigned width, unsigned n)
{
    BBM_ASSERT(width >= 1 && width <= 32);
    uint32_t mask = bbm_mask32(width);
    v &= mask;
    n %= width;
    return n == 0 ? v : ((v << n) | (v >> (width - n))) & mask;
}

static inline uint32_t bbm_rotr(uint32_t v, unsigned width, unsigned n)
{
    return bbm_rotl(v, width, width - n % width);
}

/* ---- counting ---------------------------------------------------------- */

/* Number of set bits: add neighbours in groups of 2, 4, 8, then sum bytes. */
static inline unsigned bbm_popcount32(uint32_t v)
{
    v = v - ((v >> 1) & UINT32_C(0x55555555));
    v = (v & UINT32_C(0x33333333)) + ((v >> 2) & UINT32_C(0x33333333));
    v = (v + (v >> 4)) & UINT32_C(0x0F0F0F0F);
    return (unsigned)((uint32_t)(v * UINT32_C(0x01010101)) >> 24);
}

/* 1 if the number of set bits is odd. */
static inline unsigned bbm_parity32(uint32_t v)
{
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    return (unsigned)((UINT32_C(0x6996) >> (v & 15u)) & 1u);
}

/* Leading zeros by binary search; 32 for v == 0. */
static inline unsigned bbm_clz32_portable(uint32_t v)
{
    unsigned n = 0;
    if (v == 0) return 32;
    if (v < UINT32_C(0x00010000)) { n += 16; v <<= 16; }
    if (v < UINT32_C(0x01000000)) { n += 8;  v <<= 8; }
    if (v < UINT32_C(0x10000000)) { n += 4;  v <<= 4; }
    if (v < UINT32_C(0x40000000)) { n += 2;  v <<= 2; }
    if (v < UINT32_C(0x80000000)) { n += 1; }
    return n;
}

static inline unsigned bbm_clz32(uint32_t v)
{
#if defined(__GNUC__) && UINT_MAX == 0xFFFFFFFFu
    return v == 0 ? 32u : (unsigned)__builtin_clz(v); /* builtin is undefined for 0 */
#else
    return bbm_clz32_portable(v);
#endif
}

/* Isolate the lowest set bit; clear the lowest set bit. */
static inline uint32_t bbm_lowest_set32(uint32_t v)   { return v & (~v + 1u); }
static inline uint32_t bbm_clear_lowest32(uint32_t v) { return v & (v - 1u); }

/* Index of the lowest set bit; 32 for v == 0. */
static inline unsigned bbm_ctz32(uint32_t v)
{
    return v == 0 ? 32u : 31u - bbm_clz32(bbm_lowest_set32(v));
}

/* ---- powers of two ----------------------------------------------------- */

static inline bool bbm_is_pow2_32(uint32_t v) { return v != 0 && (v & (v - 1u)) == 0; }

/* floor(log2(v)), v != 0 */
static inline unsigned bbm_log2_32(uint32_t v)
{
    BBM_ASSERT(v != 0);
    return 31u - bbm_clz32(v);
}

/* Smallest power of two >= v; 1 for v == 0; 0 if it does not fit in 32 bits. */
static inline uint32_t bbm_ceil_pow2_32(uint32_t v)
{
    if (v <= 1) return 1;
    return bbm_shl32(1, 32u - bbm_clz32(v - 1u));
}

/* ---- permuting bits ---------------------------------------------------- */

/* Mirror all 32 bits: swap neighbours, pairs, nibbles, bytes, halves. */
static inline uint32_t bbm_reverse32(uint32_t v)
{
    v = ((v >> 1) & UINT32_C(0x55555555)) | ((v & UINT32_C(0x55555555)) << 1);
    v = ((v >> 2) & UINT32_C(0x33333333)) | ((v & UINT32_C(0x33333333)) << 2);
    v = ((v >> 4) & UINT32_C(0x0F0F0F0F)) | ((v & UINT32_C(0x0F0F0F0F)) << 4);
    v = ((v >> 8) & UINT32_C(0x00FF00FF)) | ((v & UINT32_C(0x00FF00FF)) << 8);
    return (v >> 16) | (v << 16);
}

/* Mirror the low `width` bits, width 1..32. */
static inline uint32_t bbm_reverse_bits(uint32_t v, unsigned width)
{
    BBM_ASSERT(width >= 1 && width <= 32);
    return bbm_reverse32(v) >> (32 - width);
}

static inline uint8_t bbm_reverse8(uint8_t v) { return (uint8_t)bbm_reverse_bits(v, 8); }

/* Exchange two non-overlapping groups of `width` bits at positions i and j. */
static inline uint32_t bbm_swap_fields32(uint32_t v, unsigned i, unsigned j, unsigned width)
{
    uint32_t diff = ((v >> i) ^ (v >> j)) & bbm_mask32(width);
    return v ^ ((diff << i) | (diff << j));
}

/* Collect the bits selected by mask into the low end (like x86 PEXT). */
static inline uint32_t bbm_gather32(uint32_t v, uint32_t mask)
{
    uint32_t out = 0;
    for (uint32_t bit = 1; mask != 0; bit <<= 1) {
        if (v & bbm_lowest_set32(mask)) out |= bit;
        mask = bbm_clear_lowest32(mask);
    }
    return out;
}

/* Spread the low bits of v over the positions selected by mask (PDEP). */
static inline uint32_t bbm_scatter32(uint32_t v, uint32_t mask)
{
    uint32_t out = 0;
    for (; mask != 0; v >>= 1) {
        if (v & 1u) out |= bbm_lowest_set32(mask);
        mask = bbm_clear_lowest32(mask);
    }
    return out;
}

#endif /* BBM_BITS_H */
