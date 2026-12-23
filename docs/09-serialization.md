# 9. Serialization and deserialization

Headers: [`bbm_pack.h`](../include/bbm/bbm_pack.h), [`bbm_serial.h`](../include/bbm/bbm_serial.h)

Serialization turns a struct in memory into a defined sequence of bytes. Deserialization is the way back, with input you cannot trust.

## 9.1 Why not `memcpy` the struct?

```c
struct sample { uint8_t id; uint32_t value; };
send((uint8_t *)&s, sizeof s);
```

This sends the compiler's private layout: 8 bytes instead of 5 on a 32-bit CPU, with 3 padding bytes that may contain old memory content, in the byte order of the sender. A new compiler option or a new member changes the format without any warning.

`__attribute__((packed))` removes the padding, but not the byte order problem. It also makes members unaligned, and a pointer to such a member can crash on a Cortex-M0.

**Decision.** Write each member in a defined order and size. It is one line per member, and that code is the documentation of the format. A raw struct is fine only between two parts of the *same* firmware build, for example in RAM kept over a reset.

## 9.2 The byte cursor

**Problem.** Hand-written packing repeats three things in every line: the offset, the conversion and the bounds check. Errors hide in the offsets, and the bounds checks are usually missing.

```c
buf[5] = v >> 8; buf[6] = v; /* insert a field before this one and every index changes */
```

**Decisions.**

- A *cursor* keeps the position.
- One function checks the write bound and one checks the read bound. Everything else goes through them.
- *Sticky error*: after a failure all further calls do nothing (reads return 0), so you check `ok` once.

<!-- code: bbm_pack.h bbm_wr_t bbm_rd_t bbm_wr_reserve bbm_rd_take -->
```c
typedef struct { uint8_t *buf;       size_t cap; size_t pos; bool ok; } bbm_wr_t;
typedef struct { const uint8_t *buf; size_t len; size_t pos; bool ok; } bbm_rd_t;

static inline uint8_t *bbm_wr_reserve(bbm_wr_t *w, size_t n)
{
    if (!w->ok || n > w->cap - w->pos) { /* not pos + n > cap: that can wrap */
        w->ok = false;
        return NULL;
    }
    uint8_t *p = w->buf + w->pos;
    w->pos += n;
    return p;
}

static inline const uint8_t *bbm_rd_take(bbm_rd_t *r, size_t n)
{
    if (!r->ok || n > r->len - r->pos) {
        r->ok = false;
        return NULL;
    }
    const uint8_t *p = r->buf + r->pos;
    r->pos += n;
    return p;
}
```

The check is `n > cap - pos`, not `pos + n > cap`. If `n` comes from the wire and is huge, `pos + n` can wrap around and pass the test. `cap - pos` cannot wrap, because `pos` never exceeds `cap`.

All typed functions are one line, for example:

<!-- code: bbm_pack.h bbm_wr_be32 bbm_rd_be32 -->
```c
static inline void bbm_wr_be32(bbm_wr_t *w, uint32_t v)  { uint8_t *p = bbm_wr_reserve(w, 4); if (p) bbm_store_be32(p, v); }
static inline uint32_t bbm_rd_be32(bbm_rd_t *r) { const uint8_t *p = bbm_rd_take(r, 4); return p ? bbm_load_be32(p) : 0; }
```

A pair of functions per message:

```c
uint8_t  buf[16];
bbm_wr_t w = bbm_wr_init(buf, sizeof buf);
bbm_wr_u8(&w, 7);                       /* id              */
uint8_t *length = bbm_wr_reserve(&w, 1); /* filled in later */
size_t   start = w.pos;
bbm_wr_be32(&w, 100000);
bbm_wr_le16(&w, 0x1234);
if (w.ok) *length = (uint8_t)(w.pos - start);
assert(w.ok && w.pos == 8 && buf[1] == 6);

bbm_rd_t r = bbm_rd_init(buf, w.pos);
uint8_t  id = bbm_rd_u8(&r);
size_t   n  = bbm_rd_u8(&r);
uint32_t a  = bbm_rd_be32(&r);
uint16_t b  = bbm_rd_le16(&r);
assert(r.ok && id == 7 && n == 6 && a == 100000 && b == 0x1234);
```

**Watch out.** Check `ok` *before* you use the values, and then check the ranges. `ok` says "the bytes were there", not "the value makes sense".

## 9.3 Choosing a format

