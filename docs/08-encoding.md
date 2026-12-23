# 8. Encoding and decoding techniques

Header: [`bbm_codec.h`](../include/bbm/bbm_codec.h)

"Encoding" covers very different goals. Decide first which one you have:

| Goal | Techniques here |
|---|---|
| Show or type numbers | BCD (8.1) |
| Avoid wrong values while several bits change | Gray code (8.2), quadrature (8.8) |
| Send binary data through a text channel | hex, Base64, Intel HEX (8.3) |
| Keep the receiver's clock in step, avoid a DC level | Manchester, NRZI, 4B5B (8.4), whitening (8.6) |
| Repair errors, not only detect them | Hamming, repetition (8.5) |
| Make data smaller | run-length, delta (8.7), varint ([chapter 9](09-serialization.md)) |
| Get clean information from input pins | quadrature, debouncing, pulse distance (8.8) |

## 8.1 BCD

**Problem.** Real-time clocks (DS3231, STM32 RTC), displays and meters store one decimal digit per nibble: `0x59` means 59.

**Algorithm.** To binary: sum of digit × 1, 10, 100, ... To BCD: repeated `% 10`.

<!-- code: bbm_codec.h bbm_bcd_to_bin bbm_bin_to_bcd -->
```c
static inline uint32_t bbm_bcd_to_bin(uint32_t bcd)
{
    uint32_t value = 0, weight = 1;
    for (; bcd != 0; bcd >>= 4, weight *= 10u) value += (bcd & 15u) * weight;
    return value;
}

static inline uint32_t bbm_bin_to_bcd(uint32_t value)
{
    BBM_ASSERT(value <= 99999999u);
    uint32_t bcd = 0;
    for (unsigned shift = 0; value != 0; shift += 4, value /= 10u) bcd |= (value % 10u) << shift;
    return bcd;
}
```

Without a division instruction (Cortex-M0, AVR), *double dabble* needs only shifts and additions. Shift the binary number into the BCD register bit by bit, which doubles the register each time. A digit of 5 or more would become 10 or more, so add 3 first: `(5 + 3) * 2 = 16`, a carry into the next digit and 0 here.

<!-- code: bbm_codec.h bbm_bin16_to_bcd -->
```c
static inline uint32_t bbm_bin16_to_bcd(uint16_t value)
{
    uint32_t bcd = 0;
    for (int i = 15; i >= 0; i--) {
        /* A digit >= 5 becomes >= 10 when doubled. Adding 3 first turns that
         * into a carry to the next digit. All five digits in parallel: */
        uint32_t ge5 = ((bcd + UINT32_C(0x33333)) >> 3) & UINT32_C(0x11111);
        bcd += ge5 * 3u;
        bcd = (bcd << 1) | (((uint32_t)value >> i) & 1u);
    }
    return bcd;
}
```

The parallel test for "digit ≥ 5" adds 3 to each digit and looks at its bit 3: 5 + 3 = 8 sets it, 4 + 3 = 7 does not.

```c
assert(bbm_bcd_to_bin(0x59) == 59);
assert(bbm_bin_to_bcd(2026) == 0x2026);
assert(bbm_bin16_to_bcd(65535) == 0x65535);
```

**Watch out.** RTC registers often have flag bits next to the digits (12/24 h, century, oscillator stopped). Mask them first. `bbm_bcd_valid` finds the rest, for example `0xFF` from a chip that does not answer.

## 8.2 Gray code

**Problem.** An absolute encoder changes from 7 (`0111`) to 8 (`1000`). The four bits never switch at the same instant, so you may read any value in between. In Gray code, neighbouring values differ in exactly one bit. A read during the change gives the old or the new value, never nonsense.

**Algorithm.** Encoding XORs each bit with the bit above it. Decoding must undo that from the top down: each binary bit is the XOR of all Gray bits above and including it. Folding with 1, 2, 4, 8, 16 does this *prefix XOR* in five steps instead of 31.

