#include "check.h"
#include "bbm_mem.h"
#include "bbm_num.h"
#include "bbm_reg.h"

BBM_STATIC_ASSERT(sizeof(uint32_t) == 4, u32_size);
typedef struct { int id; uint8_t link; } node_t;

int main(void)
{
    static const int32_t e[] = { INT32_MIN, INT32_MIN + 1, -65536, -1, 0, 1, 65535, INT32_MAX - 1, INT32_MAX };
    for (int i = 0; i < 20000; i++) {
        int32_t a = i < 81 ? e[i / 9] : bbm_u32_to_i32(rng32()), b = i < 81 ? e[i % 9] : bbm_u32_to_i32(rng32());
        uint32_t ua = (uint32_t)a, ub = (uint32_t)b;
        int64_t s = (int64_t)a + b, d = (int64_t)a - b;
        CHECK(bbm_sat_add_i32(a, b) == (s > INT32_MAX ? INT32_MAX : s < INT32_MIN ? INT32_MIN : s));
        CHECK(bbm_sat_sub_i32(a, b) == (d > INT32_MAX ? INT32_MAX : d < INT32_MIN ? INT32_MIN : d));
        CHECK(bbm_sat_add_u32(ua, ub) == ((uint64_t)ua + ub > UINT32_MAX ? UINT32_MAX : ua + ub));
        CHECK(bbm_sat_sub_u32(ua, ub) == (ua > ub ? ua - ub : 0));
        CHECK(bbm_avg_u32(ua, ub) == (uint32_t)(((uint64_t)ua + ub) / 2));
        CHECK(bbm_abs_u32(a) == (uint32_t)(a < 0 ? -(int64_t)a : a));
        int16_t x = (int16_t)(a / 65536), y = (int16_t)(b / 65536);
        int32_t xy = (int32_t)x + y; /* int may have only 16 bits */
        CHECK(bbm_sat_add_i16(x, y) == (xy > 32767 ? 32767 : xy < -32768 ? -32768 : xy));
        int32_t q = (int32_t)x * y + 16384, fl = q >= 0 ? q / 32768 : -((-q + 32767) / 32768);
        CHECK(bbm_q15_mul(x, y) == (fl > 32767 ? 32767 : fl));
        unsigned n = rng_below(31);
        int64_t  half = n ? INT64_C(1) << (n - 1) : 0, p = INT64_C(1) << n, t = (int64_t)a + half;
        CHECK(bbm_round_shift(a, n) == (t >= 0 ? t / p : -((-t + p - 1) / p)));
        CHECK(bbm_scale_u32(ua >> 12, 3300, 4095) == (uint32_t)(((uint64_t)(ua >> 12) * 6600 + 4095) / 8190));
    }
    CHECK(bbm_qmul(INT32_C(3) << 16, INT32_C(1) << 15, 16) == INT32_C(3) << 15 && bbm_qmul(INT32_MIN, INT32_MIN, 16) == INT32_MAX);
    CHECK(bbm_f32_to_q(1.5f, 16) == 0x18000 && bbm_f32_to_q(-1.0f, 31) == INT32_MIN && bbm_f32_to_q(1.0f, 31) == INT32_MAX);
    CHECK(bbm_f32_to_q(bbm_f32_from_bits(0x7FC00000), 16) == INT32_MIN && bbm_q_to_f32(-0x18000, 16) == -1.5f);

    size_t z;
    CHECK(bbm_add_size(3, 4, &z) && z == 7 && !bbm_add_size(SIZE_MAX, 1, &z) && bbm_add_size(SIZE_MAX, 0, &z));
    CHECK(bbm_mul_size(3, 4, &z) && z == 12 && !bbm_mul_size(SIZE_MAX / 2, 3, &z) && bbm_mul_size(9, 0, &z));

    CHECK(bbm_counter_delta(5, 0xFFF0, 16) == 0x15 && bbm_counter_delta(2, 14, 4) == 4);
    CHECK(bbm_counter_delta(10, UINT32_MAX, 32) == 11);
    CHECK(bbm_time_after(5, UINT32_MAX - 5) && !bbm_time_after(UINT32_MAX - 5, 5) && !bbm_time_after(7, 7));

    CHECK(bbm_from_sign_magnitude(0x8005, 16) == -5 && bbm_from_sign_magnitude(0x7FFF, 16) == 32767);
    CHECK(bbm_from_sign_magnitude(0x800, 12) == 0);
    CHECK(bbm_from_offset_binary(0, 12) == -2048 && bbm_from_offset_binary(0x800, 12) == 0 && bbm_from_offset_binary(0xFFF, 12) == 2047);

    CHECK(bbm_align_up(13, 8) == 16 && bbm_align_up(16, 8) == 16 && bbm_align_down(13, 8) == 8 && bbm_is_aligned(64, 32));
    CHECK(!bbm_is_aligned(65, 32) && !bbm_is_aligned(80, 32) && bbm_is_aligned(7, 1));

    uint8_t m[32], ref[32];
    for (int i = 0; i < 20000; i++) {
        size_t n = rng_below(17), from = rng_below(16), to = rng_below(16);
        rng_fill(m, sizeof m);
        memcpy(ref, m, sizeof m);
        bbm_memmove(m + to, m + from, n);
        memmove(ref + to, ref + from, n);
        CHECK(memcmp(m, ref, sizeof m) == 0);
        CHECK(bbm_equal_ct(m, ref, 32));
        size_t k = rng_below(32);
        ref[k] ^= (uint8_t)(1u << rng_below(8));
        CHECK(!bbm_equal_ct(m, ref, 32));
        uint8_t in[8], out[8];
        rng_fill(in, 8);
        bbm_transpose8(out, in);
        for (unsigned r = 0; r < 8; r++)
            for (unsigned c = 0; c < 8; c++) CHECK(((in[r] >> c) & 1) == ((out[c] >> r) & 1));
    }
    memcpy(ref, m, 32);
    bbm_memswap(m, m + 16, 16);
    CHECK(memcmp(m, ref + 16, 16) == 0 && memcmp(m + 16, ref, 16) == 0);
    bbm_secure_zero(m + 1, 30);
    CHECK(m[0] == ref[16] && m[1] == 0 && m[30] == 0 && m[31] == ref[15]);

    uint32_t map[BBM_BITMAP_WORDS(70)];
    CHECK(BBM_ARRAY_LEN(map) == 3);
    bbm_fill32(map, 0, 3);
    for (size_t i = 0; i < 70; i++) {
        CHECK(bbm_bitmap_find_zero(map, 70) == i && !bbm_bitmap_test(map, i));
        bbm_bitmap_set(map, i);
    }
    CHECK(bbm_bitmap_find_zero(map, 70) == 70);
    bbm_bitmap_clear(map, 31); bbm_bitmap_clear(map, 32); bbm_bitmap_clear(map, 5);
    CHECK(bbm_bitmap_find_run(map, 70, 1) == 5 && bbm_bitmap_find_run(map, 70, 2) == 31 && bbm_bitmap_find_run(map, 70, 3) == 70);

    uint8_t rb[8], byte = 0, next_in = 0, next_out = 0;
    bbm_ring_t ring;
    bbm_ring_init(&ring, rb, 8);
    ring.head = ring.tail = UINT32_MAX - 20; /* pass the 2^32 wrap during the test */
    for (int i = 0; i < 5000; i++) {
        uint32_t used = bbm_ring_used(&ring);
        if (rng_below(2)) {
            bool ok = bbm_ring_put(&ring, next_in);
            CHECK(ok == (used < 8));
            if (ok) next_in++;
        } else {
            bool ok = bbm_ring_get(&ring, &byte);
            CHECK(ok == (used > 0));
            if (ok) { CHECK(byte == next_out); next_out++; }
        }
    }

    node_t node;
    CHECK(BBM_CONTAINER_OF(&node.link, node_t, link) == &node);

    volatile uint32_t reg = 0xFFFF0000;
    bbm_reg_modify(&reg, 0x00FF0000, 0x12345678); CHECK(reg == 0xFF340000);
    bbm_reg_set(&reg, 1);                          CHECK(reg == 0xFF340001);
    bbm_reg_clear(&reg, 0xFF000000);               CHECK(reg == 0x00340001);
    bbm_reg_w1c(&reg, 4);                          CHECK(reg == 4);
    CHECK(bbm_reg_wait(&reg, 0xC, 4, 1) && !bbm_reg_wait(&reg, 0xC, 8, 3) && !bbm_reg_wait(&reg, 0xC, 4, 0));
    bbm_reg_write_fifo(&reg, (const uint8_t *)"\1\2\3\4\5\6", 6); CHECK(reg == 0x0605);
    bbm_reg_write_fifo(&reg, (const uint8_t *)"\1\2\3\4", 4);     CHECK(reg == 0x04030201); /* no extra word */
    CHECK(BBM_BITBAND_ADDR(0x20000300, 2) == 0x22006008); /* 0x22000000 + 0x300 * 32 + 2 * 4 */
    CHECK(BBM_BITBAND_ADDR(0x40020014, 5) == 0x42400294);
    return check_report("num_mem");
}
