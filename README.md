# bbm: bits, bytes and memory for embedded C

A tutorial and a ready-to-use C library for the bit and byte work that every embedded project needs: masks, shifts, rotates, fields, Intel/Motorola byte order, CAN signals, CRC, framing, encoding, serialization, fixed point and memory.

- **Library**: headers only, C99 (also compiles as C++11), no `malloc`, no dependencies except the standard headers.
- **Tutorial**: for each technique the problem, the design decision, the algorithm, the code and the traps.

## Use it

Copy `include/bbm/` into your project, or only the headers you need (each one includes what it depends on).

```c
#include "bbm.h"

uint32_t rpm  = bbm_load_be16(rx + 2);              /* Motorola bytes to a number */
uint32_t mode = bbm_field_get32(reg, 4, 3);         /* bits 6..4                  */
int32_t  temp = bbm_sext32(bbm_load_le16(rx), 12);  /* 12-bit signed value        */
uint32_t crc  = bbm_crc(&BBM_CRC16_MODBUS, tx, 6);
```

Commands: `make -j` runs the tests, `make -j san` runs them with sanitizers, `make -j cxx` as C++, `make -j examples` runs the examples. After changing code, `make docs` updates the code shown in the tutorial, and `make docs-check` verifies it.

## Tutorial

| Chapter | Read it for |
|---|---|
| [1. Foundations](docs/01-foundations.md) | the five C rules behind most bit bugs, and the design of the library |
| [2. Bits, masks, fields](docs/02-bits-and-fields.md) | extract, insert, sign extension, bit-fields, registers |
| [3. Shift, rotate, count](docs/03-shift-rotate-count.md) | rotate, popcount, leading zeros, mirror, gather/scatter |
| [4. Endianness](docs/04-endianness.md) | Intel/Motorola, byte swap, float, Modbus word order |
| [5. Bit buffers and CAN](docs/05-bit-buffers-and-can.md) | fields across bytes, DBC signals, bit streams |
| [6. CRC and checksums](docs/06-crc-checksum.md) | parameters, tables, 16 presets, finding an unknown CRC |
| [7. Framing](docs/07-framing.md) | COBS, SLIP, bit stuffing |
| [8. Encoding](docs/08-encoding.md) | BCD, Gray, Base64, Manchester, NRZI, Hamming, run-length, encoder, debounce |
| [9. Serialization](docs/09-serialization.md) | pack/unpack, TLV, varint, Protocol Buffers, CBOR, versioning |
| [10. Numbers](docs/10-numbers.md) | saturation, timer wrap, sensor formats, fixed point |
| [11. Memory](docs/11-memory.md) | alignment, copy, bitmap, ring buffer, transpose |
| [12. Practice](docs/12-practice.md) | testing, "the value is wrong" table, pitfalls |

Short on time? Read chapters 1, 4 and 5, then use the list below.

## The list: I need to ...

### Bits and fields

| Task | Function | Ch. |
|---|---|---|
| set, clear, toggle, test, write one bit | `bbm_bit_set32` `_clear32` `_toggle32` `_test32` `_write32` | 2 |
| make a mask | `BBM_BIT32` `BBM_GENMASK32(hi, lo)` `bbm_mask32(width)` | 2 |
| read or write a field | `bbm_field_get32` `bbm_field_set32` | 2 |
| the same with a vendor mask | `BBM_FIELD_GET` `BBM_FIELD_PREP` | 2 |
| take some bits from another word | `bbm_merge32` | 2 |
| sign-extend a 12-bit (any width) value | `bbm_sext32` `bbm_sext64` | 2 |
| change a hardware register, clear flags, wait | `bbm_reg_modify` `bbm_reg_w1c` `bbm_reg_wait` | 2 |
| write bytes to a 32-bit FIFO register | `bbm_reg_write_fifo` | 11 |
| Cortex-M3/M4 bit-band address | `BBM_BITBAND_ADDR` | 2 |

### Shift, rotate, count, permute

| Task | Function | Ch. |
|---|---|---|
| shift by any count, arithmetic shift | `bbm_shl32` `bbm_shr32` `bbm_asr32` | 3 |
| rotate 32 bits, or any width | `bbm_rotl32` `bbm_rotr32` `bbm_rotl` `bbm_rotr` | 3 |
| count ones, parity | `bbm_popcount32` `bbm_parity32` | 3 |
| highest or lowest set bit, log2 | `bbm_clz32` `bbm_ctz32` `bbm_log2_32` | 3 |
| loop over set bits | `bbm_ctz32` + `bbm_clear_lowest32` | 3 |
| power of two: test, round up | `bbm_is_pow2_32` `bbm_ceil_pow2_32` | 3 |
| mirror bits (LSB first ↔ MSB first) | `bbm_reverse8` `bbm_reverse32` `bbm_reverse_bits` | 3 |
| swap nibbles or fields | `bbm_swap_fields32` | 3 |
| collect or spread scattered bits | `bbm_gather32` `bbm_scatter32` | 3 |

