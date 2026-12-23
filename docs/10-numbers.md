# 10. Numbers: overflow, wrap-around, sensor formats, fixed point

Header: [`bbm_num.h`](../include/bbm/bbm_num.h)

## 10.1 Saturation

**Problem.** `30000 + 10000` in an `int16_t` becomes −25536. For a motor controller or audio, the limit (32767) is a far better answer than a sign change.

**Algorithm.** Signed: calculate in the next larger type, then clamp. Unsigned: no larger type is needed, because after an overflow the sum is smaller than each operand.

<!-- code: bbm_num.h bbm_clamp_i32 bbm_sat_add_i16 bbm_sat_i64_to_i32 bbm_sat_add_i32 bbm_sat_add_u32 bbm_sat_sub_u32 -->
```c
static inline int32_t bbm_clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static inline int16_t bbm_sat_add_i16(int16_t a, int16_t b)
{
    return (int16_t)bbm_clamp_i32((int32_t)a + b, INT16_MIN, INT16_MAX);
}

static inline int32_t bbm_sat_i64_to_i32(int64_t v)
{
    return v < INT32_MIN ? INT32_MIN : v > INT32_MAX ? INT32_MAX : (int32_t)v;
}

static inline int32_t bbm_sat_add_i32(int32_t a, int32_t b) { return bbm_sat_i64_to_i32((int64_t)a + b); }

static inline uint32_t bbm_sat_add_u32(uint32_t a, uint32_t b)
{
    uint32_t s = a + b;
    return s < a ? UINT32_MAX : s;
}

static inline uint32_t bbm_sat_sub_u32(uint32_t a, uint32_t b) { return a > b ? a - b : 0; }
```

**Watch out.** Signed overflow is undefined, so testing *after* the addition (`if (a + b < a)`) does not work. The compiler may remove the test. Cortex-M3/M4 have `SSAT`, `USAT` and (M4) `QADD` for this; use the CMSIS intrinsics if a profile shows you need them.

Two related traps:

<!-- code: bbm_num.h bbm_add_size bbm_mul_size bbm_avg_u32 bbm_abs_u32 -->
```c
static inline bool bbm_add_size(size_t a, size_t b, size_t *out)
{
    if (b > SIZE_MAX - a) return false;
    *out = a + b;
    return true;
}

static inline bool bbm_mul_size(size_t a, size_t b, size_t *out)
{
    if (b != 0 && a > SIZE_MAX / b) return false;
    *out = a * b;
    return true;
}

static inline uint32_t bbm_avg_u32(uint32_t a, uint32_t b) { return (a & b) + ((a ^ b) >> 1); }
static inline uint32_t bbm_abs_u32(int32_t v) { return v < 0 ? 0u - (uint32_t)v : (uint32_t)v; }
```

- `(a + b) / 2` overflows for large values. `a & b` holds the bits both have, `a ^ b` the bits only one has, and only those need halving.
- `abs(INT32_MIN)` does not exist as an `int32_t`. An unsigned result does.

## 10.2 Counters that wrap

**Problem.** A 32-bit millisecond counter wraps after 49.7 days. `if (now > start + timeout)` then fails, once, in the field.

**Decision.** Never compare times. Compare *differences*. Unsigned subtraction is calculated modulo 2³², so the difference is right across the wrap.

<!-- code: bbm_num.h bbm_counter_delta bbm_time_after -->
```c
static inline uint32_t bbm_counter_delta(uint32_t now, uint32_t then, unsigned width)
{
    return (now - then) & bbm_mask32(width);
}

static inline bool bbm_time_after(uint32_t a, uint32_t b)
{
    return bbm_u32_to_i32(a - b) > 0;
}
```

```c
uint32_t start = 0xFFFFFFF0u, now = 0x00000010u; /* wrapped in between */
assert(bbm_counter_delta(now, start, 32) == 32);
assert(bbm_time_after(now, start));
assert(bbm_counter_delta(0x0005, 0xFFFB, 16) == 10); /* 16-bit timer */
assert(bbm_counter_delta(1, 14, 4) == 3);            /* 4-bit message counter */
```