<!-- code: bbm_codec.h bbm_gray_encode bbm_gray_decode -->
```c
static inline uint32_t bbm_gray_encode(uint32_t v) { return v ^ (v >> 1); }

static inline uint32_t bbm_gray_decode(uint32_t g)
{
    g ^= g >> 1;
    g ^= g >> 2;
    g ^= g >> 4;
    g ^= g >> 8;
    g ^= g >> 16;
    return g;
}
```

The read pointers of FIFOs between two clock domains use the same trick.

## 8.3 Binary as text

| Format | Size | Use |
|---|---|---|
| Hex | 200 % | logs, short values, debugging |
| Base64 | 133 % | binary data in JSON or MQTT, certificates |
| Intel HEX, S-record | about 280 % with 16 bytes per line | firmware images with addresses |

**Base64.** 3 bytes are 24 bits, which are 4 groups of 6 bits. Each group picks one of 64 characters. `=` fills the last group.

```
'f'      'o'      'o'
01100110 01101111 01101111
011001 100110 111101 101111
Z      m      9      v
```

<!-- code: bbm_codec.h bbm_base64_encode -->
```c
static inline size_t bbm_base64_encode(char *dst, const uint8_t *src, size_t len)
{
    static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t out = 0;
    for (size_t i = 0; i < len; i += 3) {
        size_t   n = len - i; /* bytes left; 3 or more is a full group */
        uint32_t g = (uint32_t)src[i] << 16;
        if (n > 1) g |= (uint32_t)src[i + 1] << 8;
        if (n > 2) g |= src[i + 2];
        dst[out++] = abc[g >> 18];
        dst[out++] = abc[(g >> 12) & 63u];
        dst[out++] = n > 1 ? abc[(g >> 6) & 63u] : '=';
        dst[out++] = n > 2 ? abc[g & 63u] : '=';
    }
    dst[out] = '\0';
    return out;
}
```

**Decision.** The decoder is strict: correct length, no spaces, and unused bits must be zero. Otherwise several texts decode to the same bytes, which is a problem as soon as someone compares or signs the text.

**Intel HEX.** `:LLAAAATT<data>CC`: length, address, type, data, and a checksum that makes the sum of all bytes zero. So the checksum test is just "sum all bytes".

<!-- code: bbm_codec.h bbm_ihex_parse -->
```c
static inline bool bbm_ihex_parse(bbm_ihex_t *rec, const char *line, size_t nchars)
{
    uint8_t raw[260]; /* len + addr(2) + type + 255 data + checksum */
    if (nchars < 11 || line[0] != ':') return false;
    size_t n = bbm_hex_decode(raw, sizeof raw, line + 1, nchars - 1);
    if (n == BBM_CODEC_ERROR || n != (size_t)raw[0] + 5u) return false;
    uint8_t sum = 0;
    for (size_t i = 0; i < n; i++) sum = (uint8_t)(sum + raw[i]);
    if (sum != 0) return false;
    rec->len  = raw[0];
    rec->addr = bbm_load_be16(raw + 1);
    rec->type = raw[3];
    memcpy(rec->data, raw + 4, rec->len);
    return true;
}
```

```c
bbm_ihex_t rec;
assert(bbm_ihex_parse(&rec, ":0300300002337A1E", 17));
assert(rec.addr == 0x0030 && rec.len == 3 && rec.data[2] == 0x7A);
```

Record types 02 and 04 set the upper address bits for the records that follow. Type 01 ends the file. Motorola S-records have the same structure with an inverted sum.

## 8.4 Line codes

**Problem.** The receiver has no clock wire. It must recover the timing from edges in the signal, so the signal needs enough edges whatever the data is.

| Code | Rule | Edges | Cost |
|---|---|---|---|
| NRZ (UART) | 1 = high, 0 = low | only from start and stop bits | 25 % with 8N1 |
| Manchester | every bit has an edge in its middle | at least 1 per bit | 100 % |
| Differential Manchester | edge in the middle always; an edge at the start means 0 | at least 1 per bit | 100 %, polarity does not matter |
| NRZI | 0 toggles, 1 holds (USB) | none in a run of 1s: needs bit stuffing | about 0 |
| 4B5B | 4 bits become 5 with enough 1s, then NRZI | guaranteed | 25 % |
| 8b/10b | as 4B5B, also with no DC level | guaranteed | 25 % |

