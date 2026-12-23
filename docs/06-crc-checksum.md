# 6. CRC and checksums

Header: [`bbm_crc.h`](../include/bbm/bbm_crc.h)

## 6.1 Which one?

| Method | Size | Finds | Used by |
|---|---|---|---|
| XOR | 8 bit | any single-bit error; misses two equal flips in the same column | NMEA 0183 |
| Sum, negated sum | 8 bit | single-bit errors; misses swapped bytes | Intel HEX, Modbus ASCII |
| LIN checksum | 8 bit | like the sum, with the carry added back | LIN |
| Internet checksum | 16 bit | misses swapped 16-bit words | IPv4, UDP, TCP |
| Fletcher, Adler | 16/32 bit | also finds swapped bytes | zlib (Adler-32) |
| CRC | any | every error burst up to its width, every single-bit error | nearly everything else |

**Decision.** For a new protocol use a CRC. CRC-16 is enough for frames up to some hundred bytes, CRC-32 for firmware images. Sums are here because existing protocols need them. None of these protects against an attacker, who can simply calculate a new CRC. That needs a MAC such as CMAC or HMAC.

## 6.2 How a CRC works

Read the message as one long binary number and divide it by a fixed number, the *polynomial*. The remainder is the CRC. "Divide" uses XOR instead of subtraction, so there are no carries. That is long division as on paper:

1. Shift the register left by one.
2. If a 1 came out at the top, XOR the polynomial into the register.
3. Repeat for every message bit.

`0x07` for CRC-8 means x⁸ + x² + x + 1. The top term is always 1 and is not written.

## 6.3 The parameter model

"CRC-16" is not one algorithm. Six parameters define a CRC, and all six must match:

| Parameter | Meaning | Typical |
|---|---|---|
| width | bits in the register | 8, 15, 16, 32 |
| poly | the divisor | `0x1021`, `0x8005`, `0x04C11DB7` |
| init | start value. Not 0, so that leading zero bytes are noticed | all ones |
| refin | are the bits of each byte taken LSB first? | true for UART-style protocols |
| refout | mirror the result? | same as refin |
| xorout | XOR at the end | 0 or all ones |

Catalogues also list a *check* value, the CRC of the text `123456789`. Your implementation is right when it gives this value.

<!-- code: bbm_crc.h bbm_crc_params_t -->
```c
typedef struct {
    uint8_t  width;  /* 3..32 */
    bool     refin;  /* bytes enter LSB first                 */
    bool     refout; /* result is mirrored before the last XOR */
    uint32_t poly;
    uint32_t init;
    uint32_t xorout;
} bbm_crc_params_t;
```

The presets, all tested against their check value:

| Preset | Check | Used by |
|---|---|---|
| `BBM_CRC8_SMBUS` | F4 | SMBus PEC |
| `BBM_CRC8_SAE_J1850` | 4B | automotive, AUTOSAR E2E |
| `BBM_CRC8_AUTOSAR` | DF | AUTOSAR E2E (poly 2F) |
| `BBM_CRC8_MAXIM` | A1 | 1-Wire, DS18B20 |
| `BBM_CRC8_SENSIRION` | F7 | SHT3x, SCD4x and similar sensors |
| `BBM_CRC15_CAN` | 059E | classic CAN (done by the controller) |
| `BBM_CRC16_ARC` | BB3D | many older protocols, "CRC-16/IBM" |
| `BBM_CRC16_MODBUS` | 4B37 | Modbus RTU |
| `BBM_CRC16_CCITT_FALSE` | 29B1 | very common, often just called "CCITT" |
| `BBM_CRC16_XMODEM` | 31C3 | XMODEM, many bootloaders |
| `BBM_CRC16_KERMIT` | 2189 | Kermit, the real CCITT CRC |
| `BBM_CRC16_X25` | 906E | HDLC, PPP |
| `BBM_CRC32` | CBF43926 | Ethernet, zip, PNG |
| `BBM_CRC32_MPEG2` | 0376E6E7 | MPEG-2, STM32 CRC unit with default settings |
| `BBM_CRC32C` | E3069283 | iSCSI, SCTP, ext4 |
| `BBM_CRC32_AUTOSAR` | 1697D06A | AUTOSAR E2E profile 4 |