The same record (id 1234, temperature −5.7 °C, humidity 45.6 %, alarm on) in six formats, from [`examples/serialize_compare.c`](../examples/serialize_compare.c):

| Format | Bytes | Receiver must know | Unknown fields | Choose it for |
|---|---|---|---|---|
| `memcpy` of the struct | 16 | compiler and CPU | – | never between devices |
| Fixed layout | 7 | the complete layout | impossible | small, stable messages; CAN, registers |
| Bit-packed | 5 | the complete layout | impossible | LoRa, Bluetooth advertising |
| TLV | 15 | meaning of each type | can be skipped | settings, bootloaders, smart cards |
| Protocol Buffers | 10 | the `.proto` file | can be skipped | device to cloud, many languages |
| CBOR | 28, or 14 with integer keys¹ | nothing | can be skipped | JSON-like data, CoAP, COSE |

¹ 1, 2, 3, 4 instead of `"id"`, `"temp"`, `"hum"`, `"alarm"`. The receiver must then know what the numbers mean.

**Decision guide.** Both sides are always updated together: fixed layout. Versions in the field will differ: TLV or Protocol Buffers. Other people must read it without your documentation: CBOR.

## 9.4 TLV: type, length, value

The length allows a receiver to skip a type it does not know. That is the whole idea, and it is what makes old devices work with new messages.

<!-- code: bbm_pack.h bbm_wr_tlv bbm_rd_tlv -->
```c
static inline void bbm_wr_tlv(bbm_wr_t *w, uint8_t type, const void *val, uint8_t len)
{
    bbm_wr_u8(w, type);
    bbm_wr_u8(w, len);
    bbm_wr_bytes(w, val, len);
}

static inline bool bbm_rd_tlv(bbm_rd_t *r, uint8_t *type, bbm_rd_t *val)
{
    if (bbm_rd_left(r) == 0) return false;
    *type = bbm_rd_u8(r);
    size_t         n = bbm_rd_u8(r);
    const uint8_t *p = bbm_rd_take(r, n);
    if (!p) return false;
    *val = bbm_rd_init(p, n);
    return true;
}
```

**Decision.** `bbm_rd_tlv` returns the value as a *new reader limited to that value*. Reading too much inside one element fails there, and cannot run into the next element. Nested TLV works by using the same function on the inner reader.

```c
const uint8_t msg[] = { 0x01, 0x02, 0x04, 0xD2, 0x7F, 0x01, 0xAA, 0x02, 0x01, 0x05 };
bbm_rd_t r = bbm_rd_init(msg, sizeof msg), val;
uint8_t  type;
uint32_t id = 0, mode = 0;
while (bbm_rd_tlv(&r, &type, &val)) {
    switch (type) {
    case 1:  id = bbm_rd_be16(&val); break;
    case 2:  mode = bbm_rd_u8(&val); break;
    default: break;                       /* type 0x7F: from the future, skipped */
    }
    if (!val.ok) { r.ok = false; break; } /* element shorter than expected */
}
assert(r.ok && id == 1234 && mode == 5);
```

ASN.1 BER/DER (smart cards, certificates) is also TLV, with multi-byte types and lengths. Use an existing library for that.

## 9.5 Varint and zigzag

**Problem.** A counter needs 32 bits but is usually below 100. **Idea:** 7 bits per byte, low group first. The top bit says "more follows".

```
300 = 10 0101100   ->   1 0101100   0 0000010   =   AC 02
```

<!-- code: bbm_serial.h bbm_wr_varint bbm_rd_varint -->
```c
static inline void bbm_wr_varint(bbm_wr_t *w, uint64_t v)
{
    while (v > 0x7F) {
        bbm_wr_u8(w, (uint8_t)(v | 0x80u));
        v >>= 7;
    }
    bbm_wr_u8(w, (uint8_t)v);
}

static inline uint64_t bbm_rd_varint(bbm_rd_t *r)
{
    uint64_t v = 0;
    for (unsigned shift = 0; shift < 70; shift += 7) {
        uint8_t b = bbm_rd_u8(r);
        if (!r->ok) return 0;
        if (shift == 63 && b > 1) break; /* would need bit 64 */
        v |= (uint64_t)(b & 0x7Fu) << shift;
        if (b < 0x80) return v;
    }
    r->ok = false;
    return 0;
}
```

