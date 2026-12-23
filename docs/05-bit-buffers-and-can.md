# 5. Bit-packed buffers and CAN signals (Intel / Motorola)

Header: [`bbm_bitbuf.h`](../include/bbm/bbm_bitbuf.h)

## 5.1 The problem

Chapter 2 handled fields inside one word. Protocols such as CAN also pack fields across byte boundaries: a 12-bit value may use the last bit of byte 0, all of byte 1 and three bits of byte 2. There are two ways to continue into the next byte, and mixing them up is the classic CAN decoding bug.

## 5.2 Two ways to number the bits

**LSB0** (Intel): position `p` is bit `p % 8` of byte `p / 8`, counted from the LSB. Going up means towards more significant bits, then into the next byte.

**MSB0** (Motorola): position `p` is counted from the MSB. Going up means towards less significant bits, then into the next byte. This is reading order, left to right.

```
            LSB0 positions                   MSB0 positions
byte 0    7  6  5  4  3  2  1  0         0  1  2  3  4  5  6  7
byte 1   15 14 13 12 11 10  9  8         8  9 10 11 12 13 14 15
byte 2   23 22 21 20 19 18 17 16        16 17 18 19 20 21 22 23
          MSB               LSB         MSB                LSB
```

In each numbering, a field is simply `len` consecutive positions. Only the meaning of the first position differs: LSB of the value in LSB0, MSB of the value in MSB0.

Within one byte, the two numberings are mirrored: 0↔7, 1↔6, 2↔5, 3↔4. That is `position ^ 7`.

## 5.3 Extract and insert

**Decision.** Work byte by byte, not bit by bit. In each step take as many bits as the current byte still has. A 12-bit field needs 2 or 3 steps instead of 12. Bit-by-bit code is easier to believe, so the tests use it as the reference: both are compared for tens of thousands of random positions and lengths.

**Algorithm.** For Intel, each part goes *above* the bits already collected. For Motorola, the bits already collected move up and the new part goes *below* them.

<!-- code: bbm_bitbuf.h bbm_get_lsb0 bbm_get_msb0 -->
```c
static inline uint64_t bbm_get_lsb0(const uint8_t *buf, size_t start, unsigned len)
{
    BBM_ASSERT(len <= 64);
    uint64_t v = 0;
    for (unsigned done = 0; done < len; ) {
        size_t   pos  = start + done;
        unsigned off  = (unsigned)(pos & 7u);
        unsigned take = 8u - off;
        if (take > len - done) take = len - done;
        uint64_t part = ((uint32_t)buf[pos >> 3] >> off) & bbm_mask32(take);
        v |= part << done;
        done += take;
    }
    return v;
}

static inline uint64_t bbm_get_msb0(const uint8_t *buf, size_t start, unsigned len)
{
    BBM_ASSERT(len <= 64);
    uint64_t v = 0;
    while (len > 0) {
        unsigned avail = 8u - (unsigned)(start & 7u); /* bits left in this byte */
        unsigned take  = avail < len ? avail : len;
        v = (v << take) | (((uint32_t)buf[start >> 3] >> (avail - take)) & bbm_mask32(take));
        start += take;
        len -= take;
    }
    return v;
}
```

Insertion uses the same loops with a mask, so the neighbouring signals stay as they are:

<!-- code: bbm_bitbuf.h bbm_put_lsb0 bbm_put_msb0 -->
```c
static inline void bbm_put_lsb0(uint8_t *buf, size_t start, unsigned len, uint64_t v)
{
    BBM_ASSERT(len <= 64);
    for (unsigned done = 0; done < len; ) {
        size_t   pos  = start + done;
        unsigned off  = (unsigned)(pos & 7u);
        unsigned take = 8u - off;
        if (take > len - done) take = len - done;
        uint32_t mask = bbm_mask32(take) << off;
        uint32_t part = (uint32_t)(v >> done) << off;
        buf[pos >> 3] = (uint8_t)((buf[pos >> 3] & ~mask) | (part & mask));
        done += take;
    }
}

static inline void bbm_put_msb0(uint8_t *buf, size_t start, unsigned len, uint64_t v)
{
    BBM_ASSERT(len <= 64);
    while (len > 0) {
        unsigned avail = 8u - (unsigned)(start & 7u);
        unsigned take  = avail < len ? avail : len;
        unsigned shift = avail - take;
        uint32_t mask  = bbm_mask32(take) << shift;
        uint32_t part  = (uint32_t)(v >> (len - take)) << shift;
        buf[start >> 3] = (uint8_t)((buf[start >> 3] & ~mask) | (part & mask));
        start += take;
        len -= take;
    }
}
```

