# 7. Framing: where does a message start?

Header: [`bbm_frame.h`](../include/bbm/bbm_frame.h)

A UART delivers bytes, not messages. If the receiver starts in mid-message, or one byte is lost, it must find the next message on its own. Framing solves this.

## 7.1 The choices

| Method | Overhead for n bytes | Finds the next frame after an error | Used by |
|---|---|---|---|
| Length field | 1–2 bytes | Badly: a wrong length swallows the following frames | many home-made protocols |
| Pause on the line | time | Yes, but needs exact timing | Modbus RTU (3.5 characters) |
| Escape bytes | 1 byte up to n + 1 | At the next END byte | SLIP, PPP |
| **COBS** | 2 bytes + 1 per 254 | At the next 0x00 | many modern UART and USB protocols |
| Bit stuffing | up to 20 % (HDLC) | At the next flag | HDLC, USB, CAN: done in hardware |

**Decision.** For your own UART protocol use COBS with a CRC inside. The overhead is small and *known in advance*, so buffers can have a fixed size. A 0x00 on the line always means "end of frame", in every state.

If you must use a length field, add a start marker, check the length against the maximum before using it, protect it with the CRC, and drop a frame that is not complete after a timeout.

## 7.2 COBS

**Idea.** Remove every 0x00 from the data, so that 0x00 can be the delimiter. Each zero is replaced by the distance to the *next* zero, like a linked list.

```
data          11 22 00 33
with an end   11 22 00 33 (00)          imagine a zero at the end
encoded    03 11 22 02 33               03: next zero is 3 bytes ahead
           ^---------^  ^               02: next zero is 2 bytes ahead
sent       03 11 22 02 33 00            the real delimiter
```

A distance fits in one byte only up to 254 data bytes. The code `FF` means "254 bytes follow, and there was *no* zero after them".

**Algorithm.** The encoder keeps the position of the current code byte open and fills it in when the block ends.

<!-- code: bbm_frame.h bbm_cobs_encode -->
```c
static inline size_t bbm_cobs_encode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t  code_at = 0; /* where the current block's code byte goes */
    size_t  out     = 1;
    uint8_t code    = 1; /* distance to the next zero */
    if (cap == 0) return BBM_FRAME_ERROR;
    for (size_t i = 0; i < len; i++) {
        if (src[i] != 0) {
            if (out >= cap) return BBM_FRAME_ERROR;
            dst[out++] = src[i];
            code++;
        }
        /* Close the block at a zero, or when full and more data follows. */
        if (src[i] == 0 || (code == 0xFF && i + 1 < len)) {
            if (out >= cap) return BBM_FRAME_ERROR;
            dst[code_at] = code;
            code_at = out++;
            code = 1;
        }
    }
    dst[code_at] = code;
    return out;
}
```

**Decision.** `i + 1 < len` avoids an extra empty block when the data ends exactly after 254 non-zero bytes. Both forms can be decoded, but this one matches the published examples and never needs more than `BBM_COBS_MAX(n)` bytes.

The decoder follows the chain. It checks every distance against the remaining input, because the distance comes from the wire:

<!-- code: bbm_frame.h bbm_cobs_decode -->
```c
static inline size_t bbm_cobs_decode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0, i = 0;
    while (i < len) {
        uint8_t code = src[i++];
        if (code == 0 || (size_t)(code - 1u) > len - i) return BBM_FRAME_ERROR;
        for (uint8_t k = 1; k < code; k++) {
            if (src[i] == 0 || out >= cap) return BBM_FRAME_ERROR;
            dst[out++] = src[i++];
        }
        if (code != 0xFF && i < len) { /* a zero was here, except at the very end */
            if (out >= cap) return BBM_FRAME_ERROR;
            dst[out++] = 0;
        }
    }
    return out;
}
```

It never writes a byte it has not read yet, so decoding in place (`dst == src`) is safe and saves a buffer.

[`examples/uart_link.c`](../examples/uart_link.c) shows the complete path: pack, CRC, COBS, receive interrupt, ring buffer, decode. It starts in the middle of a frame and gets back in step by itself.

## 7.3 SLIP and escape bytes

**Idea.** The END byte `C0` closes the frame. If the data contains `C0`, send `DB DC` instead, and for `DB` send `DB DD`.

<!-- code: bbm_frame.h bbm_slip_encode -->
```c
static inline size_t bbm_slip_encode(uint8_t *dst, size_t cap, const uint8_t *src, size_t len)
{
    size_t out = 0;
    for (size_t i = 0; i < len; i++) {
        bool escape = src[i] == BBM_SLIP_END || src[i] == BBM_SLIP_ESC;
        if (cap - out < (escape ? 2u : 1u)) return BBM_FRAME_ERROR;
        if (escape) {
            dst[out++] = BBM_SLIP_ESC;
            dst[out++] = src[i] == BBM_SLIP_END ? BBM_SLIP_ESC_END : BBM_SLIP_ESC_ESC;
        } else {
            dst[out++] = src[i];
        }
    }
    if (out >= cap) return BBM_FRAME_ERROR;
    dst[out++] = BBM_SLIP_END;
    return out;
}
```

