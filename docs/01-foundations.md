# 1. Foundations

Most bit-manipulation bugs do not come from the algorithm. They come from five C rules. This chapter lists the rules, then the design decisions that follow from them and that all code in this library uses.

## 1.1 Three ways to say "order"

People mix these up, and then the endianness discussion goes wrong.

| Term | Question it answers | Who decides |
|---|---|---|
| **Byte order** (endianness) | Which byte of a multi-byte value is stored or sent first? | CPU for memory, protocol for the wire |
| **Bit order** on the wire | Which bit of a byte is sent first? | Protocol. The UART, SPI or CAN hardware handles it |
| **Bit numbering** | Is "bit 0" the least or the most significant bit? | The author of the document |

Shifts work on *values*, not on memory. `x >> 8` drops the low 8 bits on every CPU. Endianness appears only when you look at a value as separate bytes: through a pointer cast, `memcpy`, a union, DMA or a wire.

This library always numbers bit 0 = least significant bit (LSB). Some datasheets (PowerPC, many RFCs) number bit 0 = most significant bit. Convert with `lsb_number = width - 1 - msb_number` before you write any code.

## 1.2 The five C rules

**Rule 1: small types become `int` before any calculation.** `uint8_t` and `uint16_t` are promoted to (usually signed) `int`.

| Code | Problem | Correct |
|---|---|---|
| `b[0] << 24` | if `b[0] >= 0x80`, this overflows a signed `int`: undefined behaviour | `(uint32_t)b[0] << 24` |
| `b[0] << 8` | overflows when `int` has 16 bits (AVR, MSP430) | `(uint32_t)b[0] << 8` |
| `~flags == 0xF0` with `uint8_t flags = 0x0F` | `~flags` is `0xFFFFFFF0`: never equal | `(uint8_t)~flags == 0xF0` |
| `u16a * u16b` | 65535 × 65535 overflows a signed 32-bit `int` | `(uint32_t)u16a * u16b` |
| `1 << 31` | overflows signed `int` | `UINT32_C(1) << 31` |

```c
uint8_t flags = 0x0F;
assert(~flags != 0xF0);           /* surprising, but true */
assert((uint8_t)~flags == 0xF0);
```

GCC warns about the first line with `-Wextra`. Build with `-Wall -Wextra -Wconversion -Wsign-conversion`; this library compiles cleanly with them.

These mistakes really happen. The first version of this library's own tests contained `3 << 16`. It passed on x86, ARM, MIPS and PowerPC, and failed on AVR.

**Rule 2: a shift count must be smaller than the width of the (promoted) type.** `x << 32` on a `uint32_t` is undefined. x86 uses only the low 5 bits of the count and gives `x`, ARM gives `0`, and the optimiser may assume it never happens. The usual victim is a mask formula: `(1u << width) - 1` breaks for `width == 32`.

**Rule 3: do not shift signed values.** Left shift of a negative value is undefined. Right shift of a negative value is implementation-defined. Do everything in unsigned and convert at the end.

**Rule 4: do not cast `uint8_t *` to `uint32_t *`.** It breaks two rules at once. *Alignment*: Cortex-M0 faults on an unaligned access, and so do Cortex-M3/M4 for `LDRD`/`LDM`, which the compiler may choose. *Strict aliasing*: the compiler may assume the two pointers never refer to the same memory, and reorder accesses. Use shifts or `memcpy`. Both compile to a single load where the CPU allows it.

**Rule 5: `volatile` means "really access memory", nothing more.** It does not make `reg |= x` atomic, and it does not order normal memory accesses around it.

## 1.3 Design decisions of the library

| Decision | Alternative | Why |
|---|---|---|
| `static inline` functions in headers | macros, or a compiled library | Types are checked and arguments are evaluated once. After inlining, constants turn into single instructions. You can copy one header into a project |
| Macros only for constant expressions (`BBM_GENMASK32`, `BBM_FIELD_GET`) | macros everywhere | They are needed for `case` labels, static initialisers and `#define`d register fields |
| Work in `uint32_t` (or `uint64_t`), never in `int` or `unsigned` | natural `int` | Removes rules 1–3 as a source of bugs, on 8-bit CPUs too |
| Byte-wise load and store, no `#if BIG_ENDIAN` | swap macros that depend on the host | One code path, so testing on a PC also tests the target |
| `BBM_ASSERT(pos < 32)` for programming errors | returning error codes | A wrong constant bit position is a bug to find in development. It costs nothing in release |
| Return values for data errors (buffer full, bad frame) | assert | Data from a bus can always be wrong. That is a normal case, not a bug |
| Loops are simple first, fast second | tables and tricks everywhere | Where speed matters, the docs show both and the tests prove them equal |

Turn assertions on while developing:

```c
/* before including any bbm header, or with -DBBM_ASSERT=assert -include assert.h */
#include <assert.h>
#define BBM_ASSERT assert
```

## 1.4 What the compiler makes of it

"Portable code is slow" is mostly not true for bit manipulation, because compilers recognise the standard patterns. This is the output of Clang for the functions of this library, `-O2`, without the final `bx lr`:

| Function | Cortex-M4 | Cortex-M0 |
|---|---|---|
| `bbm_rotl32(v, 5)` | `ror.w` | `movs`, `rors` |
| `bbm_bswap32` | `rev` | `rev` |
| `bbm_load_be32` | `ldr`, `rev` | 4 × `ldrb` and shifts (no unaligned access) |
| `bbm_load_le32` | `ldr` | 4 × `ldrb` and shifts |
| `bbm_field_get32(v, 5, 7)` | `ubfx` | `lsls`, `lsrs` |
| `bbm_field_set32(v, 5, 7, x)` | `bfi` | 6 instructions |
| `bbm_sext32(v, 12)` | `sbfx` | `lsls`, `asrs` |
| `bbm_reverse32` | `rbit` | `rev` plus mask steps |
| `bbm_u32_to_i32`, `bbm_f32_to_bits` | nothing | nothing |

GCC 13 for x86-64 also reduces the rotate and byte-swap functions to one `rol` or `bswap`. Older or other compilers may not. If a function is in a hot path, look at the disassembly (`objdump -d`) before you replace it with an intrinsic.