## 5.4 CAN signals from a DBC file

A DBC line looks like this:

```
SG_ Temperature : 0|12@0- (0.01,250) [229.52|270.47] "degK" Receiver
```

| Part | Meaning |
|---|---|
| `0` | start bit |
| `12` | length in bits |
| `@0` | byte order: `@0` = Motorola, `@1` = Intel |
| `-` | `-` = signed, `+` = unsigned |
| `(0.01,250)` | factor and offset |

The trap: **the start bit uses LSB0 numbers for both byte orders, but it marks a different end of the signal.**

- Intel (`@1`): start is the position of the **LSB**.
- Motorola (`@0`): start is the position of the **MSB**.

The signal above, `0|12@0`, starts with its MSB at bit 0 of byte 0 and continues in reading order:

```
             bit 7   6   5   4   3   2   1   0
byte 0           .   .   .   .   .   .   .  [M]    start = 0, the MSB
byte 1          [x   x   x   x   x   x   x   x]
byte 2          [x   x   L]  .   .   .   .   .     the LSB is bit 21
```

So a Motorola signal needs one conversion, `start ^ 7`, and is then a plain MSB0 field:

<!-- code: bbm_bitbuf.h bbm_dbc_to_msb0 bbm_signal_get_raw -->
```c
static inline uint16_t bbm_dbc_to_msb0(uint16_t dbc_bit) { return (uint16_t)(dbc_bit ^ 7u); }

static inline uint64_t bbm_signal_get_raw(const bbm_signal_t *s, const uint8_t *data)
{
    return s->order == BBM_MOTOROLA
               ? bbm_get_msb0(data, bbm_dbc_to_msb0(s->start), s->len)
               : bbm_get_lsb0(data, s->start, s->len);
}
```

```c
/* Example message from the cantools documentation. */
const bbm_signal_t temperature = { 0, 12, BBM_MOTOROLA, true, 0.01f, 250.0f };
const uint8_t data[8] = { 0xC0, 0x06, 0xE0 };
assert(bbm_signal_get_raw(&temperature, data) == 55);
float kelvin = bbm_signal_decode(&temperature, data);
assert(kelvin > 250.549f && kelvin < 250.551f);
```

**Watch out.** Some tools and spreadsheets give the position of the *LSB* for Motorola signals. The two conventions agree only for 1-bit signals. `bbm_motorola_start_from_lsb` converts. Check one signal against a recorded frame with known values before you trust a table.

### Is "Motorola" the same as big-endian?

Yes, seen from the whole frame. Load the 8 bytes as one big-endian number and every Motorola signal is a contiguous group of bits. Load them little-endian and every Intel signal is. This gives the fastest decoder: one load per frame, then one shift and one mask per signal.

<!-- code: bbm_bitbuf.h bbm_can8_get_intel bbm_can8_get_motorola -->
```c
static inline uint64_t bbm_can8_get_intel(uint64_t frame_le, unsigned start, unsigned len)
{
    return (frame_le >> start) & bbm_mask64(len);
}

static inline uint64_t bbm_can8_get_motorola(uint64_t frame_be, unsigned start, unsigned len)
{
    return (frame_be >> (64u - (start ^ 7u) - len)) & bbm_mask64(len);
}
```

Use it when a frame of 8 bytes has many signals. For CAN FD (up to 64 bytes) use the general functions.

### Physical values

`physical = raw * factor + offset`. For sending, invert that, then round and limit:

<!-- code: bbm_bitbuf.h bbm_round_f32 bbm_signal_encode -->
```c
static inline int64_t bbm_round_f32(float x)
{
    int64_t t    = (int64_t)x;
    float   frac = x - (float)t;
    if (frac >= 0.5f)  t++;
    if (frac <= -0.5f) t--;
    return t;
}

static inline void bbm_signal_encode(const bbm_signal_t *s, uint8_t *data, float phys)
{
    float    x = (phys - s->offset) / s->factor;
    uint64_t raw;
    if (s->is_signed) {
        int64_t max = (int64_t)bbm_mask64(s->len - 1u);
        int64_t min = -max - 1;
        if (x >= (float)max)      raw = (uint64_t)max;
        else if (x > (float)min)  raw = (uint64_t)bbm_round_f32(x);
        else                      raw = (uint64_t)min;
    } else {
        uint64_t max = bbm_mask64(s->len);
        if (x >= (float)max)                     raw = max;
        else if (x >= 9223372036854775808.0f)    raw = (uint64_t)x; /* 2^63: no fraction left */
        else if (x > 0.0f)                       raw = (uint64_t)bbm_round_f32(x);
        else                                     raw = 0;
    }
    bbm_signal_put_raw(s, data, raw);
}
```

