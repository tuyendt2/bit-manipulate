/* Shows where this compiler puts C bit-fields, next to the portable way. */
#include <stdio.h>
#include "bbm.h"

struct header {
    uint8_t version : 3;
    uint8_t type    : 4;
    uint8_t ack     : 1;
};

static uint8_t header_pack(unsigned version, unsigned type, unsigned ack)
{
    uint32_t b = 0;
    b = bbm_field_set32(b, 0, 3, version); /* bits 2..0 */
    b = bbm_field_set32(b, 3, 4, type);    /* bits 6..3 */
    b = bbm_field_set32(b, 7, 1, ack);     /* bit 7     */
    return (uint8_t)b;
}

int main(void)
{
    struct header h;
    uint8_t raw;
    memset(&h, 0, sizeof h);
    h.version = 5;
    h.type = 2;
    h.ack = 0;
    memcpy(&raw, &h, 1);
    printf("%s-endian CPU: bit-field 0x%02X, shift and mask 0x%02X\n",
           bbm_host_is_little_endian() ? "little" : "big", raw, header_pack(5, 2, 0));
    return header_pack(5, 2, 0) == 0x15 ? 0 : 1;
}
