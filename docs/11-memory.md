# 11. Memory: alignment, copying, bitmaps, ring buffer

Header: [`bbm_mem.h`](../include/bbm/bbm_mem.h)

## 11.1 Alignment

An address is aligned to *n* if it is a multiple of *n*. For a power of two this means the low bits are 0, so rounding down clears them. Rounding up adds `n - 1` first.

```
align 8:   13 = 01101    down: 01000 = 8     up: (13 + 7) = 10100 -> 10000 = 16
```

<!-- code: bbm_mem.h bbm_align_down bbm_align_up bbm_is_aligned -->
```c
static inline uintptr_t bbm_align_down(uintptr_t v, uintptr_t align) { return v & ~(align - 1u); }
static inline uintptr_t bbm_align_up(uintptr_t v, uintptr_t align)   { return (v + align - 1u) & ~(align - 1u); }
static inline bool      bbm_is_aligned(uintptr_t v, uintptr_t align) { return (v & (align - 1u)) == 0; }
```

You need it for DMA buffers, MPU regions, flash pages, cache lines and memory allocators.

**DMA and the data cache (Cortex-M7, Cortex-A).** Cache maintenance works on whole lines, usually 32 bytes. A DMA buffer must start on a line and also *end* on one. Otherwise invalidating it destroys the variable next to it. Clean the cache before the DMA reads the buffer, and invalidate it before the CPU reads what the DMA wrote.

**Struct padding.** The compiler aligns every member. Sorting members from large to small removes most padding. State your assumption, and the compiler checks it: `BBM_STATIC_ASSERT(sizeof(hdr_t) == 12, hdr_size);`

## 11.2 Copy, move, fill

`memcpy` may copy in any order, so source and destination must not overlap. `memmove` handles overlap by choosing the direction: towards lower addresses copy forwards, towards higher addresses copy backwards.

<!-- code: bbm_mem.h bbm_memmove -->
```c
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
```

**Decision.** This version is here to explain the algorithm. Use the library's `memmove` in real code. If you write your own because you have no C library, note that GCC can recognise the loop in your `memcpy` and replace it with a call to `memcpy`: endless recursion. Compile that file with `-fno-tree-loop-distribute-patterns`.

`memset` repeats a byte. For 32-bit patterns use `bbm_fill32`. Example, *stack painting*: fill the stack with `0xA5A5A5A5` at start-up, and later count how many words still have that value to see the largest stack use.

For peripheral data registers, `memcpy` is wrong: it increments the destination and may use byte accesses. `bbm_reg_write_fifo` in [`bbm_reg.h`](../include/bbm/bbm_reg.h) writes whole words to one address.

## 11.3 Comparing and erasing secrets

`memcmp` stops at the first difference. Its run time tells an attacker how many bytes of a password or MAC were right. The constant-time version always looks at every byte.

<!-- code: bbm_mem.h bbm_equal_ct bbm_secure_zero -->
```c
static inline bool bbm_equal_ct(const void *a, const void *b, size_t n)
{
    const volatile uint8_t *x = (const volatile uint8_t *)a;
    const volatile uint8_t *y = (const volatile uint8_t *)b;
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff = (uint8_t)(diff | (x[i] ^ y[i]));
    return diff == 0;
}

static inline void bbm_secure_zero(void *p, size_t n)
{
    volatile uint8_t *b = (volatile uint8_t *)p;
    while (n--) *b++ = 0;
}
```

A `memset` just before a buffer goes out of scope has no visible effect, so the optimiser deletes it. `volatile` prevents that.

## 11.4 Bitmaps

**Problem.** Remember for 512 blocks or IDs which are in use. An array of `bool` needs 512 bytes, a bitmap 64.

**Algorithm.** Word index = `i / 32`, bit index = `i % 32`. To find a free entry, skip words that are all ones, then use `ctz` on the inverted word: 32 entries per step.

<!-- code: bbm_mem.h BBM_BITMAP_WORDS bbm_bitmap_set bbm_bitmap_find_zero bbm_bitmap_find_run -->
```c
#define BBM_BITMAP_WORDS(nbits) (((nbits) + 31u) / 32u)
static inline void bbm_bitmap_set(uint32_t *map, size_t i)        { map[i >> 5] |= BBM_BIT32(i & 31u); }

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

static inline size_t bbm_bitmap_find_run(const uint32_t *map, size_t nbits, size_t count)
{
    size_t run = 0;
    for (size_t i = 0; i < nbits; i++) {
        run = bbm_bitmap_test(map, i) ? 0 : run + 1;
        if (run == count) return i + 1 - count;
    }
    return nbits;
}
```

