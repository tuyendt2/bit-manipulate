#include "check.h"
#include "bbm_serial.h"

static uint8_t buf[256];
#define IS(w, bytes) ((w).ok && (w).pos == sizeof(bytes) - 1 && memcmp(buf, bytes, sizeof(bytes) - 1) == 0)
#define NEW() bbm_wr_init(buf, sizeof buf)

int main(void)
{
    /* Cursor: each width, exact fit, overrun is sticky and writes nothing. */
    bbm_wr_t w = bbm_wr_init(buf, 36);
    bbm_wr_u8(&w, 0x01); bbm_wr_be16(&w, 0x0203); bbm_wr_be24(&w, 0x040506); bbm_wr_be32(&w, 0x0708090A);
    bbm_wr_be64(&w, UINT64_C(0x0B0C0D0E0F101112)); bbm_wr_le16(&w, 0x1413); bbm_wr_le24(&w, 0x171615);
    bbm_wr_le32(&w, 0x1B1A1918); bbm_wr_le64(&w, UINT64_C(0x232221201F1E1D1C)); bbm_wr_bytes(&w, "\x24", 1);
    CHECK(w.ok && w.pos == 36);
    for (unsigned i = 0; i < 36; i++) CHECK(buf[i] == i + 1);
    buf[36] = 0xEE;
    bbm_wr_u8(&w, 0x55);
    CHECK(!w.ok && buf[36] == 0xEE && bbm_wr_reserve(&w, 0) == NULL);

    bbm_rd_t r = bbm_rd_init(buf, 36);
    CHECK(bbm_rd_u8(&r) == 0x01 && bbm_rd_be16(&r) == 0x0203 && bbm_rd_be24(&r) == 0x040506);
    CHECK(bbm_rd_be32(&r) == 0x0708090A && bbm_rd_be64(&r) == UINT64_C(0x0B0C0D0E0F101112));
    CHECK(bbm_rd_le16(&r) == 0x1413 && bbm_rd_le24(&r) == 0x171615 && bbm_rd_le32(&r) == 0x1B1A1918);
    CHECK(bbm_rd_le64(&r) == UINT64_C(0x232221201F1E1D1C) && bbm_rd_left(&r) == 1 && r.ok);
    CHECK(bbm_rd_be16(&r) == 0 && !r.ok && bbm_rd_u8(&r) == 0 && bbm_rd_left(&r) == 0);
    r = bbm_rd_init(buf, 4);
    CHECK(bbm_rd_take(&r, SIZE_MAX) == NULL && !r.ok); /* no wrap-around in the bound check */

    uint8_t copy[3] = { 9, 9, 9 };
    r = bbm_rd_init(buf, 4);
    bbm_rd_bytes(&r, copy, 3);
    CHECK(r.ok && copy[0] == 1 && copy[2] == 3);
    bbm_rd_bytes(&r, copy, 2);
    CHECK(!r.ok && copy[0] == 1); /* one byte left: nothing copied */

    /* TLV: good list, then truncated value. */
    uint8_t type;
    bbm_rd_t val;
    w = NEW();
    bbm_wr_tlv(&w, 1, "\x12\x34", 2);
    bbm_wr_tlv(&w, 9, NULL, 0);
    CHECK(IS(w, "\x01\x02\x12\x34\x09\x00"));
    r = bbm_rd_init(buf, w.pos);
    CHECK(bbm_rd_tlv(&r, &type, &val) && type == 1 && bbm_rd_be16(&val) == 0x1234);
    CHECK(bbm_rd_tlv(&r, &type, &val) && type == 9 && val.len == 0);
    CHECK(!bbm_rd_tlv(&r, &type, &val) && r.ok);
    r = bbm_rd_init(buf, 3);
    CHECK(!bbm_rd_tlv(&r, &type, &val) && !r.ok);

    /* Varint. */
    w = NEW(); bbm_wr_varint(&w, 300); CHECK(IS(w, "\xAC\x02"));
    w = NEW(); bbm_wr_varint(&w, 0);   CHECK(IS(w, "\x00"));
    w = NEW(); bbm_wr_varint(&w, 127); CHECK(IS(w, "\x7F"));
    w = NEW(); bbm_wr_varint(&w, 128); CHECK(IS(w, "\x80\x01"));
    w = NEW(); bbm_wr_varint(&w, UINT64_MAX);
    CHECK(IS(w, "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01"));
    buf[9] = 0x02; /* bit 64 */
    r = bbm_rd_init(buf, 10); bbm_rd_varint(&r); CHECK(!r.ok);
    memset(buf, 0x80, 12);
    r = bbm_rd_init(buf, 12); bbm_rd_varint(&r); CHECK(!r.ok);
    r = bbm_rd_init(buf, 3);  bbm_rd_varint(&r); CHECK(!r.ok);
    for (int i = 0; i < 5000; i++) {
        uint64_t v = rng64() >> rng_below(64);
        w = NEW(); bbm_wr_varint(&w, v);
        r = bbm_rd_init(buf, w.pos);
        CHECK(bbm_rd_varint(&r) == v && r.ok && r.pos == w.pos);
    }

    /* Protocol Buffers: examples from the encoding guide. */
    w = NEW(); bbm_pb_wr_uint(&w, 1, 150);             CHECK(IS(w, "\x08\x96\x01"));
    w = NEW(); bbm_pb_wr_bytes(&w, 2, "testing", 7);   CHECK(IS(w, "\x12\x07testing"));
    w = NEW(); bbm_pb_wr_uint(&w, 1, (uint64_t)INT64_C(-2));
    CHECK(IS(w, "\x08\xFE\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01"));
    w = NEW(); bbm_pb_wr_sint(&w, 3, -2); bbm_pb_wr_float(&w, 4, 1.0f); bbm_pb_wr_bytes(&w, 200, "ab", 2);
    bbm_pb_wr_key(&w, 6, BBM_PB_I64); bbm_wr_le64(&w, 7);
    bbm_pb_field_t f;
    r = bbm_rd_init(buf, w.pos);
    CHECK(bbm_pb_next(&r, &f) && f.field == 3 && f.wire == BBM_PB_VARINT && bbm_zigzag_decode(f.value) == -2);
    CHECK(bbm_pb_next(&r, &f) && f.field == 4 && f.wire == BBM_PB_I32 && bbm_f32_from_bits((uint32_t)f.value) == 1.0f);
    CHECK(bbm_pb_next(&r, &f) && f.field == 200 && f.bytes.len == 2 && f.bytes.buf[1] == 'b');
    CHECK(bbm_pb_next(&r, &f) && f.field == 6 && f.value == 7);
    CHECK(!bbm_pb_next(&r, &f) && r.ok);
    w = NEW(); bbm_pb_wr_uint(&w, 0x1FFFFFFF, 1); /* largest field number */
    r = bbm_rd_init(buf, w.pos);
    CHECK(bbm_pb_next(&r, &f) && f.field == 0x1FFFFFFF);
    w = NEW(); bbm_pb_wr_uint(&w, 0x20000000, 1);
    r = bbm_rd_init(buf, w.pos);
    CHECK(!bbm_pb_next(&r, &f) && !r.ok);
#define PB_BAD(bytes) (r = bbm_rd_init((const uint8_t *)bytes, sizeof(bytes) - 1), !bbm_pb_next(&r, &f) && !r.ok)
    CHECK(PB_BAD("\x00\x01"));     /* field 0 */
    CHECK(PB_BAD("\x0B"));         /* old group */
    CHECK(PB_BAD("\x12\x05" "ab")); /* length beyond the end */
    CHECK(PB_BAD("\x12\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF\x01")); /* length 2^64 - 1 */

    /* CBOR: RFC 8949 appendix A. */
#define CB(call, bytes) do { w = NEW(); call; CHECK(IS(w, bytes)); } while (0)
    CB(bbm_cbor_wr_int(&w, 0), "\x00");
    CB(bbm_cbor_wr_int(&w, 23), "\x17");
    CB(bbm_cbor_wr_int(&w, 24), "\x18\x18");
    CB(bbm_cbor_wr_int(&w, 1000), "\x19\x03\xE8");
    CB(bbm_cbor_wr_int(&w, 1000000), "\x1A\x00\x0F\x42\x40");
    CB(bbm_cbor_wr_int(&w, INT64_C(1000000000000)), "\x1B\x00\x00\x00\xE8\xD4\xA5\x10\x00");
    CB(bbm_cbor_wr_int(&w, 255), "\x18\xFF"); /* always the shortest form */
    CB(bbm_cbor_wr_int(&w, 256), "\x19\x01\x00");
    CB(bbm_cbor_wr_int(&w, 65535), "\x19\xFF\xFF");
    CB(bbm_cbor_wr_int(&w, 65536), "\x1A\x00\x01\x00\x00");
    CB(bbm_cbor_wr_int(&w, INT64_C(4294967295)), "\x1A\xFF\xFF\xFF\xFF");
    CB(bbm_cbor_wr_int(&w, INT64_C(4294967296)), "\x1B\x00\x00\x00\x01\x00\x00\x00\x00");
    CB(bbm_cbor_wr_int(&w, -1), "\x20");
    CB(bbm_cbor_wr_int(&w, -1000), "\x39\x03\xE7");
    CB(bbm_cbor_wr_float(&w, 100000.0f), "\xFA\x47\xC3\x50\x00");
    CB(bbm_cbor_wr_bytes(&w, "\1\2\3\4", 4), "\x44\1\2\3\4");
    CB(bbm_cbor_wr_text(&w, "IETF"), "\x64IETF");
    CB(bbm_cbor_wr_bool(&w, false), "\xF4");
    CB(bbm_cbor_wr_null(&w), "\xF6");
    w = NEW(); /* {"a": 1, "b": [2, 3]} */
    bbm_cbor_wr_map(&w, 2);
    bbm_cbor_wr_text(&w, "a"); bbm_cbor_wr_int(&w, 1);
    bbm_cbor_wr_text(&w, "b"); bbm_cbor_wr_array(&w, 2); bbm_cbor_wr_int(&w, 2); bbm_cbor_wr_int(&w, 3);
    CHECK(IS(w, "\xA2\x61\x61\x01\x61\x62\x82\x02\x03"));
    bbm_cbor_item_t it;
    r = bbm_rd_init(buf, w.pos);
    CHECK(bbm_cbor_next(&r, &it) && it.type == BBM_CBOR_MAP && it.arg == 2);
    CHECK(bbm_cbor_next(&r, &it) && it.type == BBM_CBOR_TEXT && it.bytes.len == 1 && it.bytes.buf[0] == 'a');
    CHECK(bbm_cbor_next(&r, &it) && it.type == BBM_CBOR_UINT && it.arg == 1);
    CHECK(bbm_cbor_next(&r, &it) && bbm_cbor_next(&r, &it) && it.type == BBM_CBOR_ARRAY);
    CHECK(bbm_cbor_next(&r, &it) && bbm_cbor_next(&r, &it) && it.arg == 3 && !bbm_cbor_next(&r, &it) && r.ok);
    r = bbm_rd_init((const uint8_t *)"\x9F", 1);         CHECK(!bbm_cbor_next(&r, &it) && !r.ok);
    r = bbm_rd_init((const uint8_t *)"\x62" "a", 2);     CHECK(!bbm_cbor_next(&r, &it) && !r.ok);
    r = bbm_rd_init((const uint8_t *)"\x19\x03", 2);     CHECK(!bbm_cbor_next(&r, &it) && !r.ok);
    r = bbm_rd_init((const uint8_t *)"\x5B\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF", 9);
    CHECK(!bbm_cbor_next(&r, &it) && !r.ok);

    /* Random bytes: parsers must end, inside the buffer. */
    for (int i = 0; i < 20000; i++) {
        size_t n = rng_below(40);
        rng_fill(buf, n);
        r = bbm_rd_init(buf, n); while (bbm_pb_next(&r, &f)) CHECK(r.pos <= n);
        r = bbm_rd_init(buf, n); while (bbm_cbor_next(&r, &it)) CHECK(r.pos <= n);
        r = bbm_rd_init(buf, n); while (bbm_rd_tlv(&r, &type, &val)) CHECK(r.pos <= n);
    }
    return check_report("serial");
}
