/* bbm_num.h - overflow, saturation, wrap-around counters, sensor number
 * formats, fixed point. */
#ifndef BBM_NUM_H
#define BBM_NUM_H

#include "bbm_bitbuf.h"

/* ---- saturating and checked arithmetic ----------------------------------- */

static inline int32_t bbm_clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Narrow types: calculate in a wider one, then clamp. */
static inline int16_t bbm_sat_add_i16(int16_t a, int16_t b)
{
    return (int16_t)bbm_clamp_i32((int32_t)a + b, INT16_MIN, INT16_MAX);
}

static inline int32_t bbm_sat_i64_to_i32(int64_t v)
{
    return v < INT32_MIN ? INT32_MIN : v > INT32_MAX ? INT32_MAX : (int32_t)v;
}

static inline int32_t bbm_sat_add_i32(int32_t a, int32_t b) { return bbm_sat_i64_to_i32((int64_t)a + b); }
static inline int32_t bbm_sat_sub_i32(int32_t a, int32_t b) { return bbm_sat_i64_to_i32((int64_t)a - b); }

/* Unsigned overflow wraps, so the sum is smaller than an operand. */
static inline uint32_t bbm_sat_add_u32(uint32_t a, uint32_t b)
{
    uint32_t s = a + b;
    return s < a ? UINT32_MAX : s;
}

static inline uint32_t bbm_sat_sub_u32(uint32_t a, uint32_t b) { return a > b ? a - b : 0; }

/* False if the result does not fit. Test before calculating a buffer size. */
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

/* (a + b) / 2 without needing a 33rd bit: common bits plus half the rest. */
static inline uint32_t bbm_avg_u32(uint32_t a, uint32_t b) { return (a & b) + ((a ^ b) >> 1); }

/* |v| as unsigned, correct for INT32_MIN too. */
static inline uint32_t bbm_abs_u32(int32_t v) { return v < 0 ? 0u - (uint32_t)v : (uint32_t)v; }

/* ---- counters that wrap --------------------------------------------------- */

/* Ticks from `then` to `now` on a counter of `width` bits (1..32). Right as
 * long as less than one full period passed. */
static inline uint32_t bbm_counter_delta(uint32_t now, uint32_t then, unsigned width)
{
    return (now - then) & bbm_mask32(width);
}

/* Is a after b? Right while they are less than 2^31 ticks apart. */
static inline bool bbm_time_after(uint32_t a, uint32_t b)
{
    return bbm_u32_to_i32(a - b) > 0;
}

/* ---- signed formats other than two's complement --------------------------- */

/* Top bit = sign, the rest = magnitude. */
static inline int32_t bbm_from_sign_magnitude(uint32_t v, unsigned width)
{
    int32_t magnitude = (int32_t)(v & bbm_mask32(width - 1));
    return (v >> (width - 1)) & 1u ? -magnitude : magnitude;
}

/* Offset binary: 0 = most negative, half scale = 0. */
static inline int32_t bbm_from_offset_binary(uint32_t v, unsigned width)
{
    return bbm_sext32(v ^ (UINT32_C(1) << (width - 1)), width);
}

/* ---- fixed point ------------------------------------------------------------ */

/* Divide by 2^n, rounding to nearest (halves go up). n 0..62. */
static inline int64_t bbm_round_shift(int64_t v, unsigned n)
{
    if (n == 0) return v;
    int64_t floor = v < 0 ? ~(~v >> n) : v >> n;
    return floor + (int64_t)(((uint64_t)v >> (n - 1)) & 1u);
}

/* Multiply two numbers with `frac` fraction bits: rounded and saturated.
 * frac = 16 for Q16.16, 31 for Q31. */
static inline int32_t bbm_qmul(int32_t a, int32_t b, unsigned frac)
{
    return bbm_sat_i64_to_i32(bbm_round_shift((int64_t)a * b, frac));
}

static inline int16_t bbm_q15_mul(int16_t a, int16_t b)
{
    return (int16_t)bbm_clamp_i32((int32_t)bbm_round_shift((int32_t)a * b, 15), INT16_MIN, INT16_MAX);
}

static inline float bbm_q_to_f32(int32_t q, unsigned frac)
{
    return (float)q / (float)(UINT64_C(1) << frac);
}

/* Saturates; NaN gives INT32_MIN. */
static inline int32_t bbm_f32_to_q(float f, unsigned frac)
{
    float x = f * (float)(UINT64_C(1) << frac);
    if (x >= 2147483648.0f) return INT32_MAX;
    if (!(x > -2147483648.0f)) return INT32_MIN;
    return bbm_sat_i64_to_i32(bbm_round_f32(x));
}

/* x * num / den, rounded, without overflow in between. den != 0 and the
 * result must fit. */
static inline uint32_t bbm_scale_u32(uint32_t x, uint32_t num, uint32_t den)
{
    return (uint32_t)(((uint64_t)x * num + den / 2u) / den);
}

#endif /* BBM_NUM_H */
