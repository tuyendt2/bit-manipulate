/* bbm_reg.h - memory-mapped registers.
 *
 * All functions here read, change and write in separate steps. If an interrupt
 * changes the same register in between, its change is lost. Disable the
 * interrupt around them, or use the chip's atomic set/clear registers.
 */
#ifndef BBM_REG_H
#define BBM_REG_H

#include "bbm_endian.h"

static inline void bbm_reg_set(volatile uint32_t *reg, uint32_t mask)   { *reg = *reg | mask; }
static inline void bbm_reg_clear(volatile uint32_t *reg, uint32_t mask) { *reg = *reg & ~mask; }

/* Replace the bits in mask by those of value, in one read and one write.
 * Clearing first and setting later would show the hardware a wrong value. */
static inline void bbm_reg_modify(volatile uint32_t *reg, uint32_t mask, uint32_t value)
{
    *reg = (*reg & ~mask) | (value & mask);
}

/* Write-1-to-clear flags: write only the flag. Using reg |= flag here would
 * write back, and so clear, every other flag that is set. */
static inline void bbm_reg_w1c(volatile uint32_t *reg, uint32_t flag) { *reg = flag; }

/* Wait until (reg & mask) == value. False after max_polls reads. */
static inline bool bbm_reg_wait(const volatile uint32_t *reg, uint32_t mask,
                                uint32_t value, uint32_t max_polls)
{
    while (max_polls--)
        if ((*reg & mask) == value) return true;
    return false;
}

/* Feed bytes to a 32-bit data register, first byte in the low 8 bits. The last
 * word is filled with zeros. */
static inline void bbm_reg_write_fifo(volatile uint32_t *fifo, const uint8_t *data, size_t len)
{
    for (; len >= 4; data += 4, len -= 4) *fifo = bbm_load_le32(data);
    if (len > 0) {
        uint8_t last[4] = { 0, 0, 0, 0 };
        memcpy(last, data, len);
        *fifo = bbm_load_le32(last);
    }
}

/* Cortex-M3/M4 bit-banding: the alias word for one bit of the first MB of SRAM
 * (0x20000000) or peripherals (0x40000000). Writing it is atomic. Not present
 * on Cortex-M0/M0+/M7/M23/M33, and optional on M3/M4: check your chip. */
#define BBM_BITBAND_ADDR(addr, bit)                         \
    (((uint32_t)(addr) & UINT32_C(0xF0000000)) +            \
     UINT32_C(0x02000000) +                                 \
     (((uint32_t)(addr) & UINT32_C(0x000FFFFF)) << 5) +     \
     ((uint32_t)(bit) << 2))

#endif /* BBM_REG_H */
