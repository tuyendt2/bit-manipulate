/* Modbus RTU: read holding registers. Big-endian fields, little-endian CRC,
 * and a float whose two registers are swapped (CDAB). */
#include <assert.h>
#include <stdio.h>
#include "bbm.h"

static size_t read_request(uint8_t *buf, size_t cap, uint8_t slave, uint16_t first, uint16_t count)
{
    bbm_wr_t w = bbm_wr_init(buf, cap);
    bbm_wr_u8(&w, slave);
    bbm_wr_u8(&w, 0x03);
    bbm_wr_be16(&w, first);
    bbm_wr_be16(&w, count);
    if (w.ok) bbm_wr_le16(&w, (uint16_t)bbm_crc(&BBM_CRC16_MODBUS, buf, w.pos));
    return w.ok ? w.pos : 0;
}

/* Returns a reader over the register bytes; its ok is false on any error. */
static bbm_rd_t read_response(const uint8_t *frame, size_t len, uint8_t slave, uint16_t count)
{
    bbm_rd_t bad = bbm_rd_init(NULL, 0);
    bad.ok = false;
    if (len < 5 || bbm_crc(&BBM_CRC16_MODBUS, frame, len) != 0) return bad; /* CRC over all = 0 */
    bbm_rd_t r = bbm_rd_init(frame, len - 2);
    bool header = bbm_rd_u8(&r) == slave;
    header = bbm_rd_u8(&r) == 0x03 && header;
    header = bbm_rd_u8(&r) == count * 2u && header;
    if (!header || bbm_rd_left(&r) != count * 2u) return bad;
    return r;
}

int main(void)
{
    uint8_t tx[8];
    size_t  n = read_request(tx, sizeof tx, 1, 0x0000, 10);
    for (size_t i = 0; i < n; i++) printf("%02X ", tx[i]);
    printf("\n");
    assert(n == 8 && memcmp(tx, "\x01\x03\x00\x00\x00\x0A\xC5\xCD", 8) == 0);

    /* Response with one uint16 (0x00FA) and the float 230.5 as CDAB. */
    uint8_t  rx[11];
    bbm_wr_t w = bbm_wr_init(rx, sizeof rx);
    bbm_wr_u8(&w, 1); bbm_wr_u8(&w, 3); bbm_wr_u8(&w, 6);
    bbm_wr_be16(&w, 0x00FA);
    bbm_store32_order(bbm_wr_reserve(&w, 4), bbm_f32_to_bits(230.5f), BBM_ORDER_CDAB);
    bbm_wr_le16(&w, (uint16_t)bbm_crc(&BBM_CRC16_MODBUS, rx, w.pos));

    bbm_rd_t r = read_response(rx, sizeof rx, 1, 3);
    uint16_t raw = bbm_rd_be16(&r);
    const uint8_t *p = bbm_rd_take(&r, 4);
    assert(r.ok && p && raw == 250);
    float volts = bbm_f32_from_bits(bbm_load32_order(p, BBM_ORDER_CDAB));
    printf("register %u, float %.1f\n", raw, (double)volts);
    assert(volts == 230.5f);
    rx[4] ^= 1;
    assert(!read_response(rx, sizeof rx, 1, 3).ok);
    return 0;
}