**Watch out.** With `uint16_t` variables, `now - start` is calculated as `int` and can be negative. The mask in `bbm_counter_delta` handles that. Both functions need the real distance to be less than one period (or half a period for `bbm_time_after`).

## 10.3 Sensor number formats

| Format | −5 in 8 bits | Function |
|---|---|---|
| Two's complement | `1111 1011` | `bbm_sext32` |
| Sign and magnitude | `1000 0101` | `bbm_from_sign_magnitude` |
| Offset binary | `0111 1011` | `bbm_from_offset_binary` |

Offset binary is common in bipolar ADCs: 0 is the most negative voltage and half scale is 0 V. It differs from two's complement only in the top bit, so XOR converts one into the other.

<!-- code: bbm_num.h bbm_from_sign_magnitude bbm_from_offset_binary -->
```c
static inline int32_t bbm_from_sign_magnitude(uint32_t v, unsigned width)
{
    int32_t magnitude = (int32_t)(v & bbm_mask32(width - 1));
    return (v >> (width - 1)) & 1u ? -magnitude : magnitude;
}

static inline int32_t bbm_from_offset_binary(uint32_t v, unsigned width)
{
    return bbm_sext32(v ^ (UINT32_C(1) << (width - 1)), width);
}
```

Many sensors put a 12-bit value left-aligned into 16 bits. Load 16 bits, then take the field: `bbm_sext32(bbm_load_be16(p) >> 4, 12)`.

## 10.4 Fixed point

**Problem.** Fractions without a floating-point unit.

**Idea.** Store `value × 2ⁿ` in an integer. *Q15* has 15 fraction bits in 16 bits (range −1 to 0.99997). *Q16.16* has 16 integer and 16 fraction bits.

- Addition works as with integers, if both have the same n.
- Multiplication gives 2n fraction bits, so calculate in the double width and shift right by n.
- Division: shift the dividend left by n first.

**Decisions.** Round instead of cutting off: a plain shift always rounds down, and in a filter this small bias adds up. Saturate, because −1 × −1 = +1 does not fit in Q15.

**Algorithm for rounding.** Shift down, then add the last bit that was shifted out. Adding "half" before the shift gives the same result but can overflow.

<!-- code: bbm_num.h bbm_round_shift bbm_qmul bbm_q15_mul -->
```c
static inline int64_t bbm_round_shift(int64_t v, unsigned n)
{
    if (n == 0) return v;
    int64_t floor = v < 0 ? ~(~v >> n) : v >> n;
    return floor + (int64_t)(((uint64_t)v >> (n - 1)) & 1u);
}

static inline int32_t bbm_qmul(int32_t a, int32_t b, unsigned frac)
{
    return bbm_sat_i64_to_i32(bbm_round_shift((int64_t)a * b, frac));
}

static inline int16_t bbm_q15_mul(int16_t a, int16_t b)
{
    return (int16_t)bbm_clamp_i32((int32_t)bbm_round_shift((int32_t)a * b, 15), INT16_MIN, INT16_MAX);
}
```

```c
int32_t gain = bbm_f32_to_q(1.25f, 16);
assert(gain == 0x14000);
assert(bbm_qmul(INT32_C(3) << 16, gain, 16) == bbm_f32_to_q(3.75f, 16));
assert(bbm_q15_mul(INT16_MIN, INT16_MIN) == INT16_MAX);
```

## 10.5 Scaling with integers

ADC counts to millivolts: `raw * 3300 / 4095`. Multiply first, because dividing first loses the fraction. Use 64 bits in between so the product cannot overflow, and add half the divisor to round.

<!-- code: bbm_num.h bbm_scale_u32 -->
```c
static inline uint32_t bbm_scale_u32(uint32_t x, uint32_t num, uint32_t den)
{
    return (uint32_t)(((uint64_t)x * num + den / 2u) / den);
}
```

```c
assert(bbm_scale_u32(2048, 3300, 4095) == 1650);
```

On Cortex-M0 a 64-bit division takes hundreds of cycles. If the divisor is constant and this runs often, use a multiplication with a prepared factor: `(x * K) >> n` with `K = num * 2ⁿ / den`, and check the maximum error over the whole input range with a small loop on the PC.