### Byte order

| Task | Function | Ch. |
|---|---|---|
| bytes ↔ number, big-endian / Motorola | `bbm_load_be16/24/32/64` `bbm_store_be16/24/32/64` | 4 |
| bytes ↔ number, little-endian / Intel | `bbm_load_le16/24/32/64` `bbm_store_le16/24/32/64` | 4 |
| swap a value | `bbm_bswap16/32/64` | 4 |
| `ntohl`, `ntohs` | `bbm_be32_to_cpu` `bbm_be16_to_cpu` | 4 |
| float ↔ bits | `bbm_f32_to_bits` `bbm_f32_from_bits` | 4 |
| Modbus ABCD, CDAB, BADC, DCBA | `bbm_load32_order` `bbm_store32_order` | 4 |
| swap an array, reverse a buffer | `bbm_swap_elements` `bbm_reverse_bytes` | 4 |

### Bit-packed data and CAN

| Task | Function | Ch. |
|---|---|---|
| field at any bit position in a buffer | `bbm_get_lsb0` `bbm_put_lsb0` `bbm_get_msb0` `bbm_put_msb0` | 5 |
| CAN signal from a DBC file: raw | `bbm_signal_get_raw` `bbm_signal_put_raw` `bbm_signal_fits` | 5 |
| CAN signal: physical value | `bbm_signal_decode` `bbm_signal_encode` | 5 |
| Motorola start bit given as LSB | `bbm_motorola_start_from_lsb` | 5 |
| many signals in one 8-byte frame, fast | `bbm_can8_get_intel` `bbm_can8_get_motorola` | 5 |
| CAN FD length code | `bbm_canfd_dlc_to_len` `bbm_canfd_len_to_dlc` | 5 |
| write or read bit after bit | `bbm_bitwr_put` `bbm_bitrd_get` | 5 |
| copy or shift a buffer by bits | `bbm_bitcpy_msb0` `bbm_buf_shl` `bbm_buf_shr` | 5 |

### CRC and checksums

| Task | Function | Ch. |
|---|---|---|
| any CRC up to 32 bits, 16 presets | `bbm_crc` with `BBM_CRC16_MODBUS`, `BBM_CRC32`, ... | 6 |
| CRC in pieces | `bbm_crc_start` `bbm_crc_update` `bbm_crc_finish` | 6 |
| faster CRC | `bbm_crc_make_table` `bbm_crc_update_table` `bbm_crc32_nibble` `bbm_crc16_1021` | 6 |
| sum, XOR, LIN, IPv4, Fletcher, Adler | `bbm_sum8` `bbm_sum8_negated` `bbm_xor8` `bbm_lin_checksum` `bbm_inet_checksum` `bbm_fletcher16` `bbm_adler32` | 6 |

### Framing, encoding, decoding

| Task | Function | Ch. |
|---|---|---|
| message boundaries on a UART | `bbm_cobs_encode` `bbm_cobs_decode` | 7 |
| SLIP | `bbm_slip_encode` `bbm_slip_rx_push` | 7 |
| bit stuffing for HDLC, USB, CAN | `bbm_stuff_bits` `bbm_unstuff_bits` | 7 |
| BCD (RTC, displays) | `bbm_bcd_to_bin` `bbm_bin_to_bcd` `bbm_bin16_to_bcd` `bbm_bcd_valid` | 8 |
| Gray code | `bbm_gray_encode` `bbm_gray_decode` | 8 |
| hex, Base64, Intel HEX | `bbm_hex_encode` `bbm_hex_decode` `bbm_base64_encode` `bbm_base64_decode` `bbm_ihex_parse` | 8 |
| Manchester, NRZI, 4B5B | `bbm_manchester_*` `bbm_nrzi_*` `bbm_4b5b_*` | 8 |
| correct errors | `bbm_hamming84_encode` `bbm_hamming84_decode` `bbm_majority3` | 8 |
| whitening (LFSR, PN9) | `bbm_pn9_whiten` | 8 |
| run-length encoding | `bbm_packbits_encode` `bbm_packbits_decode` | 8 |
| quadrature encoder, debouncing, infrared | `bbm_quadrature_step` `bbm_debounce` `bbm_pulse_distance_decode` | 8 |