### Manchester

**Decision.** IEEE 802.3 polarity (1 = low then high). The older G. E. Thomas convention is the inverse: XOR the code with `0xFFFF`. Datasheets rarely say which one they mean, so check with a known byte.

**Algorithm.** Spread the 8 bits to the 8 even positions with three shift-and-mask steps. These are the second halves of the bits. The first halves are their complement.

<!-- code: bbm_codec.h bbm_spread8 bbm_manchester_encode bbm_manchester_decode -->
```c
static inline uint16_t bbm_spread8(uint8_t v)
{
    uint32_t x = v;
    x = (x | (x << 4)) & 0x0F0Fu;
    x = (x | (x << 2)) & 0x3333u;
    x = (x | (x << 1)) & 0x5555u;
    return (uint16_t)x;
}

static inline uint16_t bbm_manchester_encode(uint8_t v)
{
    uint32_t second = bbm_spread8(v);
    return (uint16_t)(second | ((second ^ 0x5555u) << 1));
}

static inline bool bbm_manchester_decode(uint16_t code, uint8_t *out)
{
    if ((((uint32_t)code >> 1 ^ code) & 0x5555u) != 0x5555u) return false;
    *out = bbm_unspread8(code);
    return true;
}
```

A valid code has two different halves in every bit. The decoder tests all eight at once by XORing the code with itself shifted by one. Only 256 of 65536 codes are valid, so you get good error detection for free.

### NRZI

Decoding compares each bit with the one before it, and that is one XOR with a shifted copy:

<!-- code: bbm_codec.h bbm_nrzi_encode bbm_nrzi_decode -->
```c
static inline uint8_t bbm_nrzi_encode(uint8_t data, uint8_t *level)
{
    uint32_t out = 0, now = *level;
    for (unsigned i = 0; i < 8; i++) {
        now ^= (~((uint32_t)data >> i)) & 1u;
        out |= now << i;
    }
    *level = (uint8_t)now;
    return (uint8_t)out;
}

static inline uint8_t bbm_nrzi_decode(uint8_t line, uint8_t *level)
{
    uint32_t previous = ((uint32_t)line << 1) | *level;
    *level = (uint8_t)(line >> 7);
    return (uint8_t)~(line ^ previous);
}
```

### 4B5B

A table of 16 symbols, each with at least two 1s. The unused symbols serve as start and end markers.

<!-- code: bbm_codec.h bbm_4b5b_table bbm_4b5b_encode bbm_4b5b_decode -->
```c
static const uint8_t bbm_4b5b_table[16] = {
    0x1E, 0x09, 0x14, 0x15, 0x0A, 0x0B, 0x0E, 0x0F, 0x12, 0x13, 0x16, 0x17, 0x1A, 0x1B, 0x1C, 0x1D
};

static inline uint8_t bbm_4b5b_encode(uint8_t nibble) { return bbm_4b5b_table[nibble & 15u]; }

static inline int bbm_4b5b_decode(uint8_t symbol)
{
    for (int i = 0; i < 16; i++)
        if (bbm_4b5b_table[i] == symbol) return i;
    return -1;
}
```

8b/10b is not implemented here: the transceiver hardware does it in practice.

## 8.5 Error correction

**Problem.** Sending again is impossible or expensive: one-way radio, EEPROM cells, RAM hit by radiation.

**Repetition.** Store three copies and vote bit by bit. It is simple and good for a few critical flags or settings.

<!-- code: bbm_codec.h bbm_majority3 -->
```c
static inline uint32_t bbm_majority3(uint32_t a, uint32_t b, uint32_t c)
{
    return (a & b) | (a & c) | (b & c);
}
```

**Hamming(7,4) with an extra parity bit.** It corrects 1 wrong bit and detects 2 in every code byte.

**Algorithm.** Number the positions 1 to 7 and XOR the positions of all 1 bits. The encoder chooses the parity bits at positions 1, 2 and 4 so that this XOR is 0. If one bit flips later, the XOR (the *syndrome*) is exactly the position of that bit.