**Decision.** The reader stops after 10 bytes and rejects bits beyond 64. Without the limit, a run of `0x80` bytes gives a shift by more than 63, which is undefined.

Negative numbers have their high bits set, so −1 would need 10 bytes. *Zigzag* sorts numbers by magnitude first: 0, −1, 1, −2, 2 become 0, 1, 2, 3, 4.

<!-- code: bbm_codec.h bbm_zigzag_encode bbm_zigzag_decode -->
```c
static inline uint64_t bbm_zigzag_encode(int64_t v)
{
    return ((uint64_t)v << 1) ^ (v < 0 ? UINT64_MAX : 0u);
}

static inline int64_t bbm_zigzag_decode(uint64_t u)
{
    return bbm_u64_to_i64((u >> 1) ^ (0u - (u & 1u)));
}
```

## 9.6 Protocol Buffers wire format

Each field is a varint key, `field_number << 3 | wire_type`, followed by the content:

| Wire type | Content | `.proto` types |
|---|---|---|
| 0 | varint | int32, uint32, bool, enum; sint32 with zigzag |
| 1 | 8 bytes little-endian | fixed64, double |
| 2 | varint length + bytes | string, bytes, embedded message, packed array |
| 5 | 4 bytes little-endian | fixed32, float |

<!-- code: bbm_serial.h bbm_pb_wr_key bbm_pb_wr_uint bbm_pb_wr_sint bbm_pb_wr_bytes bbm_pb_next -->
```c
static inline void bbm_pb_wr_key(bbm_wr_t *w, uint32_t field, bbm_pb_wire_t wire)
{
    bbm_wr_varint(w, ((uint64_t)field << 3) | (uint32_t)wire);
}

static inline void bbm_pb_wr_uint(bbm_wr_t *w, uint32_t field, uint64_t v)
{
    bbm_pb_wr_key(w, field, BBM_PB_VARINT);
    bbm_wr_varint(w, v);
}

static inline void bbm_pb_wr_sint(bbm_wr_t *w, uint32_t field, int64_t v)
{
    bbm_pb_wr_uint(w, field, bbm_zigzag_encode(v));
}

static inline void bbm_pb_wr_bytes(bbm_wr_t *w, uint32_t field, const void *data, size_t n)
{
    bbm_pb_wr_key(w, field, BBM_PB_LEN);
    bbm_wr_varint(w, n);
    bbm_wr_bytes(w, data, n);
}

static inline bool bbm_pb_next(bbm_rd_t *r, bbm_pb_field_t *f)
{
    if (bbm_rd_left(r) == 0) return false;
    uint64_t key = bbm_rd_varint(r);
    uint64_t num = key >> 3;
    if (num == 0 || num > 0x1FFFFFFFu) r->ok = false;
    f->field = (uint32_t)num;
    f->wire  = (bbm_pb_wire_t)(key & 7u);
    f->value = 0;
    f->bytes = bbm_rd_init(NULL, 0);
    switch (key & 7u) {
    case 0: f->value = bbm_rd_varint(r); break;
    case 1: f->value = bbm_rd_le64(r); break;
    case 5: f->value = bbm_rd_le32(r); break;
    case 2: {
        uint64_t       n = bbm_rd_varint(r);
        const uint8_t *p = NULL;
        if (n <= bbm_rd_left(r)) p = bbm_rd_take(r, (size_t)n); /* compare before narrowing */
        if (p) f->bytes = bbm_rd_init(p, (size_t)n);
        else   r->ok = false;
        break;
    }
    default: r->ok = false; break; /* 3 and 4 are the old groups, 6 and 7 do not exist */
    }
    return r->ok;
}
```

```c
/* message Reading { uint32 id = 1; sint32 temp = 2; string name = 3; } */
uint8_t  buf[32];
bbm_wr_t w = bbm_wr_init(buf, sizeof buf);
bbm_pb_wr_uint(&w, 1, 150);
bbm_pb_wr_sint(&w, 2, -57);
bbm_pb_wr_bytes(&w, 3, "hall", 4);
assert(w.ok && w.pos == 11);

bbm_rd_t       r = bbm_rd_init(buf, w.pos);
bbm_pb_field_t f;
uint32_t id = 0;
int32_t  temp = 0;
while (bbm_pb_next(&r, &f)) {
    if (f.field == 1 && f.wire == BBM_PB_VARINT) id = (uint32_t)f.value;
    if (f.field == 2 && f.wire == BBM_PB_VARINT) temp = (int32_t)bbm_zigzag_decode(f.value);
}
assert(r.ok && id == 150 && temp == -57);
```

