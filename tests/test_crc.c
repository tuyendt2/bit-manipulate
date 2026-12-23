#include "check.h"
#include "bbm_crc.h"

static const uint8_t digits[] = "123456789";

/* "check" is the published CRC of the ASCII text 123456789. */
static void preset(const bbm_crc_params_t *p, uint32_t check)
{
    uint32_t table[256];
    uint8_t  data[80];
    CHECK(bbm_crc(p, digits, 9) == check);
    bbm_crc_make_table(p, table);
    for (int i = 0; i < 300; i++) {
        size_t n = rng_below(sizeof data), cut = n ? rng_below((unsigned)n) : 0;
        rng_fill(data, n);
        uint32_t want = bbm_crc(p, data, n);
        uint32_t c = bbm_crc_update_table(p, table, bbm_crc_start(p), data, cut);
        CHECK(bbm_crc_finish(p, bbm_crc_update(p, c, data + cut, n - cut)) == want); /* split and mixed */
        CHECK(bbm_crc_finish(p, bbm_crc_update_table(p, table, bbm_crc_start(p), data, n)) == want);
    }
}

int main(void)
{
    preset(&BBM_CRC8_SMBUS, 0xF4);
    preset(&BBM_CRC8_SAE_J1850, 0x4B);
    preset(&BBM_CRC8_AUTOSAR, 0xDF);
    preset(&BBM_CRC8_MAXIM, 0xA1);
    preset(&BBM_CRC8_SENSIRION, 0xF7);
    preset(&BBM_CRC15_CAN, 0x059E);
    preset(&BBM_CRC16_ARC, 0xBB3D);
    preset(&BBM_CRC16_MODBUS, 0x4B37);
    preset(&BBM_CRC16_CCITT_FALSE, 0x29B1);
    preset(&BBM_CRC16_XMODEM, 0x31C3);
    preset(&BBM_CRC16_KERMIT, 0x2189);
    preset(&BBM_CRC16_X25, 0x906E);
    preset(&BBM_CRC32, 0xCBF43926);
    preset(&BBM_CRC32_MPEG2, 0x0376E6E7);
    preset(&BBM_CRC32C, 0xE3069283);
    preset(&BBM_CRC32_AUTOSAR, 0x1697D06A);

    /* Widths below 8, reflected and not: CRC-5/USB and CRC-7/MMC. */
    const bbm_crc_params_t usb5 = { 5, true, true, 0x05, 0x1F, 0x1F }, mmc7 = { 7, false, false, 0x09, 0, 0 };
    preset(&usb5, 0x19);
    preset(&mmc7, 0x75);

    const uint8_t sht[2] = { 0xBE, 0xEF }; /* example in the Sensirion data sheets */
    CHECK(bbm_crc(&BBM_CRC8_SENSIRION, sht, 2) == 0x92);

    uint8_t d[64];
    for (int i = 0; i < 2000; i++) {
        size_t n = rng_below(sizeof d - 2);
        rng_fill(d, n);
        CHECK(bbm_crc32_nibble(0, d, n) == bbm_crc(&BBM_CRC32, d, n));
        CHECK(bbm_crc32_nibble(bbm_crc32_nibble(0, d, n / 2), d + n / 2, n - n / 2) == bbm_crc(&BBM_CRC32, d, n));
        CHECK(bbm_crc16_1021(0xFFFF, d, n) == bbm_crc(&BBM_CRC16_CCITT_FALSE, d, n));
        CHECK(bbm_crc16_1021(0, d, n) == bbm_crc(&BBM_CRC16_XMODEM, d, n));
        /* A message followed by its own CRC, in the CRC's byte order, gives 0. */
        uint32_t c = bbm_crc(&BBM_CRC16_MODBUS, d, n);
        d[n] = (uint8_t)c;
        d[n + 1] = (uint8_t)(c >> 8);
        CHECK(bbm_crc(&BBM_CRC16_MODBUS, d, n + 2) == 0);
        /* Checksums that sum to zero. */
        d[n] = bbm_sum8_negated(d, n);
        CHECK(bbm_sum8(d, n + 1) == 0);
    }
    CHECK(bbm_sum8(digits, 9) == (uint8_t)477 && bbm_sum8_negated(digits, 9) == (uint8_t)(0 - 477));

    const char *nmea = "GPGLL,5057.970,N,00146.110,E,142451,A";
    CHECK(bbm_xor8((const uint8_t *)nmea, strlen(nmea)) == 0x27);
    const uint8_t ip[20] = { 0x45, 0, 0, 0x73, 0, 0, 0x40, 0, 0x40, 0x11, 0, 0, 0xC0, 0xA8, 0, 1, 0xC0, 0xA8, 0, 0xC7 };
    CHECK(bbm_inet_checksum(ip, 20) == 0xB861);
    CHECK(bbm_inet_checksum(ip, 0) == 0xFFFF && bbm_inet_checksum(ip, 1) == (uint16_t)~0x4500);
    CHECK(bbm_fletcher16((const uint8_t *)"abcde", 5) == 0xC8F0);
    CHECK(bbm_adler32((const uint8_t *)"Wikipedia", 9) == 0x11E60398);
    const uint8_t lin[4] = { 0x4A, 0x55, 0x93, 0xE5 }; /* example in the LIN specification */
    CHECK(bbm_lin_checksum(0, lin, 4) == 0xE6);
    return check_report("crc");
}
