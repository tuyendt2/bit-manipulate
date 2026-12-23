/* Minimal test support. Include before the bbm headers. */
#ifndef CHECK_H
#define CHECK_H

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define BBM_ASSERT assert

static unsigned long check_count, check_failed;

#define CHECK(cond)                                                         \
    do {                                                                    \
        check_count++;                                                      \
        if (!(cond) && check_failed++ < 10)                                 \
            printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #cond);       \
    } while (0)

static inline int check_report(const char *name)
{
    printf("%-14s %9lu checks, %lu failed\n", name, check_count, check_failed);
    return check_failed != 0;
}

/* Deterministic pseudo-random numbers (xorshift64). */
static uint64_t rng_state = UINT64_C(0x9E3779B97F4A7C15);
static inline uint64_t rng64(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return rng_state;
}
static inline uint32_t rng32(void) { return (uint32_t)(rng64() >> 16); }
static inline unsigned rng_below(unsigned n) { return (unsigned)(rng32() % n); }
static inline void rng_fill(uint8_t *p, size_t n) { while (n--) *p++ = (uint8_t)rng32(); }

#endif
