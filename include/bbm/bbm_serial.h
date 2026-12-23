/* bbm_serial.h - varint, Protocol Buffers wire format, CBOR.
 *
 * Built on the byte cursors, so the same rule holds: check ok at the end.
 */
#ifndef BBM_SERIAL_H
#define BBM_SERIAL_H

#include "bbm_codec.h"
#include "bbm_pack.h"

/* ---- varint (LEB128): 7 bits per byte, low group first, bit 7 = "more" ---- */

static inline void bbm_wr_varint(bbm_wr_t *w, uint64_t v)
{
    while (v > 0x7F) {
        bbm_wr_u8(w, (uint8_t)(v | 0x80u));
        v >>= 7;
    }
    bbm_wr_u8(w, (uint8_t)v);
}

/* Fails on truncated input and on values over 64 bits. */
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

/* ---- Protocol Buffers ------------------------------------------------------ */

typedef enum { BBM_PB_VARINT = 0, BBM_PB_I64 = 1, BBM_PB_LEN = 2, BBM_PB_I32 = 5 } bbm_pb_wire_t;

static inline void bbm_pb_wr_key(bbm_wr_t *w, uint32_t field, bbm_pb_wire_t wire)
{
    bbm_wr_varint(w, ((uint64_t)field << 3) | (uint32_t)wire);
}

/* uint32, uint64, bool, enum. For int32/int64 pass (uint64_t)(int64_t)v. */
static inline void bbm_pb_wr_uint(bbm_wr_t *w, uint32_t field, uint64_t v)
{
    bbm_pb_wr_key(w, field, BBM_PB_VARINT);
    bbm_wr_varint(w, v);
}

/* sint32, sint64: zigzag keeps small negative numbers short. */
static inline void bbm_pb_wr_sint(bbm_wr_t *w, uint32_t field, int64_t v)
{
    bbm_pb_wr_uint(w, field, bbm_zigzag_encode(v));
}

static inline void bbm_pb_wr_float(bbm_wr_t *w, uint32_t field, float f)
{
    bbm_pb_wr_key(w, field, BBM_PB_I32);
    bbm_wr_le32(w, bbm_f32_to_bits(f));
}

/* bytes, string, an embedded message, or a packed array. */
static inline void bbm_pb_wr_bytes(bbm_wr_t *w, uint32_t field, const void *data, size_t n)
{
    bbm_pb_wr_key(w, field, BBM_PB_LEN);
    bbm_wr_varint(w, n);
    bbm_wr_bytes(w, data, n);
}

/* value holds the varint, I32 or I64 content; bytes is set for LEN fields. */
typedef struct { uint32_t field; bbm_pb_wire_t wire; uint64_t value; bbm_rd_t bytes; } bbm_pb_field_t;

/* Next field, known or not: the caller ignores numbers it does not know.
 * False at the end or on an error; r->ok tells the two apart. */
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

/* ---- CBOR (RFC 8949), definite lengths only -------------------------------- */

typedef enum {
    BBM_CBOR_UINT = 0, BBM_CBOR_NEGINT = 1, BBM_CBOR_BYTES = 2, BBM_CBOR_TEXT = 3,
    BBM_CBOR_ARRAY = 4, BBM_CBOR_MAP = 5, BBM_CBOR_TAG = 6, BBM_CBOR_SIMPLE = 7
} bbm_cbor_type_t;

/* Every item starts with 3 bits type and 5 bits "info". Info is the argument
 * itself up to 23, or says that 1, 2, 4 or 8 bytes follow. */
static inline void bbm_cbor_wr_head(bbm_wr_t *w, bbm_cbor_type_t type, uint64_t arg)
{
    uint8_t top = (uint8_t)((unsigned)type << 5);
    if (arg < 24)               { bbm_wr_u8(w, (uint8_t)(top | arg)); }
    else if (arg <= UINT8_MAX)  { bbm_wr_u8(w, top | 24u); bbm_wr_u8(w, (uint8_t)arg); }
    else if (arg <= UINT16_MAX) { bbm_wr_u8(w, top | 25u); bbm_wr_be16(w, (uint16_t)arg); }
    else if (arg <= UINT32_MAX) { bbm_wr_u8(w, top | 26u); bbm_wr_be32(w, (uint32_t)arg); }
    else                        { bbm_wr_u8(w, top | 27u); bbm_wr_be64(w, arg); }
}

static inline void bbm_cbor_wr_int(bbm_wr_t *w, int64_t v)
{
    if (v >= 0) bbm_cbor_wr_head(w, BBM_CBOR_UINT, (uint64_t)v);
    else        bbm_cbor_wr_head(w, BBM_CBOR_NEGINT, ~(uint64_t)v); /* -1 - v */
}

static inline void bbm_cbor_wr_bytes(bbm_wr_t *w, const void *data, size_t n)
{
    bbm_cbor_wr_head(w, BBM_CBOR_BYTES, n);
    bbm_wr_bytes(w, data, n);
}

static inline void bbm_cbor_wr_text(bbm_wr_t *w, const char *text)
{
    size_t n = strlen(text);
    bbm_cbor_wr_head(w, BBM_CBOR_TEXT, n);
    bbm_wr_bytes(w, text, n);
}

/* Follow with n items, or with n key/value pairs. */
static inline void bbm_cbor_wr_array(bbm_wr_t *w, size_t n) { bbm_cbor_wr_head(w, BBM_CBOR_ARRAY, n); }
static inline void bbm_cbor_wr_map(bbm_wr_t *w, size_t n)   { bbm_cbor_wr_head(w, BBM_CBOR_MAP, n); }
static inline void bbm_cbor_wr_bool(bbm_wr_t *w, bool v)    { bbm_wr_u8(w, v ? 0xF5 : 0xF4); }
static inline void bbm_cbor_wr_null(bbm_wr_t *w)            { bbm_wr_u8(w, 0xF6); }

static inline void bbm_cbor_wr_float(bbm_wr_t *w, float f)
{
    bbm_wr_u8(w, 0xFA);
    bbm_wr_be32(w, bbm_f32_to_bits(f));
}

/* arg: the integer, the length, the number of items or pairs, the tag, the
 * simple value (20 false, 21 true, 22 null), or the float bits when info is
 * 25, 26 or 27. A NEGINT means -1 - arg. bytes is set for BYTES and TEXT. */
typedef struct { bbm_cbor_type_t type; uint8_t info; uint64_t arg; bbm_rd_t bytes; } bbm_cbor_item_t;

/* Reads one head, plus the content of a byte or text string. Items inside
 * arrays and maps come from the following calls. */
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

#endif /* BBM_SERIAL_H */
