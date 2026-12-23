#include "check.h"
#include "bbm_endian.h"

int main(void)
{
    const uint8_t b[9] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99 };
    CHECK(bbm_load_be16(b) == 0x1122 && bbm_load_le16(b) == 0x2211);
    CHECK(bbm_load_be24(b) == 0x112233 && bbm_load_le24(b) == 0x332211);
    CHECK(bbm_load_be32(b) == 0x11223344 && bbm_load_le32(b) == 0x44332211);
    CHECK(bbm_load_be64(b) == UINT64_C(0x1122334455667788));
    CHECK(bbm_load_le64(b) == UINT64_C(0x8877665544332211));
    CHECK(bbm_load_be32(b + 1) == 0x22334455); /* odd address */

    CHECK(bbm_bswap16(0x1122) == 0x2211);
    CHECK(bbm_bswap32(0x11223344) == 0x44332211);
    CHECK(bbm_bswap64(UINT64_C(0x1122334455667788)) == UINT64_C(0x8877665544332211));

    CHECK(bbm_load32_order(b, BBM_ORDER_ABCD) == 0x11223344);
    CHECK(bbm_load32_order(b, BBM_ORDER_BADC) == 0x22114433);
    CHECK(bbm_load32_order(b, BBM_ORDER_CDAB) == 0x33441122);
    CHECK(bbm_load32_order(b, BBM_ORDER_DCBA) == 0x44332211);

    for (int i = 0; i < 20000; i++) {
        uint8_t  p[10], q[10];
        uint64_t v = rng64();
        unsigned o = rng_below(3);
        memset(p, 0xA5, sizeof p);
#define ROUND(name, type, bytes, mask)                                            \
        bbm_store_##name(p + o, (type)v);                                         \
        CHECK(bbm_load_##name(p + o) == (type)(v & (mask)));                      \
        CHECK(p[o + (bytes) < 10 ? o + (bytes) : 0] == 0xA5 || o + (bytes) >= 10); \
        memset(p, 0xA5, sizeof p)
        ROUND(be16, uint16_t, 2, UINT16_MAX);
        ROUND(le16, uint16_t, 2, UINT16_MAX);
        ROUND(be24, uint32_t, 3, 0xFFFFFF);
        ROUND(le24, uint32_t, 3, 0xFFFFFF);
        ROUND(be32, uint32_t, 4, UINT32_MAX);
        ROUND(le32, uint32_t, 4, UINT32_MAX);
        ROUND(be64, uint64_t, 8, UINT64_MAX);
        ROUND(le64, uint64_t, 8, UINT64_MAX);
        for (int k = 0; k < 4; k++) {
            bbm_store32_order(p, (uint32_t)v, (bbm_order32_t)k);
            CHECK(bbm_load32_order(p, (bbm_order32_t)k) == (uint32_t)v);
        }
        /* The value of a native variable must match its byte-wise reading. */
        uint32_t raw = (uint32_t)v;
        memcpy(q, &raw, 4);
        CHECK(bbm_be32_to_cpu(raw) == bbm_load_be32(q));
        CHECK(raw == (bbm_host_is_little_endian() ? bbm_load_le32(q) : bbm_load_be32(q)));
        CHECK(bbm_be32_to_cpu(raw) == (bbm_host_is_little_endian() ? bbm_bswap32(raw) : raw));
        uint16_t raw16 = (uint16_t)v;
        CHECK(bbm_be16_to_cpu(raw16) == (bbm_host_is_little_endian() ? bbm_bswap16(raw16) : raw16));
    }
#if defined(__BYTE_ORDER__)
    CHECK(bbm_host_is_little_endian() == (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__));
#endif
    CHECK(bbm_f32_to_bits(1.0f) == 0x3F800000 && bbm_f32_from_bits(0xC0490FDB) < -3.14159f);

    uint8_t r[5] = { 1, 2, 3, 4, 5 }, s[6] = { 1, 2, 3, 4, 5, 6 };
    bbm_reverse_bytes(r, 5);
    CHECK(memcmp(r, "\5\4\3\2\1", 5) == 0);
    bbm_reverse_bytes(r, 0);
    bbm_reverse_bytes(r, 1);
    CHECK(r[0] == 5);
    bbm_swap_elements(s, 2, 3);
    CHECK(memcmp(s, "\2\1\4\3\6\5", 6) == 0);
    bbm_swap_elements(s, 3, 2);
    CHECK(memcmp(s, "\4\1\2\5\6\3", 6) == 0);

    printf("host is %s-endian\n", bbm_host_is_little_endian() ? "little" : "big");
    return check_report("endian");
}