**Decisions.**

- *Saturate instead of wrap.* A speed of 256.0 in an 8-bit signal must become 255, not 0. If your database reserves the top values for "error" or "not available", clamp to the valid range before you call this.
- *`float`, not `double`.* A Cortex-M4F calculates `float` in hardware and `double` in software. `float` has 24 significant bits, so use the raw integer for longer signals.
- *Round correctly.* `(int)(x + 0.5f)` is a common idiom and slightly wrong: `8388609.0f + 0.5f` is already rounded to `8388610.0f`.

### Checks that belong in a receiver

1. Is the frame long enough? `bbm_signal_fits` checks one signal against the received length.
2. Is the CRC right, if there is one?
3. Did the counter advance by one? `bbm_counter_delta(now, last, 4)` handles the step from 15 to 0.
4. For multiplexed messages, read the multiplexer signal first, and decode only the signals that belong to its value.

[`examples/can_frame.c`](../examples/can_frame.c) does the first three with a mixed Intel/Motorola message.

### Identifiers are fields too

A J1939 identifier (29 bits) holds priority, parameter group and source address:

```c
uint32_t id       = 0x18FEF100;
uint32_t priority = bbm_field_get32(id, 26, 3);
uint32_t source   = bbm_field_get32(id, 0, 8);
uint32_t pgn      = bbm_field_get32(id, 8, 18);
if (((pgn >> 8) & 0xFF) < 240) pgn &= ~0xFFu; /* the low byte is a destination address */
assert(priority == 6 && source == 0 && pgn == 65265);
```

CAN FD lengths above 8 are not linear. `bbm_canfd_dlc_to_len` and `bbm_canfd_len_to_dlc` convert them.

## 5.5 Bit streams

**Problem.** Read or write fields one after the other without calculating positions by hand: audio headers, sensor frames, compact radio packets.

**Decision.** A cursor with a *sticky error*. After the first access outside the buffer, `ok` stays false and nothing more is read or written. You check once at the end instead of after every field.

<!-- code: bbm_bitbuf.h bbm_bitwr_put bbm_bitrd_get -->
```c
static inline void bbm_bitwr_put(bbm_bitwr_t *w, uint64_t v, unsigned n)
{
    if (!w->ok || n > 64 || n > w->nbits - w->pos) {
        w->ok = false;
        return;
    }
    if (w->order == BBM_MSB0) bbm_put_msb0(w->buf, w->pos, n, v);
    else                      bbm_put_lsb0(w->buf, w->pos, n, v);
    w->pos += n;
}

static inline uint64_t bbm_bitrd_get(bbm_bitrd_t *r, unsigned n)
{
    if (!r->ok || n > 64 || n > r->nbits - r->pos) {
        r->ok = false;
        return 0;
    }
    size_t at = r->pos;
    r->pos += n;
    return r->order == BBM_MSB0 ? bbm_get_msb0(r->buf, at, n) : bbm_get_lsb0(r->buf, at, n);
}
```

```c
uint8_t buf[4] = { 0 };
bbm_bitwr_t w = bbm_bitwr_init(buf, sizeof buf, BBM_MSB0);
bbm_bitwr_put(&w, 5, 3);      /* 101           */
bbm_bitwr_put(&w, 0x3FF, 10); /* 11 1111 1111  */
bbm_bitwr_put(&w, 0, 3);
assert(w.ok && bbm_bitwr_bytes(&w) == 2);
assert(buf[0] == 0xBF && buf[1] == 0xF8);
```

**Which order?** Most specifications that draw their fields from left to right mean MSB0 (IP, I²C and SPI sensors, MPEG). Deflate and most formats described as "LSB first" mean LSB0.

## 5.6 Copy and shift whole buffers

`bbm_bitcpy_msb0` is `memcpy` with bit positions. `bbm_buf_shl` and `bbm_buf_shr` shift a buffer as if it were one long number, for example to remove a start bit that moved a whole received frame by one position.

The direction of the loop matters, as in `memmove`: a left shift reads bytes further right, so it walks from left to right. Otherwise it would read bytes it has already changed.

<!-- code: bbm_bitbuf.h bbm_buf_shr -->
```c
static inline void bbm_buf_shr(uint8_t *buf, size_t len, size_t n)
{
    size_t   skip = n >> 3;
    unsigned bits = (unsigned)(n & 7u);
    for (size_t i = len; i-- > 0; ) {
        uint32_t lo = i >= skip ? buf[i - skip] : 0u;
        uint32_t hi = i > skip ? buf[i - skip - 1] : 0u;
        buf[i] = (uint8_t)((hi << 8 | lo) >> bits);
    }
}
```