```
position   1  2  3  4  5  6  7
content    p  p  d  p  d  d  d         1 = 001, 2 = 010, 4 = 100:
                                       each parity bit controls one bit of the XOR
```

The eighth bit is the parity of all others. One error makes it odd. Two errors leave it even while the syndrome is not zero, and then the decoder refuses to guess.

<!-- code: bbm_codec.h bbm_hamming84_syndrome bbm_hamming84_encode bbm_hamming84_decode -->
```c
static inline uint8_t bbm_hamming84_syndrome(uint8_t code)
{
    uint8_t s = 0;
    for (uint8_t p = 1; p <= 7; p++)
        if ((code >> (p - 1)) & 1) s ^= p;
    return s;
}

static inline uint8_t bbm_hamming84_encode(uint8_t nibble)
{
    uint8_t code = (uint8_t)bbm_scatter32(nibble & 15u, 0x74); /* positions 3, 5, 6, 7 */
    uint8_t s    = bbm_hamming84_syndrome(code);
    code |= (uint8_t)bbm_scatter32(s, 0x0B);                    /* positions 1, 2, 4 */
    return (uint8_t)(code | (bbm_parity32(code) << 7));
}

static inline int bbm_hamming84_decode(uint8_t code, uint8_t *nibble)
{
    uint8_t  s   = bbm_hamming84_syndrome(code);
    unsigned odd = bbm_parity32(code);
    if (s != 0 && !odd) return -1;
    if (s != 0) code ^= (uint8_t)(1u << (s - 1));
    *nibble = (uint8_t)bbm_gather32(code, 0x74);
    return odd ? 1 : 0;
}
```

**Decision.** This is for small amounts of data. For NAND flash or radio links use BCH, Reed-Solomon or convolutional codes from an established library, or the hardware ECC unit. For errors in *bursts*, interleave the bits first: `bbm_transpose8` on 8 code bytes spreads an 8-bit burst over 8 code words with one error each.

## 8.6 Whitening

**Problem.** Radio receivers drift when many equal bits follow each other. **Idea:** XOR the data with a pseudo-random sequence that both sides generate. Applying it twice restores the data. It is not encryption.

**Algorithm.** A *linear feedback shift register* (LFSR). Shift by one, and feed the XOR of some "tap" bits back in. With the right taps a 9-bit register runs through all 511 non-zero states before it repeats.

<!-- code: bbm_codec.h bbm_pn9_whiten -->
```c
static inline uint16_t bbm_pn9_whiten(uint16_t state, uint8_t *data, size_t len)
{
    while (len--) {
        *data++ ^= (uint8_t)state;
        for (int i = 0; i < 8; i++) {
            uint32_t feedback = (state ^ (state >> 5)) & 1u;
            state = (uint16_t)((state >> 1) | (feedback << 8));
        }
    }
    return state;
}
```

This PN9 sequence (`FF E1 1D 9A ...`) is used by TI's CC11xx radios and similar chips. Bluetooth LE uses a 7-bit register, LoRa its own sequence. The state must never be 0, because it would stay 0.

## 8.7 Simple compression

**Run-length (PackBits).** Good for display bitmaps and masks. A header byte says "copy the next n bytes" or "repeat the next byte n times".

<!-- code: bbm_codec.h bbm_packbits_encode bbm_packbits_decode -->
```c
static inline size_t bbm_packbits_encode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0, i = 0;
    while (i < len) {
        size_t run = 1;
        while (run < 128 && i + run < len && src[i + run] == src[i]) run++;
        if (run >= 2) {
            if (cap - out < 2) return BBM_CODEC_ERROR;
            dst[out++] = (uint8_t)(257u - run);
            dst[out++] = src[i];
            i += run;
            continue;
        }
        /* Literals, until three equal bytes make a run worthwhile. */
        size_t n = 1;
        while (n < 128 && i + n < len &&
               !(i + n + 2 < len && src[i + n] == src[i + n + 1] && src[i + n] == src[i + n + 2])) n++;
        if (cap - out < n + 1) return BBM_CODEC_ERROR;
        dst[out++] = (uint8_t)(n - 1);
        memcpy(dst + out, src + i, n);
        out += n;
        i += n;
    }
    return out;
}

static inline size_t bbm_packbits_decode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0, i = 0;
    while (i < len) {
        uint8_t h = src[i++];
        if (h == 128) continue;
        size_t n = h < 128 ? h + 1u : 257u - h;
        if (n > cap - out || (h < 128 ? n : 1u) > len - i) return BBM_CODEC_ERROR;
        if (h < 128) {
            memcpy(dst + out, src + i, n);
            i += n;
        } else {
            memset(dst + out, src[i++], n);
        }
        out += n;
    }
    return out;
}
```