For any other CRC, fill in the six parameters.

## 6.4 One loop for all of them

**Problem.** Widths from 3 to 32 bits, two bit directions.

**Decision.** Put the register where the bytes enter, so that the width no longer matters in the loop:

- *Not reflected*: keep the register **left-aligned** in 32 bits. The bit that comes out is always bit 31, and new bytes always enter at bits 31..24.
- *Reflected*: do not mirror every input byte. Mirror the polynomial once and run the register the other way round. The bit that comes out is always bit 0.

<!-- code: bbm_crc.h bbm_crc_start bbm_crc_update bbm_crc_finish bbm_crc -->
```c
static inline uint32_t bbm_crc_start(const bbm_crc_params_t *p)
{
    return p->refin ? bbm_reverse_bits(p->init, p->width) : p->init << (32 - p->width);
}

static inline uint32_t bbm_crc_update(const bbm_crc_params_t *p, uint32_t crc,
                                      const uint8_t *data, size_t len)
{
    if (p->refin) {
        const uint32_t poly = bbm_reverse_bits(p->poly, p->width);
        while (len--) {
            crc ^= *data++;
            for (int i = 0; i < 8; i++) crc = (crc & 1u) ? (crc >> 1) ^ poly : crc >> 1;
        }
    } else {
        const uint32_t poly = p->poly << (32 - p->width);
        while (len--) {
            crc ^= (uint32_t)*data++ << 24;
            for (int i = 0; i < 8; i++) crc = (crc & UINT32_C(0x80000000)) ? (crc << 1) ^ poly : crc << 1;
        }
    }
    return crc;
}

static inline uint32_t bbm_crc_finish(const bbm_crc_params_t *p, uint32_t crc)
{
    if (!p->refin) crc >>= 32 - p->width;
    if (p->refin != p->refout) crc = bbm_reverse_bits(crc, p->width);
    return (crc ^ p->xorout) & bbm_mask32(p->width);
}

static inline uint32_t bbm_crc(const bbm_crc_params_t *p, const uint8_t *data, size_t len)
{
    return bbm_crc_finish(p, bbm_crc_update(p, bbm_crc_start(p), data, len));
}
```

`start`, `update`, `finish` are separate so that data can come in pieces. That lets you check a firmware image page by page, or a frame byte by byte in an interrupt.

```c
const uint8_t msg[] = { 0x01, 0x03, 0x00, 0x00, 0x00, 0x0A };
assert(bbm_crc(&BBM_CRC16_MODBUS, msg, 6) == 0xCDC5);

uint32_t c = bbm_crc_start(&BBM_CRC16_MODBUS);
c = bbm_crc_update(&BBM_CRC16_MODBUS, c, msg, 2);
c = bbm_crc_update(&BBM_CRC16_MODBUS, c, msg + 2, 4);
assert(bbm_crc_finish(&BBM_CRC16_MODBUS, c) == 0xCDC5);
```

## 6.5 Faster: tables

**Idea.** Eight steps of the inner loop depend only on the 8 bits that leave the register. Calculate the effect of all 256 values once.

<!-- code: bbm_crc.h bbm_crc_make_table bbm_crc_update_table -->
```c
static inline void bbm_crc_make_table(const bbm_crc_params_t *p, uint32_t table[256])
{
    for (unsigned b = 0; b < 256; b++) {
        const uint8_t byte = (uint8_t)b;
        table[b] = bbm_crc_update(p, 0, &byte, 1);
    }
}

static inline uint32_t bbm_crc_update_table(const bbm_crc_params_t *p, const uint32_t table[256],
                                            uint32_t crc, const uint8_t *data, size_t len)
{
    if (p->refin) {
        while (len--) crc = (crc >> 8) ^ table[(crc ^ *data++) & 0xFFu];
    } else {
        while (len--) crc = (crc << 8) ^ table[(crc >> 24) ^ *data++];
    }
    return crc;
}
```

A half-byte table is a good compromise on small controllers:

<!-- code: bbm_crc.h bbm_crc32_nibble -->
```c
static inline uint32_t bbm_crc32_nibble(uint32_t crc, const uint8_t *data, size_t len)
{
    static const uint32_t t[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C
    };
```

