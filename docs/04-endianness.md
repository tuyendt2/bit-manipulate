# 4. Endianness: Intel and Motorola byte order

Header: [`bbm_endian.h`](../include/bbm/bbm_endian.h)

## 4.1 The idea

The value `0x11223344` in four bytes of memory or on a wire:

| | +0 | +1 | +2 | +3 | Also called |
|---|---|---|---|---|---|
| big-endian | 11 | 22 | 33 | 44 | Motorola, network order, MSB first |
| little-endian | 44 | 33 | 22 | 11 | Intel, LSB first |

Common cases: ARM Cortex-M, x86, AVR and RISC-V run little-endian. Many PowerPC and older Motorola/NXP automotive parts are big-endian. On the wire, TCP/IP and Modbus registers are big-endian. CANopen, USB, Bluetooth LE and the FAT file system are little-endian.

## 4.2 The main decision: load and store, not "swap if needed"

**Problem.** Read a 32-bit big-endian value from a receive buffer.

The common approach asks two questions: what order is the wire, and what order is my CPU?

```c
uint32_t v = *(uint32_t *)&buf[3];   /* unaligned, breaks aliasing */
#if CPU_IS_LITTLE_ENDIAN             /* the wrong branch is never tested */
v = swap32(v);
#endif
```

The better approach asks only the first question. State which byte has which weight, and let the compiler work out the rest:

<!-- code: bbm_endian.h bbm_load_be32 bbm_load_le32 -->
```c
static inline uint32_t bbm_load_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static inline uint32_t bbm_load_le32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
```

`p[0] << 24` means "the first byte is worth 2²⁴". That is a statement about the protocol, and it is true on every CPU. There is no host test, no alignment problem and no aliasing problem. On a Cortex-M4, Clang compiles `bbm_load_be32` to `ldr` + `rev`, the same as hand-written code.

Storing is the mirror image:

<!-- code: bbm_endian.h bbm_store_be32 bbm_store_le32 -->
```c
static inline void bbm_store_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static inline void bbm_store_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
```

There are 16-, 24-, 32- and 64-bit versions. The 24-bit version is for ADCs and audio; for signed samples add `bbm_sext32(v, 24)`.

```c
const uint8_t rx[] = { 0x01, 0xFF, 0xFF, 0xFE, 0x10 };
assert(bbm_load_be16(rx) == 0x01FF);
assert(bbm_load_le16(rx) == 0xFF01);
assert(bbm_sext32(bbm_load_be24(rx + 1), 24) == -2);
```

## 4.3 Byte swap

You need a real swap when the value is already in a variable, for example from a DMA buffer or a register with the wrong order.

**Algorithm.** Move each byte to its mirrored place. The middle bytes need a mask because their neighbours come along with the shift.

<!-- code: bbm_endian.h bbm_bswap16 bbm_bswap32 bbm_bswap64 -->
```c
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
```

`htonl`-style conversion, without asking for the CPU type: write the variable's memory into bytes, then load them in the wanted order. The result is a swap on little-endian CPUs and nothing on big-endian ones.

<!-- code: bbm_endian.h bbm_be32_to_cpu -->
```c
static inline uint32_t bbm_be32_to_cpu(uint32_t raw)
{
    uint8_t b[4];
    memcpy(b, &raw, sizeof b);
    return bbm_load_be32(b);
}
```

**Watch out: swapping twice.** A swap says nothing about the order the value has now. If one layer already converted, the second one breaks it again. Convert at one place only, where bytes become variables, and keep native values everywhere else.

## 4.4 Float

IEEE 754 floats follow the same byte order as integers of the same size on nearly all current CPUs. Move the bits into a `uint32_t` and treat them as an integer.

**Decision.** `memcpy` is the only form that is valid in both C and C++. A pointer cast breaks aliasing, and a union is not allowed in C++. The `memcpy` compiles to nothing or to one register move.

<!-- code: bbm_endian.h bbm_f32_to_bits bbm_f32_from_bits -->
```c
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
```

```c
const uint8_t be[4] = { 0x41, 0xC8, 0x00, 0x00 };
assert(bbm_f32_from_bits(bbm_load_be32(be)) == 25.0f);
```

## 4.5 Modbus and the four orders of a 32-bit value

**Problem.** Modbus defines the byte order inside a 16-bit register (big-endian), but not the order of the two registers of a 32-bit value. Vendors use all four combinations. With A as the most significant byte:

| Name | Bytes on the wire | |
|---|---|---|
| ABCD | A B C D | big-endian |
| CDAB | C D A B | "word swap", very common |
| BADC | B A D C | "byte swap" |
| DCBA | D C B A | little-endian |

**Algorithm.** Each order is an XOR on the byte index. Swapping bytes inside a register changes index bit 0, and swapping the registers changes index bit 1. So the order is a number from 0 to 3, and one function covers all four:

```
index of A,B,C,D   ABCD: 0 1 2 3   ^1 -> 1 0 3 2   ^2 -> 2 3 0 1   ^3 -> 3 2 1 0
```

<!-- code: bbm_endian.h bbm_order32_t bbm_load32_order -->
```c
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
```

**In practice.** When a manual does not say which order it uses, read a value you know, such as a voltage of about 230 V. Decode it all four ways. Only one result makes sense:

```c
const uint8_t regs[4] = { 0x80, 0x00, 0x43, 0x66 };
assert(bbm_f32_from_bits(bbm_load32_order(regs, BBM_ORDER_CDAB)) == 230.5f);
```

A full Modbus example is in [`examples/modbus_rtu.c`](../examples/modbus_rtu.c).

## 4.6 Whole buffers

`bbm_swap_elements(buf, 2, count)` swaps every 16-bit sample in place. `bbm_reverse_bytes` reverses a buffer, for example a 128-bit UUID or a crypto key that another library expects in the opposite order.

<!-- code: bbm_endian.h bbm_reverse_bytes bbm_swap_elements -->
```c
static inline void bbm_reverse_bytes(uint8_t *buf, size_t len)
{
    for (size_t i = 0, j = len; i + 1 < j; i++) {
        j--;
        uint8_t t = buf[i];
        buf[i] = buf[j];
        buf[j] = t;
    }
}

static inline void bbm_swap_elements(uint8_t *buf, size_t elem_size, size_t count)
{
    for (size_t i = 0; i < count; i++) bbm_reverse_bytes(buf + i * elem_size, elem_size);
}
```

**Watch out.** You can swap an array of equal elements like this, but not a struct. Each member needs its own swap, and that is a job for [serialization](09-serialization.md).