### Serialization

| Task | Function | Ch. |
|---|---|---|
| pack a message with bounds checks | `bbm_wr_init` `bbm_wr_u8` `bbm_wr_be16` ... `bbm_wr_bytes` `bbm_wr_reserve` | 9 |
| unpack a message | `bbm_rd_init` `bbm_rd_u8` `bbm_rd_be16` ... `bbm_rd_bytes` `bbm_rd_take` | 9 |
| TLV | `bbm_wr_tlv` `bbm_rd_tlv` | 9 |
| varint, zigzag | `bbm_wr_varint` `bbm_rd_varint` `bbm_zigzag_encode` `bbm_zigzag_decode` | 9 |
| Protocol Buffers | `bbm_pb_wr_uint` `_sint` `_float` `_bytes` `bbm_pb_next` | 9 |
| CBOR | `bbm_cbor_wr_int` `_text` `_map` ... `bbm_cbor_next` | 9 |

### Numbers

| Task | Function | Ch. |
|---|---|---|
| add or subtract with a limit | `bbm_sat_add_i16` `bbm_sat_add_i32` `bbm_sat_sub_i32` `bbm_sat_add_u32` `bbm_sat_sub_u32` `bbm_clamp_i32` | 10 |
| size calculation without overflow | `bbm_add_size` `bbm_mul_size` | 10 |
| average, absolute value | `bbm_avg_u32` `bbm_abs_u32` | 10 |
| timers and counters that wrap | `bbm_counter_delta` `bbm_time_after` | 10 |
| sign-magnitude, offset binary | `bbm_from_sign_magnitude` `bbm_from_offset_binary` | 10 |
| fixed point | `bbm_qmul` `bbm_q15_mul` `bbm_f32_to_q` `bbm_q_to_f32` `bbm_round_shift` | 10 |
| scale ADC values | `bbm_scale_u32` | 10 |

### Memory

| Task | Function | Ch. |
|---|---|---|
| align an address | `bbm_align_up` `bbm_align_down` `bbm_is_aligned` | 11 |
| move, fill, swap memory | `bbm_memmove` `bbm_fill32` `bbm_memswap` | 11 |
| compare or erase secrets | `bbm_equal_ct` `bbm_secure_zero` | 11 |
| bitmap allocator | `bbm_bitmap_set` `_clear` `_test` `_find_zero` `_find_run` | 11 |
| ring buffer, interrupt ↔ main loop | `bbm_ring_put` `bbm_ring_get` `bbm_ring_used` | 11 |
| 8×8 bit matrix | `bbm_transpose8` | 11 |
| struct from member, compile-time check | `BBM_CONTAINER_OF` `BBM_STATIC_ASSERT` | 11 |

## Examples

| File | Shows |
|---|---|
| [`can_frame.c`](examples/can_frame.c) | Intel and Motorola signals, message counter, CRC-8 |
| [`modbus_rtu.c`](examples/modbus_rtu.c) | request, response, float in CDAB order |
| [`uart_link.c`](examples/uart_link.c) | pack, CRC, COBS, ring buffer, recovery after errors |
| [`serialize_compare.c`](examples/serialize_compare.c) | one record in six formats |
| [`bitfield_layout.c`](examples/bitfield_layout.c) | why bit-fields are not a protocol format |

## What was tested

The test programs compare every function with a slow reference version, published test vectors or all possible inputs: about 13 million checks per run.

| Where | How | Result |
|---|---|---|
| x86-64, GCC 13, C99 and C++11 | native | pass |
| x86-64 with AddressSanitizer and UBSan | native | pass |
| MIPS and PowerPC, 32-bit **big-endian** | Clang, QEMU user mode | pass |
| ARMv7 | Clang, QEMU user mode | pass |
| AVR ATmega1284P, 8-bit CPU with **16-bit `int`** | GCC 7, simavr, fewer random rounds | pass |
| CAN signals | 12,000 comparisons with `cantools` 46.0.0 | no difference |
| CRC | 104 CRC types compared with `crccheck` 1.3.1 | no difference |

`make` runs the first two rows. The others used tools that are not part of this repository.

Not tested: real hardware, timing, compilers other than GCC and Clang, and the register functions on a real peripheral. The ring buffer was tested in one thread only, so its use between an interrupt and the main loop rests on the design described in chapter 11.
