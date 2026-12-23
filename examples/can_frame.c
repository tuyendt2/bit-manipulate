/* One CAN frame with Intel and Motorola signals, a counter and a CRC.
 *
 *  BO_ 291 Engine: 8 ECU
 *   SG_ Crc     : 0|8@1+  (1,0)
 *   SG_ Counter : 8|4@1+  (1,0)
 *   SG_ Rpm     : 23|16@0+ (0.25,0)    Motorola, bytes 2 and 3
 *   SG_ Torque  : 36|12@1- (0.5,0)     Intel, bits 36..47
 *   SG_ Coolant : 55|8@0+ (1,-40)      Motorola, byte 6
 */
#include <assert.h>
#include <stdio.h>
#include "bbm.h"

/*                                    start len order         signed factor offset */
static const bbm_signal_t SIG_CRC     = {  0,  8, BBM_INTEL,    false, 1.0f,  0.0f };
static const bbm_signal_t SIG_COUNTER = {  8,  4, BBM_INTEL,    false, 1.0f,  0.0f };
static const bbm_signal_t SIG_RPM     = { 23, 16, BBM_MOTOROLA, false, 0.25f, 0.0f };
static const bbm_signal_t SIG_TORQUE  = { 36, 12, BBM_INTEL,    true,  0.5f,  0.0f };
static const bbm_signal_t SIG_COOLANT = { 55,  8, BBM_MOTOROLA, false, 1.0f,  -40.0f };

typedef struct { float rpm, torque, coolant; } engine_t;
typedef enum { RX_OK, RX_SHORT, RX_BAD_CRC, RX_REPEATED, RX_LOST } rx_status_t;

static void engine_send(uint8_t frame[8], const engine_t *e, uint8_t *counter)
{
    memset(frame, 0, 8);
    bbm_signal_encode(&SIG_RPM, frame, e->rpm);
    bbm_signal_encode(&SIG_TORQUE, frame, e->torque);
    bbm_signal_encode(&SIG_COOLANT, frame, e->coolant);
    bbm_signal_put_raw(&SIG_COUNTER, frame, *counter);
    *counter = (uint8_t)((*counter + 1u) & 15u);
    bbm_signal_put_raw(&SIG_CRC, frame, bbm_crc(&BBM_CRC8_SAE_J1850, frame + 1, 7)); /* last */
}

static rx_status_t engine_receive(const uint8_t *frame, size_t dlc, engine_t *e, uint8_t *last)
{
    if (dlc < 8) return RX_SHORT;
    if (bbm_signal_get_raw(&SIG_CRC, frame) != bbm_crc(&BBM_CRC8_SAE_J1850, frame + 1, 7)) return RX_BAD_CRC;
    uint8_t  counter = (uint8_t)bbm_signal_get_raw(&SIG_COUNTER, frame);
    uint32_t step    = bbm_counter_delta(counter, *last, 4);
    *last = counter;
    if (step == 0) return RX_REPEATED;
    e->rpm     = bbm_signal_decode(&SIG_RPM, frame);
    e->torque  = bbm_signal_decode(&SIG_TORQUE, frame);
    e->coolant = bbm_signal_decode(&SIG_COOLANT, frame);
    return step == 1 ? RX_OK : RX_LOST;
}

int main(void)
{
    const engine_t sent = { 3000.25f, -120.5f, 92.0f };
    engine_t got;
    uint8_t  frame[8], counter = 15, last = 14;

    engine_send(frame, &sent, &counter);
    for (int i = 0; i < 8; i++) printf("%02X ", frame[i]);
    assert(engine_receive(frame, 8, &got, &last) == RX_OK);
    printf("-> rpm %.2f, torque %.1f, coolant %.0f\n", (double)got.rpm, (double)got.torque, (double)got.coolant);
    assert(got.rpm == sent.rpm && got.torque == sent.torque && got.coolant == sent.coolant);

    assert(engine_receive(frame, 8, &got, &last) == RX_REPEATED);
    engine_send(frame, &sent, &counter);             /* counter 0 after 15: no gap */
    assert(engine_receive(frame, 8, &got, &last) == RX_OK);
    engine_send(frame, &sent, &counter);             /* never received */
    engine_send(frame, &sent, &counter);
    assert(engine_receive(frame, 8, &got, &last) == RX_LOST);
    frame[4] ^= 0x10;
    assert(engine_receive(frame, 8, &got, &last) == RX_BAD_CRC);
    assert(engine_receive(frame, 7, &got, &last) == RX_SHORT);
    return 0;
}