**Rules that surprise people.** Fields may arrive in any order. If a field appears twice, the last one counts. Fields with the value 0 are normally not sent, so set defaults before the loop. An `int32` of −1 takes 10 bytes: use `sint32` for values that can be negative.

**Decision.** For one or two messages, these few functions are enough. For a larger `.proto` file, use nanopb, which generates the C code.

## 9.7 CBOR

CBOR (RFC 8949) is like JSON in binary form. Each item starts with 3 bits for the type and 5 bits for a small value or for the size of the number that follows.

```
19 03 E8     000 11001   type 0 (unsigned), 2 bytes follow: 1000
20           001 00000   type 1 (negative): -1 - 0 = -1
62 'i' 'd'   011 00010   type 3 (text), length 2
A4           101 00100   type 5 (map), 4 pairs follow
```

<!-- code: bbm_serial.h bbm_cbor_wr_head bbm_cbor_wr_int bbm_cbor_next -->
```c
static inline void bbm_cbor_wr_head(bbm_wr_t *w, bbm_cbor_type_t type, uint64_t arg)
{
    uint8_t top = (uint8_t)((unsigned)type << 5);
    if (arg < 24)               { bbm_wr_u8(w, (uint8_t)(top | arg)); }

static inline void bbm_cbor_wr_int(bbm_wr_t *w, int64_t v)
{
    if (v >= 0) bbm_cbor_wr_head(w, BBM_CBOR_UINT, (uint64_t)v);
    else        bbm_cbor_wr_head(w, BBM_CBOR_NEGINT, ~(uint64_t)v); /* -1 - v */
}

static inline bool bbm_cbor_next(bbm_rd_t *r, bbm_cbor_item_t *it)
{
    if (bbm_rd_left(r) == 0) return false;
    uint8_t head = bbm_rd_u8(r);
    it->type  = (bbm_cbor_type_t)(head >> 5);
    it->info  = head & 31u;
    it->arg   = it->info;
    it->bytes = bbm_rd_init(NULL, 0);
    switch (it->info) {
    case 24: it->arg = bbm_rd_u8(r); break;
    case 25: it->arg = bbm_rd_be16(r); break;
    case 26: it->arg = bbm_rd_be32(r); break;
    case 27: it->arg = bbm_rd_be64(r); break;
    case 28: case 29: case 30: case 31: r->ok = false; break; /* reserved, indefinite length */
    default: break;
    }
    if (r->ok && (it->type == BBM_CBOR_BYTES || it->type == BBM_CBOR_TEXT)) {
        const uint8_t *p = it->arg <= bbm_rd_left(r) ? bbm_rd_take(r, (size_t)it->arg) : NULL;
        if (p) it->bytes = bbm_rd_init(p, (size_t)it->arg);
        else   r->ok = false;
    }
    return r->ok;
}
```

CBOR stores a negative number as `-1 - v`. In two's complement that is simply `~v`, and on unsigned values it is defined for every input.

**Decision.** Items of "indefinite length" are rejected. They are rare in embedded protocols and need a parser with a stack. `bbm_cbor_next` returns one item at a time: for a map with 4 pairs, read 8 more items. Limit the nesting depth if you write a recursive parser, because an attacker can nest arrays until your stack overflows.

## 9.8 Formats that survive updates

- Send a version or message type in the first byte, from the first release on.
- Add new fields at the end, or with new type numbers. Never reuse an old number for something else.
- A receiver ignores what it does not know, and uses defaults for what is missing.
- Define for every field: size, sign, byte order, unit, scaling and the value for "not available".
- Prefer scaled integers (`temp` in 0.01 °C) to `float`: exact, smaller, easy to read in a hex dump.
- For data in flash, store version, length and CRC with it. Erased flash reads `0xFF`, so a version of `0xFF` means "never written".

## 9.9 Checklist for a deserializer

1. Check every length from the wire against the remaining data before using it.
2. Check counts before you use them as an array size or loop limit (`bbm_mul_size` for size calculations).
3. Check ranges and enum values.
4. Check that nothing is left over at the end, unless later versions may append data.
5. Change the program state only after the complete message is valid.
6. Feed it random bytes with AddressSanitizer on. The tests in this repository do that for every parser.