**Decision.** PackBits grows by at most 1 byte per 128, even with random data. A naive (count, value) format can double the size. The decoder checks both buffers before each copy.

**Delta.** Slowly changing samples have small differences. Store the difference to the previous sample, map it with zigzag so that small negative numbers are also small, and write it as a varint. No separate library function is needed:

```c
const int32_t samples[6] = { 20150, 20152, 20151, 20149, 20149, 20155 };
uint8_t  buf[16];
bbm_wr_t w = bbm_wr_init(buf, sizeof buf);
int32_t  previous = 0;
for (int i = 0; i < 6; i++) {
    bbm_wr_varint(&w, bbm_zigzag_encode((int64_t)samples[i] - previous));
    previous = samples[i];
}
assert(w.ok && w.pos == 8);   /* 8 bytes instead of 24 */

bbm_rd_t r = bbm_rd_init(buf, w.pos);
int64_t value = 0;
for (int i = 0; i < 6; i++) {
    value += bbm_zigzag_decode(bbm_rd_varint(&r));
    assert(value == samples[i]);
}
```

For general data on a microcontroller, look at heatshrink or LZ4 instead of writing your own.

## 8.8 Decoding input signals

### Quadrature encoder

Two signals A and B, a quarter period apart. Their order gives the direction.

**Algorithm.** Combine the previous and the current state into a 4-bit index. A table with 16 entries says +1, −1 or 0. Contact bounce goes forward and back again and cancels out, so no debouncing is needed.

<!-- code: bbm_codec.h bbm_quadrature_step -->
```c
static inline int bbm_quadrature_step(unsigned previous, unsigned now)
{
    static const int8_t step[16] = { 0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0 };
```

Both inputs changing at once means you missed a step. The function returns 0 then; count these events if you want to know whether you sample fast enough.

### Debouncing 32 buttons at once

**Idea.** Instead of one counter per pin, use two words, `c0` and `c1`. Bit *n* of both together is a 2-bit counter for pin *n*. The XOR and AND operations then count for all 32 pins in parallel. This is called a *vertical counter*.

<!-- code: bbm_codec.h bbm_debounce_t bbm_debounce -->
```c
typedef struct { uint32_t state, c0, c1; } bbm_debounce_t;

static inline uint32_t bbm_debounce(bbm_debounce_t *d, uint32_t sample)
{
    uint32_t diff = sample ^ d->state;
    d->c1 = (d->c1 ^ d->c0) & diff; /* count up while different, clear when equal */
    d->c0 = ~d->c0 & diff;
    uint32_t flip = diff & ~(d->c0 | d->c1); /* wrapped 3 -> 0: fourth sample */
    d->state ^= flip;
    return flip; /* pins that changed now */
}
```

Call it every 5 ms with the whole input port. A pin changes after 4 equal samples, so after 15 to 20 ms.

### Pulse distance (infrared remotes)

The NEC protocol sends a fixed pulse and then a short gap (0.56 ms) for 0 or a long gap (1.69 ms) for 1. Measure the gaps with a timer capture and compare them with a threshold in the middle.

<!-- code: bbm_codec.h bbm_pulse_distance_decode -->
```c
static inline uint32_t bbm_pulse_distance_decode(const uint16_t *gap_us, unsigned nbits, uint16_t threshold_us)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < nbits && i < 32; i++)
        if (gap_us[i] > threshold_us) v |= BBM_BIT32(i);
    return v;
}
```

In the 32 bits, the address and the command are each followed by their complement. Check with `(uint8_t)(command ^ inverse) == 0xFF`. (The extended variant uses 16 address bits without a complement.)