```c
uint32_t used[BBM_BITMAP_WORDS(100)] = { 0 };
size_t   id = bbm_bitmap_find_zero(used, 100);
assert(id == 0);
bbm_bitmap_set(used, id);
assert(bbm_bitmap_find_zero(used, 100) == 1);
assert(bbm_bitmap_find_run(used, 100, 8) == 1);
```

**Watch out.** Setting a bit is a read-modify-write. If an interrupt uses the same bitmap, protect it.

## 11.5 Ring buffer between interrupt and main loop

**Problem.** The UART interrupt produces bytes and the main loop consumes them. No locks, no lost bytes.

**Decisions.**

- *One writer per variable.* Only the producer writes `head`, only the consumer writes `tail`. So no read-modify-write is ever interrupted in a harmful way.
- *Counters run freely* and are masked only at the access. The common version with wrapped indices cannot tell "full" from "empty" without giving up one slot or adding a counter. Here `used = head - tail` is always right, also across the 2³² wrap.
- *Power-of-two size*, so that `& mask` replaces a division.
- *Order matters.* The data must be written before `head` says it is there. `volatile` alone does not order the non-volatile `buf` access, hence the barrier.

<!-- code: bbm_mem.h bbm_ring_t bbm_ring_put bbm_ring_get -->
```c
typedef struct {
    uint8_t          *buf;
    uint32_t          mask; /* size - 1, size is a power of two */
    volatile uint32_t head; /* written only by the producer */
    volatile uint32_t tail; /* written only by the consumer */
} bbm_ring_t;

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
```

**Limits.** One producer and one consumer. On one core, the default compiler barrier is enough. Between two cores, or with DMA on a Cortex-M7, define `BBM_BARRIER()` as `__DMB()`. The indices are 32 bits wide, so an 8- or 16-bit CPU needs several instructions to read or write one, and an interrupt can come in between. There, disable interrupts around the call in the main loop, or change the indices to a type the CPU handles in one instruction.

## 11.6 Transposing an 8×8 bit matrix

**Problem.** You have 8 rows of pixels, but the display wants columns. Or you want to send 8 data streams on 8 pins of one port at the same time.

**Algorithm.** Treat it as a 2×2 matrix of 4×4 blocks and swap the two blocks off the diagonal. Do the same inside with 2×2 blocks and with single bits. With all 64 bits in one integer, each level is one masked XOR swap: 3 steps instead of 64. The code starts with the single bits; the order of the levels does not matter.

<!-- code: bbm_mem.h bbm_transpose8 -->
```c
static inline void bbm_transpose8(uint8_t out[8], const uint8_t in[8])
{
    uint64_t x = 0, t;
    for (unsigned i = 0; i < 8; i++) x |= (uint64_t)in[i] << (8 * i);
    t = (x ^ (x >> 7)) & UINT64_C(0x00AA00AA00AA00AA);  x ^= t ^ (t << 7);
    t = (x ^ (x >> 14)) & UINT64_C(0x0000CCCC0000CCCC); x ^= t ^ (t << 14);
    t = (x ^ (x >> 28)) & UINT64_C(0x00000000F0F0F0F0); x ^= t ^ (t << 28);
    for (unsigned i = 0; i < 8; i++) out[i] = (uint8_t)(x >> (8 * i));
}
```

## 11.7 From a member back to its struct

`BBM_CONTAINER_OF` calculates the address of the struct from the address of one member. It lets a generic linked list or driver callback carry only a small `node`, and you still reach your own data.

<!-- code: bbm_mem.h BBM_CONTAINER_OF -->
```c
#define BBM_CONTAINER_OF(ptr, type, member) \
    ((type *)(void *)((char *)(ptr) - offsetof(type, member)))
```

```c
struct sensor { int id; uint8_t node; } s = { 42, 0 };
uint8_t *from_callback = &s.node;
assert(BBM_CONTAINER_OF(from_callback, struct sensor, node)->id == 42);
```
