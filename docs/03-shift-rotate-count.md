# 3. Shift, rotate, count, permute

Header: [`bbm_bits.h`](../include/bbm/bbm_bits.h)

## 3.1 Shifts

| Shift | Bits that come in | Meaning | Function |
|---|---|---|---|
| logical left | 0 | × 2ⁿ | `bbm_shl32` |
| logical right | 0 | ÷ 2ⁿ, unsigned | `bbm_shr32` |
| arithmetic right | copies of the sign | ÷ 2ⁿ, signed, rounded *down* | `bbm_asr32` |

The functions accept any count. Use the plain operator when the count is a constant.

`bbm_asr32` uses `~(~v >> n)` for negative values. `~v` is non-negative, so shifting it is well defined, and inverting back turns the zeros that came in into ones.

<!-- code: bbm_bits.h bbm_shl32 bbm_shr32 bbm_asr32 -->
```c
static inline uint32_t bbm_shl32(uint32_t v, unsigned n) { return n < 32 ? v << n : 0; }
static inline uint32_t bbm_shr32(uint32_t v, unsigned n) { return n < 32 ? v >> n : 0; }

static inline int32_t bbm_asr32(int32_t v, unsigned n)
{
    if (n > 31) n = 31;
    return v < 0 ? ~(~v >> n) : v >> n;
}
```

**Watch out.** Arithmetic shift is not the same as `/`. `-5 / 4` is −1 because C rounds towards zero, while `bbm_asr32(-5, 2)` is −2.

## 3.2 Rotate

**Problem.** Bits that leave on one side come back on the other. C has no operator for it. Used in CRCs, hashes, ciphers, and LED patterns.

**Algorithm.** Two shifts that together cover all 32 positions, joined with OR. The obvious second count `32 - n` is 32 when `n == 0`, which is undefined. `& 31` turns it into 0, and `v | v` is still `v`.

<!-- code: bbm_bits.h bbm_rotl32 bbm_rotr32 -->
```c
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
```

**Decision.** This exact form has no branch, and GCC and Clang recognise it as a rotate instruction. A version with `if (n == 0)` is correct as well, but older compilers do not recognise it.

For other widths, use one general function. It handles 8 and 16 bits as well as 12-bit or 28-bit rotates (DES keys).

<!-- code: bbm_bits.h bbm_rotl -->
```c
static inline uint32_t bbm_rotl(uint32_t v, unsigned width, unsigned n)
{
    BBM_ASSERT(width >= 1 && width <= 32);
    uint32_t mask = bbm_mask32(width);
    v &= mask;
    n %= width;
    return n == 0 ? v : ((v << n) | (v >> (width - n))) & mask;
}
```

```c
assert(bbm_rotl32(0x80000001u, 1) == 0x00000003u);
assert(bbm_rotl(0x81, 8, 1) == 0x03);
assert(bbm_rotl(0x801, 12, 4) == 0x018);
```

## 3.3 Counting bits

### Population count (number of ones)

| Method | Steps | Choose it when |
|---|---|---|
| Loop with `v &= v - 1` | one per *set* bit | few bits are set, code size matters |
| 256-byte table | 4 lookups | flash is free and cached |
| Parallel sum (SWAR) | 12 operations, always | default: constant time, no table |
| CPU instruction | 1 | the CPU has it. Cortex-M0 to M33 do not |

**Algorithm of the parallel sum.** Treat the word as 16 two-bit counters, then 8 four-bit counters, then 4 bytes, adding neighbours each time. The multiplication then adds the four bytes into the top byte.

```
bits        1 1   0 1   1 0   1 1
pairs        10    01    01    10      each pair holds its own count: 2 1 1 2
nibbles        0011        0011        3 3
byte              00000110             6
```

The first step uses a small trick: for a pair with value `ab`, `ab - a` is 0, 1, 1, 2 for 00, 01, 10, 11.

<!-- code: bbm_bits.h bbm_popcount32 -->
```c
static inline unsigned bbm_popcount32(uint32_t v)
{
    v = v - ((v >> 1) & UINT32_C(0x55555555));
    v = (v & UINT32_C(0x33333333)) + ((v >> 2) & UINT32_C(0x33333333));
    v = (v + (v >> 4)) & UINT32_C(0x0F0F0F0F);
    return (unsigned)((uint32_t)(v * UINT32_C(0x01010101)) >> 24);
}
```

### Parity

Only "odd or even" is needed, so XOR replaces addition. Fold the word in half until 4 bits remain, then look up those 4 bits in the 16-bit constant `0x6996`, a table stored in a number: bit *i* of it is the parity of *i*.

<!-- code: bbm_bits.h bbm_parity32 -->
```c
static inline unsigned bbm_parity32(uint32_t v)
{
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    return (unsigned)((UINT32_C(0x6996) >> (v & 15u)) & 1u);
}
```

### Leading and trailing zeros, log2

`clz` gives the highest set bit, `ctz` the lowest. They are the base for priority encoders ("which interrupt has the highest priority?"), log2, normalisation and memory allocators.

**Algorithm.** Binary search. If the upper half is empty, count 16 and move the lower half up. Repeat with 8, 4, 2, 1. For `ctz`, isolate the lowest set bit with `v & -v` and use `clz` on it.

```
v          0101 1000
-v         1010 1000      invert and add 1: everything above the lowest 1 is inverted
v & -v     0000 1000
v & (v-1)  0101 0000      the lowest 1 removed
```

**Decision.** Use the compiler built-in where it exists, because `clz` is a single instruction on Cortex-M3 and later. The built-in is undefined for 0, so the function tests for 0 first and returns 32. The portable version is tested against it.