PPP and HDLC in byte mode work the same way with the values `7E` (flag), `7D` (escape), and the escaped byte sent as `byte ^ 0x20`.

The receiver is a small state machine that takes one byte at a time, so it fits in an interrupt:

<!-- code: bbm_frame.h bbm_slip_rx_t bbm_slip_rx_push -->
```c
typedef struct { uint8_t *buf; size_t cap; size_t len; bool escaped; bool bad; } bbm_slip_rx_t;

static inline size_t bbm_slip_rx_push(bbm_slip_rx_t *rx, uint8_t byte)
{
    if (byte == BBM_SLIP_END) {
        size_t n = rx->bad || rx->escaped ? 0 : rx->len;
        rx->len = 0;
        rx->escaped = false;
        rx->bad = false;
        return n;
    }
    if (rx->escaped) {
        rx->escaped = false;
        if (byte == BBM_SLIP_ESC_END)      byte = BBM_SLIP_END;
        else if (byte == BBM_SLIP_ESC_ESC) byte = BBM_SLIP_ESC;
        else                               rx->bad = true;
    } else if (byte == BBM_SLIP_ESC) {
        rx->escaped = true;
        return 0;
    }
    if (rx->len < rx->cap) rx->buf[rx->len++] = byte;
    else                   rx->bad = true;
    return 0;
}
```

**Watch out.** A frame that is too long must be dropped up to its END byte. Clearing the buffer immediately would make the rest of the long frame look like a new one. That is the job of the `bad` flag.

**Compared with COBS.** SLIP is easier to read in a logic analyser. In the worst case it doubles the size, and the worst case depends on the data.

## 7.4 Bit stuffing

**Problem.** Synchronous links have no byte boundaries, and the receiver recovers its clock from edges. Long runs without an edge must be broken up, and the flag `01111110` must not appear in the data.

| Protocol | Rule | Bit order |
|---|---|---|
| HDLC | after five 1s insert a 0 | LSB first |
| USB | after six 1s insert a 0 | LSB first |
| CAN | after five *equal* bits insert the opposite bit | MSB first |

**Watch out for CAN.** The inserted bit counts as the first bit of the next run. `00000 0000...` becomes `00000 1 0000...`, and after `00000 1` four more 1s in the data already trigger the next stuffed bit.

**Decision.** One function and a rule struct cover all three. The controller hardware normally does this. You need it in software for bit-banged links, for calculating exact CAN frame lengths, and for decoding a logic analyser capture.

<!-- code: bbm_frame.h bbm_stuff_rule_t bbm_stuff_bits bbm_unstuff_bits -->
```c
typedef struct { uint8_t run; bool ones_only; bbm_bit_order_t order; } bbm_stuff_rule_t;

static inline size_t bbm_stuff_bits(const bbm_stuff_rule_t *rule, uint8_t *dst, size_t dst_bytes,
                                    const uint8_t *src, size_t nbits)
{
    bbm_bitrd_t r = bbm_bitrd_init(src, (nbits + 7u) >> 3, rule->order);
    bbm_bitwr_t w = bbm_bitwr_init(dst, dst_bytes, rule->order);
    unsigned last = 2, count = 0; /* 2: no bit seen yet */
    while (nbits--) {
        unsigned bit = (unsigned)bbm_bitrd_get(&r, 1);
        count = bit == last ? count + 1 : 1;
        last  = bit;
        bbm_bitwr_put(&w, bit, 1);
        if (count == rule->run && (bit == 1 || !rule->ones_only)) {
            last  = bit ^ 1u;
            count = 1;
            bbm_bitwr_put(&w, last, 1);
        }
    }
    return w.ok ? w.pos : BBM_FRAME_ERROR;
}

static inline size_t bbm_unstuff_bits(const bbm_stuff_rule_t *rule, uint8_t *dst, size_t dst_bytes,
                                      const uint8_t *src, size_t nbits)
{
    bbm_bitrd_t r = bbm_bitrd_init(src, (nbits + 7u) >> 3, rule->order);
    bbm_bitwr_t w = bbm_bitwr_init(dst, dst_bytes, rule->order);
    unsigned last = 2, count = 0;
    while (nbits--) {
        unsigned bit = (unsigned)bbm_bitrd_get(&r, 1);
        if (count == rule->run && (last == 1 || !rule->ones_only)) {
            if (bit == last) return BBM_FRAME_ERROR; /* stuff error, or a flag/abort */
            last  = bit;
            count = 1;
            continue; /* drop the stuffed bit */
        }
        count = bit == last ? count + 1 : 1;
        last  = bit;
        bbm_bitwr_put(&w, bit, 1);
    }
    return w.ok ? w.pos : BBM_FRAME_ERROR;
}
```

A sixth equal bit is an error by definition. HDLC uses exactly this for its flag and abort sequences.
