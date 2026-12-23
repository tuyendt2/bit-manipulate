/* bbm_mem.h - alignment, copying, comparing, bitmaps, ring buffer, transpose. */
#ifndef BBM_MEM_H
#define BBM_MEM_H

#include "bbm_bits.h"

/* Fails to compile if cond is false. msg is an identifier. Works in C99. */
#define BBM_STATIC_ASSERT(cond, msg) typedef char bbm_static_assert_##msg[(cond) ? 1 : -1]

#define BBM_ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* Pointer to the struct that contains `member` at address ptr. */
#define BBM_CONTAINER_OF(ptr, type, member) \
    ((type *)(void *)((char *)(ptr) - offsetof(type, member)))

/* Orders normal memory accesses around it. Enough between an interrupt and the
 * main loop on one core. With several cores or DMA, define it as your
 * hardware barrier (for example __DMB()) before including this header. */
#ifndef BBM_BARRIER
#if defined(__GNUC__)
#define BBM_BARRIER() __asm__ volatile("" ::: "memory")
#else
#error "define BBM_BARRIER() for this compiler"
#endif
#endif

/* ---- alignment: align must be a power of two ------------------------------ */

static inline uintptr_t bbm_align_down(uintptr_t v, uintptr_t align) { return v & ~(align - 1u); }
static inline uintptr_t bbm_align_up(uintptr_t v, uintptr_t align)   { return (v + align - 1u) & ~(align - 1u); }
static inline bool      bbm_is_aligned(uintptr_t v, uintptr_t align) { return (v & (align - 1u)) == 0; }

/* ---- copy, fill, compare, erase -------------------------------------------- */

/* memmove written out. The direction makes overlapping areas safe. In real
 * code call memmove: the library version copies whole words. */
static inline void bbm_memmove(void *dst, const void *src, size_t n)
{
    uint8_t       *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if ((uintptr_t)d < (uintptr_t)s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else {
        for (size_t i = n; i-- > 0; ) d[i] = s[i];
    }
}

/* memset for 32-bit patterns (stack painting, RAM tests, frame buffers). */
static inline void bbm_fill32(uint32_t *dst, uint32_t pattern, size_t count)
{
    while (count--) *dst++ = pattern;
}

/* Compare secrets (keys, MACs). The time does not depend on where the first
 * difference is, unlike memcmp. */
static inline bool bbm_equal_ct(const void *a, const void *b, size_t n)
{
    const volatile uint8_t *x = (const volatile uint8_t *)a;
    const volatile uint8_t *y = (const volatile uint8_t *)b;
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff = (uint8_t)(diff | (x[i] ^ y[i]));
    return diff == 0;
}

/* Erase secrets. The compiler may delete a memset whose result is never read;
 * it may not delete volatile writes. */
static inline void bbm_secure_zero(void *p, size_t n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    while (n--) *b++ = 0;
}

static inline void bbm_memswap(void *a, void *b, size_t n)
{
    uint8_t *x = (uint8_t *)a, *y = (uint8_t *)b;
    while (n--) {
        uint8_t t = *x;
        *x++ = *y;
        *y++ = t;
    }
}

/* ---- bitmap: one bit per object ------------------------------------------- */

#define BBM_BITMAP_WORDS(nbits) (((nbits) + 31u) / 32u)

static inline void bbm_bitmap_set(uint32_t *map, size_t i)        { map[i >> 5] |= BBM_BIT32(i & 31u); }
static inline void bbm_bitmap_clear(uint32_t *map, size_t i)      { map[i >> 5] &= ~BBM_BIT32(i & 31u); }
static inline bool bbm_bitmap_test(const uint32_t *map, size_t i) { return ((map[i >> 5] >> (i & 31u)) & 1u) != 0; }

/* Index of the first 0 bit, or nbits if every bit is 1. Skips full words. */
static inline size_t bbm_bitmap_find_zero(const uint32_t *map, size_t nbits)
{
    for (size_t w = 0; w * 32u < nbits; w++) {
        if (map[w] != UINT32_MAX) {
            size_t i = w * 32u + bbm_ctz32(~map[w]);
            return i < nbits ? i : nbits;
        }
    }
    return nbits;
}

/* Start of the first run of `count` zero bits, or nbits if there is none. */
static inline size_t bbm_bitmap_find_run(const uint32_t *map, size_t nbits, size_t count)
{
    size_t run = 0;
    for (size_t i = 0; i < nbits; i++) {
        run = bbm_bitmap_test(map, i) ? 0 : run + 1;
        if (run == count) return i + 1 - count;
    }
    return nbits;
}

/* ---- byte ring buffer: one producer, one consumer, no lock ----------------- */

/* head and tail count up for ever and wrap at 2^32. The index is taken only at
 * the access, so all `size` bytes are usable and "full" differs from "empty". */
typedef struct {
    uint8_t          *buf;
    uint32_t          mask; /* size - 1, size is a power of two */
    volatile uint32_t head; /* written only by the producer */
    volatile uint32_t tail; /* written only by the consumer */
} bbm_ring_t;

static inline void bbm_ring_init(bbm_ring_t *r, uint8_t *buf, uint32_t size)
{
    BBM_ASSERT(bbm_is_pow2_32(size));
    r->buf  = buf;
    r->mask = size - 1u;
    r->head = 0;
    r->tail = 0;
}

static inline uint32_t bbm_ring_used(const bbm_ring_t *r) { return r->head - r->tail; }

static inline bool bbm_ring_put(bbm_ring_t *r, uint8_t byte)
{
    uint32_t head = r->head;
    if (head - r->tail > r->mask) return false; /* full */
    r->buf[head & r->mask] = byte;
    BBM_BARRIER(); /* the data must be there before the consumer sees head */
    r->head = head + 1u;
    return true;
}

static inline bool bbm_ring_get(bbm_ring_t *r, uint8_t *byte)
{
    uint32_t tail = r->tail;
    if (r->head == tail) return false; /* empty */
    BBM_BARRIER(); /* read the data only after seeing head */
    *byte = r->buf[tail & r->mask];
    BBM_BARRIER(); /* and before giving the slot back */
    r->tail = tail + 1u;
    return true;
}

/* ---- 8x8 bit matrix -------------------------------------------------------- */

/* Rows become columns: bit c of in[r] goes to bit r of out[c]. For LED
 * matrices, displays with vertical bytes, and driving 8 pins in parallel. */
static inline void bbm_transpose8(uint8_t out[8], const uint8_t in[8])
{
    uint64_t x = 0, t;
    for (unsigned i = 0; i < 8; i++) x |= (uint64_t)in[i] << (8 * i);
    t = (x ^ (x >> 7)) & UINT64_C(0x00AA00AA00AA00AA);  x ^= t ^ (t << 7);
    t = (x ^ (x >> 14)) & UINT64_C(0x0000CCCC0000CCCC); x ^= t ^ (t << 14);
    t = (x ^ (x >> 28)) & UINT64_C(0x00000000F0F0F0F0); x ^= t ^ (t << 28);
    for (unsigned i = 0; i < 8; i++) out[i] = (uint8_t)(x >> (8 * i));
}

#endif /* BBM_MEM_H */
