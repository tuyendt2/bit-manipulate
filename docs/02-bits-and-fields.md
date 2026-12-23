# 2. Bits, masks and fields

Header: [`bbm_bits.h`](../include/bbm/bbm_bits.h), registers: [`bbm_reg.h`](../include/bbm/bbm_reg.h)

## 2.1 Masks

**Problem.** Every field operation needs "n ones", often at a position.

**Decision.** Two forms. A function for a width known at run time, which must survive `width == 32`. A macro for constants, given as `hi, lo` because datasheets write fields as `[7:4]`.

**Algorithm.** `2^n - 1` is n ones: `1000 - 1 = 0111`. For `hi..lo`, take all ones with the low part cut off, AND all ones with the high part cut off. No shift count ever reaches 32.

```
UINT32_MAX << 4            1111 1111 1111 0000     (lo = 4)
UINT32_MAX >> (31 - 7)     0000 0000 1111 1111     (hi = 7)
AND                        0000 0000 1111 0000     bits 7..4
```

<!-- code: bbm_bits.h BBM_GENMASK32 bbm_mask32 -->
```c
#define BBM_GENMASK32(hi, lo) \
    ((UINT32_MAX << (lo)) & (UINT32_MAX >> (31 - (hi))))

static inline uint32_t bbm_mask32(unsigned width)
{
    BBM_ASSERT(width <= 32);
    return width >= 32 ? UINT32_MAX : (UINT32_C(1) << width) - 1u;
}
```

## 2.2 Single bits

| Operation | Expression | Why it works |
|---|---|---|
| set | `v \| (1 << n)` | OR with 1 gives 1, OR with 0 changes nothing |
| clear | `v & ~(1 << n)` | AND with 0 gives 0, AND with 1 changes nothing |
| toggle | `v ^ (1 << n)` | XOR with 1 inverts, XOR with 0 changes nothing |
| test | `(v >> n) & 1` | move it to position 0, remove the rest |
| write a bool | clear, then OR `on << n` | no branch |

<!-- code: bbm_bits.h bbm_bit_set32 bbm_bit_clear32 bbm_bit_toggle32 bbm_bit_test32 bbm_bit_write32 -->
```c
static inline uint32_t bbm_bit_set32(uint32_t v, unsigned n)    { return v | BBM_BIT32(n); }
static inline uint32_t bbm_bit_clear32(uint32_t v, unsigned n)  { return v & ~BBM_BIT32(n); }
static inline uint32_t bbm_bit_toggle32(uint32_t v, unsigned n) { return v ^ BBM_BIT32(n); }
static inline bool     bbm_bit_test32(uint32_t v, unsigned n)   { return ((v >> n) & 1u) != 0; }

static inline uint32_t bbm_bit_write32(uint32_t v, unsigned n, bool on)
{
    return (v & ~BBM_BIT32(n)) | ((uint32_t)on << n);
}
```

`bbm_merge32` generalises this: take the bits of `b` where the mask is 1, and of `a` elsewhere. `a ^ ((a ^ b) & mask)` reads as "a, changed where a and b differ and the mask allows it".

## 2.3 Fields: extract and insert

**Problem.** A register or protocol word holds several values. Read or replace one without touching the others.

**Algorithm.**

```
extract pos=5 width=7           insert
word    .... xxxx xxxv vvvv     1. clear the hole:   word & ~(mask << pos)
>> 5    shift the field down    2. move the value:   (val << pos) & (mask << pos)
& 0x7F  remove the neighbours   3. OR both
```

**Decision.** Insert masks the new value. If a caller passes 200 for a 7-bit field, the field is wrong but the neighbours are intact. Without the mask, one bad value silently changes another field, which is much harder to find.

<!-- code: bbm_bits.h bbm_field_get32 bbm_field_set32 -->
```c
static inline uint32_t bbm_field_get32(uint32_t word, unsigned pos, unsigned width)
{
    BBM_ASSERT(pos < 32 && width >= 1 && width <= 32 - pos);
    return (word >> pos) & bbm_mask32(width);
}

static inline uint32_t bbm_field_set32(uint32_t word, unsigned pos, unsigned width, uint32_t val)
{
    BBM_ASSERT(pos < 32 && width >= 1 && width <= 32 - pos);
    uint32_t mask = bbm_mask32(width) << pos;
    return (word & ~mask) | ((val << pos) & mask);
}
```

```c
uint32_t ctrl = 0;
ctrl = bbm_field_set32(ctrl, 0, 3, 5);   /* mode  [2:0] */
ctrl = bbm_field_set32(ctrl, 4, 8, 0xA7); /* speed [11:4] */
assert(ctrl == 0xA75);
assert(bbm_field_get32(ctrl, 4, 8) == 0xA7);
```

### Fields described by a mask

Vendor headers give you `#define ADC_CFG_RES_Msk 0x18`, sometimes without the position. The position is already in the mask, as its lowest set bit. Dividing by that bit shifts right by the position, and multiplying shifts left. With a constant mask the compiler turns both into shifts, so no division remains.