<!-- code: bbm_bits.h bbm_clz32_portable bbm_clz32 bbm_lowest_set32 bbm_clear_lowest32 bbm_ctz32 -->
```c
static inline unsigned bbm_clz32_portable(uint32_t v)
{
    unsigned n = 0;
    if (v == 0) return 32;
    if (v < UINT32_C(0x00010000)) { n += 16; v <<= 16; }

static inline unsigned bbm_clz32(uint32_t v)
{
#if defined(__GNUC__) && UINT_MAX == 0xFFFFFFFFu
    return v == 0 ? 32u : (unsigned)__builtin_clz(v); /* builtin is undefined for 0 */
#else
    return bbm_clz32_portable(v);
#endif
}

static inline uint32_t bbm_lowest_set32(uint32_t v)   { return v & (~v + 1u); }
static inline uint32_t bbm_clear_lowest32(uint32_t v) { return v & (v - 1u); }

static inline unsigned bbm_ctz32(uint32_t v)
{
    return v == 0 ? 32u : 31u - bbm_clz32(bbm_lowest_set32(v));
}
```

Loop over the set bits only, for example over pending flags:

```c
uint32_t pending = 0x80000012u;
unsigned handled[3], n = 0;
while (pending != 0) {
    handled[n++] = bbm_ctz32(pending);
    pending = bbm_clear_lowest32(pending);
}
assert(n == 3 && handled[0] == 1 && handled[1] == 4 && handled[2] == 31);
```

### Powers of two

A power of two has exactly one bit set, so removing the lowest one leaves 0. The extra test is for 0 itself. To round up, take the bit length of `v - 1`; the `- 1` keeps exact powers unchanged.

<!-- code: bbm_bits.h bbm_is_pow2_32 bbm_log2_32 bbm_ceil_pow2_32 -->
```c
static inline bool bbm_is_pow2_32(uint32_t v) { return v != 0 && (v & (v - 1u)) == 0; }

static inline unsigned bbm_log2_32(uint32_t v)
{
    BBM_ASSERT(v != 0);
    return 31u - bbm_clz32(v);
}

static inline uint32_t bbm_ceil_pow2_32(uint32_t v)
{
    if (v <= 1) return 1;
    return bbm_shl32(1, 32u - bbm_clz32(v - 1u));
}
```

## 3.4 Mirror the bits

**Problem.** A sensor sends LSB first and the SPI peripheral only receives MSB first. Or a CRC is defined as "reflected".

**Algorithm.** Divide and conquer: swap neighbouring bits, then pairs, nibbles, bytes and halves. Five steps instead of 32.

```
abcd efgh  ->  badc fehg  ->  dcba hgfe  ->  hgfe dcba
```

<!-- code: bbm_bits.h bbm_reverse32 bbm_reverse_bits -->
```c
static inline uint32_t bbm_reverse32(uint32_t v)
{
    v = ((v >> 1) & UINT32_C(0x55555555)) | ((v & UINT32_C(0x55555555)) << 1);
    v = ((v >> 2) & UINT32_C(0x33333333)) | ((v & UINT32_C(0x33333333)) << 2);
    v = ((v >> 4) & UINT32_C(0x0F0F0F0F)) | ((v & UINT32_C(0x0F0F0F0F)) << 4);
    v = ((v >> 8) & UINT32_C(0x00FF00FF)) | ((v & UINT32_C(0x00FF00FF)) << 8);
    return (v >> 16) | (v << 16);
}

static inline uint32_t bbm_reverse_bits(uint32_t v, unsigned width)
{
    BBM_ASSERT(width >= 1 && width <= 32);
    return bbm_reverse32(v) >> (32 - width);
}
```

A mirrored 5-bit value is the mirrored 32-bit word shifted down by 27. One function therefore serves every width.

**Watch out.** Mirroring *bits* and swapping *bytes* are different things. First check whether the peripheral has an "LSB first" option. Most SPI blocks do, and it costs nothing.

## 3.5 Move bits around

| Function | Does | Use |
|---|---|---|
| `bbm_swap_fields32` | exchanges two groups of bits | nibble swap, RGB ↔ BGR |
| `bbm_gather32` | collects the bits under a mask into the low end | a value wired to scattered port pins |
| `bbm_scatter32` | the inverse | writing such a port |

`bbm_swap_fields32` uses the *XOR swap*: compute where the two groups differ, then flip exactly those bits in both.

<!-- code: bbm_bits.h bbm_swap_fields32 bbm_gather32 bbm_scatter32 -->
```c
static inline uint32_t bbm_swap_fields32(uint32_t v, unsigned i, unsigned j, unsigned width)
{
    uint32_t diff = ((v >> i) ^ (v >> j)) & bbm_mask32(width);
    return v ^ ((diff << i) | (diff << j));
}

static inline uint32_t bbm_gather32(uint32_t v, uint32_t mask)
{
    uint32_t out = 0;
    for (uint32_t bit = 1; mask != 0; bit <<= 1) {
        if (v & bbm_lowest_set32(mask)) out |= bit;
        mask = bbm_clear_lowest32(mask);
    }
    return out;
}

static inline uint32_t bbm_scatter32(uint32_t v, uint32_t mask)
{
    uint32_t out = 0;
    for (; mask != 0; v >>= 1) {
        if (v & 1u) out |= bbm_lowest_set32(mask);
        mask = bbm_clear_lowest32(mask);
    }
    return out;
}
```

```c
/* A 4-bit DIP switch on port pins 1, 4, 5 and 11. */
const uint32_t pins = (1u << 1) | (1u << 4) | (1u << 5) | (1u << 11);
assert(bbm_gather32(0x0812, pins) == 0xB);
assert(bbm_scatter32(0xB, pins) == 0x0812);
/* RGB888 to BGR888 */
assert(bbm_swap_fields32(0x112233, 0, 16, 8) == 0x332211);
```