For polynomial `0x1021` the eight steps can be written as a few shifts, with no table at all:

<!-- code: bbm_crc.h bbm_crc16_1021 -->
```c
static inline uint16_t bbm_crc16_1021(uint16_t crc, const uint8_t *data, size_t len)
{
    uint32_t c = crc;
    while (len--) {
        c = ((c >> 8) | (c << 8)) & 0xFFFFu;
        c ^= *data++;
        c ^= (c & 0xFFu) >> 4;
        c ^= (c << 12) & 0xFFFFu;
        c ^= (c & 0xFFu) << 5;
    }
    return (uint16_t)c;
}
```

| Version | Work per byte | Memory |
|---|---|---|
| bit by bit | 8 steps | none |
| 16-entry table | 2 lookups | 64 bytes (CRC-32) |
| 256-entry table | 1 lookup | 1024 bytes (this library always uses 32-bit entries; 512 or 256 bytes with entries of 16 or 8 bits) |
| `bbm_crc16_1021` | about 10 operations | none |
| hardware unit | one register write | none |

**Decision.** Start with the bit-by-bit version. At 115200 baud a byte arrives every 87 µs, so it is fast enough for a UART. Use a table for megabytes of flash or fast links. Build the table with `bbm_crc_make_table` into RAM at start-up, or print it once and store it as `const`.

## 6.6 Practical problems

**Byte order of the CRC on the wire.** It is a separate decision by the protocol. Modbus sends the low byte first although its data fields are big-endian. With the CRC sent in its natural order (low byte first for reflected, high byte first for normal) and `xorout = 0`, there is a nice shortcut: the CRC over data *plus* CRC is 0.

```c
const uint8_t frame[] = { 0x01, 0x03, 0x00, 0x00, 0x00, 0x0A, 0xC5, 0xCD };
assert(bbm_crc(&BBM_CRC16_MODBUS, frame, sizeof frame) == 0);
```

**What exactly is covered?** Address byte? Length byte? Header? If the CRC never matches, this is the first thing to check, before the parameters.

**Unknown CRC.** Take two or three recorded frames and try the presets, both byte orders, with and without the first bytes. If that fails, the open-source tool *CRC RevEng* can search for the parameters.

**STM32 hardware CRC.** With default settings it calculates CRC-32/MPEG-2 on 32-bit words, most significant byte first. For a byte stream in little-endian memory, swap each word (`bbm_load_be32`) before writing it. Newer families can reverse the bits in hardware and produce the Ethernet CRC-32.

**CRC in the image it protects.** Leave the CRC field out of the calculation, or treat it as zero on both sides.

## 6.7 Simple checksums

<!-- code: bbm_crc.h bbm_sum8_negated bbm_xor8 bbm_lin_checksum bbm_inet_checksum -->
```c
static inline uint8_t bbm_sum8_negated(const uint8_t *data, size_t len)
{
    return (uint8_t)(0u - bbm_sum8(data, len));
}

static inline uint8_t bbm_xor8(const uint8_t *data, size_t len)
{
    uint8_t x = 0;
    while (len--) x ^= *data++;
    return x;
}

static inline uint8_t bbm_lin_checksum(uint8_t seed, const uint8_t *data, size_t len)
{
    uint32_t s = seed;
    while (len--) {
        s += *data++;
        if (s > 0xFFu) s -= 0xFFu;
    }
    return (uint8_t)~s;
}

static inline uint16_t bbm_inet_checksum(const uint8_t *data, size_t len)
{
    uint32_t s = 0;
    for (; len >= 2; data += 2, len -= 2) {
        s += ((uint32_t)data[0] << 8) | data[1];
        s = (s & 0xFFFFu) + (s >> 16);
    }
    if (len) s += (uint32_t)data[0] << 8;
    s = (s & 0xFFFFu) + (s >> 16);
    return (uint16_t)~s;
}
```

The LIN and Internet checksums use *one's complement* addition: a carry out of the top is added at the bottom. For the Internet checksum this makes the result independent of the byte order in which the sum is calculated, a useful property on 1980s hardware that had to work with both.
