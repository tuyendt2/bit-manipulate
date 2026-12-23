/* The same sensor record in six formats, with the size of each. */
#include <assert.h>
#include <stdio.h>
#include "bbm.h"

typedef struct {
    uint32_t id;       /* 1234               */
    int32_t  temp;     /* -57, in 0.1 degree */
    uint32_t humidity; /* 0..1000, in 0.1 %  */
    bool     alarm;
} record_t;

static void show(const char *name, const uint8_t *buf, size_t n)
{
    printf("%-9s %2u bytes:", name, (unsigned)n);
    for (size_t i = 0; i < n; i++) printf(" %02X", buf[i]);
    printf("\n");
}

int main(void)
{
    const record_t rec = { 1234, -57, 456, true };
    uint8_t  buf[64], tmp[4];
    bbm_wr_t w;

    memset(buf, 0, sizeof buf); /* memcpy of the struct: only for the same CPU and compiler */
    memcpy(buf, &rec, sizeof rec);
    show("struct", buf, sizeof rec);

    w = bbm_wr_init(buf, sizeof buf); /* fixed layout, both sides know it */
    bbm_wr_be16(&w, (uint16_t)rec.id);
    bbm_wr_be16(&w, (uint16_t)rec.temp);
    bbm_wr_be16(&w, (uint16_t)rec.humidity);
    bbm_wr_u8(&w, rec.alarm);
    assert(w.ok);
    show("fixed", buf, w.pos);

    memset(buf, 0, sizeof buf); /* as few bits as the ranges need: 14 + 11 + 10 + 1 */
    bbm_bitwr_t b = bbm_bitwr_init(buf, sizeof buf, BBM_MSB0);
    bbm_bitwr_put(&b, rec.id, 14);
    bbm_bitwr_put(&b, (uint32_t)rec.temp, 11);
    bbm_bitwr_put(&b, rec.humidity, 10);
    bbm_bitwr_put(&b, rec.alarm, 1);
    assert(b.ok);
    show("bits", buf, bbm_bitwr_bytes(&b));
    bbm_bitrd_t r = bbm_bitrd_init(buf, sizeof buf, BBM_MSB0);
    assert(bbm_bitrd_get(&r, 14) == 1234 && bbm_sext64(bbm_bitrd_get(&r, 11), 11) == -57);

    w = bbm_wr_init(buf, sizeof buf); /* each value labelled, unknown ones can be skipped */
    bbm_store_be16(tmp, (uint16_t)rec.id);       bbm_wr_tlv(&w, 1, tmp, 2);
    bbm_store_be16(tmp, (uint16_t)rec.temp);     bbm_wr_tlv(&w, 2, tmp, 2);
    bbm_store_be16(tmp, (uint16_t)rec.humidity); bbm_wr_tlv(&w, 3, tmp, 2);
    tmp[0] = rec.alarm;                          bbm_wr_tlv(&w, 4, tmp, 1);
    assert(w.ok);
    show("TLV", buf, w.pos);

    w = bbm_wr_init(buf, sizeof buf);
    bbm_pb_wr_uint(&w, 1, rec.id);
    bbm_pb_wr_sint(&w, 2, rec.temp);
    bbm_pb_wr_uint(&w, 3, rec.humidity);
    bbm_pb_wr_uint(&w, 4, rec.alarm);
    assert(w.ok);
    show("protobuf", buf, w.pos);

    w = bbm_wr_init(buf, sizeof buf); /* self-describing */
    bbm_cbor_wr_map(&w, 4);
    bbm_cbor_wr_text(&w, "id");    bbm_cbor_wr_int(&w, rec.id);
    bbm_cbor_wr_text(&w, "temp");  bbm_cbor_wr_int(&w, rec.temp);
    bbm_cbor_wr_text(&w, "hum");   bbm_cbor_wr_int(&w, rec.humidity);
    bbm_cbor_wr_text(&w, "alarm"); bbm_cbor_wr_bool(&w, rec.alarm);
    assert(w.ok);
    show("CBOR", buf, w.pos);
    return 0;
}
