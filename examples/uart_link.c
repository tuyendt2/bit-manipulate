/* A complete serial link: pack -> CRC -> COBS -> UART -> ring buffer in the
 * receive interrupt -> main loop -> COBS -> CRC -> unpack. */
#include <assert.h>
#include <stdio.h>
#include "bbm.h"

typedef struct { uint16_t seq; int16_t temp_centi; uint32_t pressure_pa; uint8_t flags; } sample_t;

enum { PAYLOAD = 9, PACKET = PAYLOAD + 2, WIRE = BBM_COBS_MAX(PACKET) + 1 };

static size_t sample_to_wire(uint8_t wire[WIRE], const sample_t *s)
{
    uint8_t  pkt[PACKET];
    bbm_wr_t w = bbm_wr_init(pkt, sizeof pkt);
    bbm_wr_le16(&w, s->seq);
    bbm_wr_le16(&w, (uint16_t)s->temp_centi);
    bbm_wr_le32(&w, s->pressure_pa);
    bbm_wr_u8(&w, s->flags);
    bbm_wr_le16(&w, bbm_crc16_1021(0xFFFF, pkt, w.pos));
    assert(w.ok && w.pos == PACKET);
    size_t n = bbm_cobs_encode(wire, WIRE - 1, pkt, PACKET);
    wire[n] = 0; /* delimiter */
    return n + 1;
}

static bool sample_from_packet(sample_t *s, const uint8_t *pkt, size_t len)
{
    if (len != PACKET || bbm_crc16_1021(0xFFFF, pkt, PAYLOAD) != bbm_load_le16(pkt + PAYLOAD)) return false;
    bbm_rd_t r = bbm_rd_init(pkt, PAYLOAD);
    s->seq         = bbm_rd_le16(&r);
    s->temp_centi  = (int16_t)bbm_sext32(bbm_rd_le16(&r), 16);
    s->pressure_pa = bbm_rd_le32(&r);
    s->flags       = bbm_rd_u8(&r);
    return r.ok;
}

static uint8_t    rx_storage[64];
static bbm_ring_t rx_ring;
static uint32_t   rx_overruns;

static void uart_rx_interrupt(uint8_t byte) /* keep it short: store and leave */
{
    if (!bbm_ring_put(&rx_ring, byte)) rx_overruns++;
}

/* Call from the main loop. True when a valid sample was received. */
static bool link_poll(sample_t *out)
{
    static uint8_t frame[WIRE];
    static size_t  len;
    static bool    too_long;
    uint8_t byte;
    while (bbm_ring_get(&rx_ring, &byte)) {
        if (byte != 0) {
            if (len < sizeof frame) frame[len++] = byte;
            else                    too_long = true;
            continue;
        }
        size_t n = too_long || len == 0 ? BBM_FRAME_ERROR : bbm_cobs_decode(frame, sizeof frame, frame, len);
        len = 0;
        too_long = false;
        if (n != BBM_FRAME_ERROR && sample_from_packet(out, frame, n)) return true;
    }
    return false;
}

int main(void)
{
    const sample_t a = { 256, -1250, 101325, 0x81 }, b = { 257, 2150, 101300, 0x00 };
    sample_t got;
    uint8_t  wire[WIRE];
    size_t   n;
    bbm_ring_init(&rx_ring, rx_storage, sizeof rx_storage);

    n = sample_to_wire(wire, &a);
    for (size_t i = 0; i < n; i++) printf("%02X ", wire[i]);
    printf("\n");

    for (size_t i = 4; i < n; i++) uart_rx_interrupt(wire[i]); /* we start in mid-frame */
    assert(!link_poll(&got));
    for (size_t i = 0; i < n; i++) uart_rx_interrupt(wire[i]); /* and are in step again */
    assert(link_poll(&got));
    assert(got.seq == 256 && got.temp_centi == -1250 && got.pressure_pa == 101325 && got.flags == 0x81);

    n = sample_to_wire(wire, &b);
    wire[2] ^= 0x04; /* noise */
    for (size_t i = 0; i < n; i++) uart_rx_interrupt(wire[i]);
    assert(!link_poll(&got) && rx_overruns == 0);
    printf("seq %u, %.2f C, %lu Pa\n", got.seq, got.temp_centi / 100.0, (unsigned long)got.pressure_pa);
    return 0;
}