<!-- code: bbm_bits.h BBM_LOWBIT32 BBM_FIELD_GET BBM_FIELD_PREP -->
```c
#define BBM_LOWBIT32(mask)        ((uint32_t)(mask) & (~(uint32_t)(mask) + 1u))
#define BBM_FIELD_GET(mask, word) (((uint32_t)(word) & (uint32_t)(mask)) / BBM_LOWBIT32(mask))
#define BBM_FIELD_PREP(mask, val) (((uint32_t)(val) * BBM_LOWBIT32(mask)) & (uint32_t)(mask))
```

```c
#define CFG_RES  BBM_GENMASK32(4, 3)
#define CFG_CHAN BBM_GENMASK32(12, 8)
uint32_t cfg = BBM_FIELD_PREP(CFG_RES, 2) | BBM_FIELD_PREP(CFG_CHAN, 17);
assert(cfg == 0x1110);
assert(BBM_FIELD_GET(CFG_CHAN, cfg) == 17);
```

This is the recommended style for registers: one name per field, and position and width can never disagree.

## 2.4 Sign extension

**Problem.** A 12-bit ADC result `0xFFB` means −5. Copied into an `int32_t` it becomes 4091.

**Algorithm.** XOR flips the sign bit, and subtracting the same weight brings it back with a borrow through all higher bits:

```
width 12, sign = 0x800
0x005:  0x005 ^ 0x800 = 0x805,  - 0x800 =  5
0xFFB:  0xFFB ^ 0x800 = 0x7FB,  - 0x800 = -5
```

**Decision.** The popular alternative `(int32_t)(v << 20) >> 20` depends on how the compiler shifts negative numbers. The XOR form does not, and Clang still produces the single instruction `sbfx`. The final unsigned-to-signed step also avoids an implementation-defined cast.

<!-- code: bbm_bits.h bbm_u32_to_i32 bbm_sext32 -->
```c
static inline int32_t bbm_u32_to_i32(uint32_t v)
{
    return v <= (uint32_t)INT32_MAX ? (int32_t)v : -(int32_t)(UINT32_MAX - v) - 1;
}

static inline int32_t bbm_sext32(uint32_t v, unsigned width)
{
    BBM_ASSERT(width >= 1 && width <= 32);
    uint32_t sign = UINT32_C(1) << (width - 1);
    v &= bbm_mask32(width);
    return bbm_u32_to_i32((v ^ sign) - sign);
}
```

```c
assert(bbm_sext32(0xFFB, 12) == -5);
assert(bbm_sext32(0x005, 12) == 5);
```

Sign-magnitude and offset-binary sensors need a different conversion: see [chapter 10](10-numbers.md).

## 2.5 C bit-fields: when to use them

```c
struct header { uint8_t version : 3; uint8_t type : 4; uint8_t ack : 1; };
```

This looks ideal for protocols. The problem is that the C standard leaves the order of the fields, the padding and the crossing of storage units to the compiler. [`examples/bitfield_layout.c`](../examples/bitfield_layout.c) stores version 5, type 2, ack 0 and prints the byte:

```
little-endian CPU: bit-field 0x15, shift and mask 0x15      (x86-64)
big-endian CPU:    bit-field 0xA4, shift and mask 0x15      (PowerPC)
```

| Use | Bit-fields? |
|---|---|
| Flags in RAM that never leave the program | Yes. Readable and compact |
| Registers through the vendor's own header | Yes, the vendor fixed the compiler. But each assignment is a separate read-modify-write |
| Anything sent, stored in flash, or shared between two CPUs | No. Use shift and mask |
| Data shared with an interrupt | No. Writing one field rewrites its neighbours |

## 2.6 Memory-mapped registers

**Problem.** Change some bits of a hardware register. Two things differ from a variable: every read and write has effects, and an interrupt can come in between.

<!-- code: bbm_reg.h bbm_reg_modify bbm_reg_w1c bbm_reg_wait -->
```c
static inline void bbm_reg_modify(volatile uint32_t *reg, uint32_t mask, uint32_t value)
{
    *reg = (*reg & ~mask) | (value & mask);
}

static inline void bbm_reg_w1c(volatile uint32_t *reg, uint32_t flag) { *reg = flag; }

static inline bool bbm_reg_wait(const volatile uint32_t *reg, uint32_t mask,
                                uint32_t value, uint32_t max_polls)
{
    while (max_polls--)
        if ((*reg & mask) == value) return true;
    return false;
}
```

**Decisions.**

- *One write.* `REG &= ~MASK; REG |= value;` shows the hardware an in-between state with the field at 0. For a clock divider or a pin mode that can matter. `bbm_reg_modify` calculates first and writes once.
- *Write-1-to-clear flags are written, not ORed.* `STATUS |= FLAG_A` reads all pending flags and writes them back as 1, which clears flags you never handled.
- *Waiting has a limit.* A peripheral without a clock never sets its ready bit, and an endless loop hides that until the watchdog fires.

**Watch out: read-modify-write is not atomic.**

```
main loop                    interrupt
read  REG  (bit 3 = 0)
                             REG |= 1 << 3
write REG  (bit 3 = 0)       the change is lost
```

Solutions, best first: use the chip's set/clear registers (STM32 `BSRR`, or the SET/CLR/TOG register copies on some NXP and Microchip parts). Use bit-banding on Cortex-M3/M4 (`BBM_BITBAND_ADDR`). Otherwise save the interrupt state, disable interrupts for the three instructions, and restore the saved state.
