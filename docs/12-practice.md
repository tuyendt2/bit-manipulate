# 12. Testing, debugging, pitfalls

## 12.1 How to test bit code

These are the methods the tests in this repository use. They need no hardware.

| Method | Finds | Example here |
|---|---|---|
| Slow reference | wrong masks and shifts | `bbm_get_msb0` against one bit at a time |
| All values | everything, if there are up to 2¹⁶ or so inputs | BCD, Gray, Manchester decoder |
| Known vectors | "consistent but wrong": encoder and decoder with the same mistake | CRC check values, RFC examples |
| Round trip with random data | missing cases | COBS, Base64, PackBits |
| Neighbours unchanged | insertion that damages other fields | `bbm_put_lsb0`, `bbm_field_set32` |
| Buffer one byte too small | missing bounds checks | all encoders |
| Random input | parsers that trust the wire | CBOR, Protocol Buffers, COBS |
| Sanitizers | undefined behaviour, out-of-bounds access | `make san` |

A round trip alone is not enough. If both directions swap the bytes by mistake, the round trip still passes. Always add one vector from the specification or a recorded frame.

**Test on the other byte order without hardware.** Cross-compile for `powerpc` or `mips` and run the test program with QEMU user mode:

```
powerpc-linux-gnu-gcc -static -std=c99 -Iinclude/bbm tests/test_endian.c -o t && qemu-ppc ./t
```

## 12.2 The value is wrong: where to look

Send or read a value where every byte is different, such as `0x12345678`. The result often names the problem:

| You get | Cause |
|---|---|
| `0x78563412` | byte order |
| `0x56781234` | word order (Modbus CDAB) |
| `0x34127856` | bytes swapped inside each word |
| `0x1E6A2C48` | bit order: all 32 bits mirrored |
| `0x2468ACF0`, `0x091A2B3C` | shifted by one bit: SPI clock phase, or a start bit |
| `0x00005678` | cut to 16 bits: a cast or `int` with 16 bits |
| `0xFFFFFFF8` for 8 | an unsigned 4-bit field sign-extended by mistake |
| 4091 for −5 | missing sign extension of a 12-bit value |
| right for small values, wrong from 128 or 32768 on | signed/unsigned mix-up |
| right on the PC, wrong on the target | undefined behaviour, `int` size, alignment, byte order |
| CAN: small values right, large values wrong | Intel/Motorola mixed up, or the start bit is the LSB instead of the MSB |

## 12.3 Pitfalls

| Pitfall | Chapter |
|---|---|
| `b[0] << 24` without a cast | [1](01-foundations.md) |
| `(1u << width) - 1` with width 32 | [1](01-foundations.md), [2](02-bits-and-fields.md) |
| `*(uint32_t *)&buf[1]` | [1](01-foundations.md), [4](04-endianness.md) |
| `STATUS \|= FLAG` on write-1-to-clear registers | [2](02-bits-and-fields.md) |
| Read-modify-write of data shared with an interrupt | [2](02-bits-and-fields.md), [11](11-memory.md) |
| Bit-fields for protocol data | [2](02-bits-and-fields.md) |
| `__builtin_clz(0)` | [3](03-shift-rotate-count.md) |
| Byte swap in two layers | [4](04-endianness.md) |
| Motorola start bit taken as LSB | [5](05-bit-buffers-and-can.md) |
| "CRC-16" without the other parameters | [6](06-crc-checksum.md) |
| Length from the wire used before it is checked | [7](07-framing.md), [9](09-serialization.md) |
| `memcpy` of a struct as message format | [9](09-serialization.md) |
| `if (now > start + timeout)` | [10](10-numbers.md) |
| `volatile` taken as "atomic" or "ordered" | [1](01-foundations.md), [11](11-memory.md) |

## 12.4 Not in this library, on purpose

| Topic | Use instead |
|---|---|
| Encryption, MACs, hashes | mbedTLS, TinyCrypt, the chip's crypto unit |
| Reed-Solomon, BCH, Viterbi, LDPC | an established library or the hardware unit |
| LZ-type compression | heatshrink, LZ4 |
| Complete Protocol Buffers, ASN.1, JSON | nanopb, asn1c, jsmn or cJSON |
| 8b/10b, CAN bit timing, USB signalling | the controller hardware |
| Multi-producer queues | your RTOS |
