// Beweging: van ruwe Joy-Con 2-waarden naar wat HOS verwacht, en de meting die uitzoekt hoe HOS een virtuele
// bewegingssensor uitleest. Puur C, zodat het op een gewone pc te testen is.
#pragma once
#include "jc2_protocol.h"

typedef struct {
    float bias[3], base[3]; // rust-uitslag van de gyro (ruwe stappen): actueel, en volgens de fabriek
    int   n;
    int16_t lo[6], hi[6];
    float sum[3];
} Jc2Motion;

#define JC2_FLASH_GYRO_BIAS 0x13040 // 16 bytes: temperatuur en drie floats in rad/s
bool motionSetFactoryBias(Jc2Motion *m, const uint8_t data[16]);
// accel in G zoals HOS het aangeeft (plat neergelegd is z = -1), rate in omwentelingen per seconde.
// Assen: x naar rechts, y naar voren (richting ZL/ZR), z omhoog uit de voorkant; gelijk voor links en rechts.
void motionUpdate(Jc2Motion *m, const Jc2Report *r, float accel[3], float rate[3]);

// Hoe HOS het hoekveld van een virtuele controller gebruikt: als hoek (waarvan het zelf de draaisnelheid afleidt),
// of direct als draaisnelheid.
typedef enum { MotionField_Angle, MotionField_Rate, MotionField_None } MotionField;

// Testbeweging. Het teken van accel.x vertelt de app in welke fase de achtergrond zit.
#define PROBE_SECONDS 6.0f
#define PROBE_ANGLE   0.2f  // fase A: hoekveld staat stil
#define PROBE_RATE    0.25f // fase B: hoekveld loopt op, per seconde
void probePattern(float seconds, float accel[3], float angle[3]);

typedef struct {
    int   count[2], used[2];
    float sum[2], lo[2], hi[2];      // draaisnelheid x per fase
    float first_angle[2], last_angle[2];
} MotionProbe;
void probeAdd(MotionProbe *p, const float accel[3], float velocity_x, float angle_x);
// scale: factor waarmee het hoekveld vermenigvuldigd moet worden zodat games de echte draaisnelheid zien.
MotionField probeResult(const MotionProbe *p, float *scale);
