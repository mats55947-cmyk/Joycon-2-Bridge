#include "motion.h"
#include <math.h>
#include <string.h>

#define RAW_TO_REV (2000.0f / 32767 / 360)
#define WINDOW 48 // ongeveer een seconde

bool motionSetFactoryBias(Jc2Motion *m, const uint8_t data[16]) {
    float v[3];
    memcpy(v, data + 4, sizeof(v)); // little-endian, net als de Switch zelf
    for (int i = 0; i < 3; i++) if (!isfinite(v[i]) || fabsf(v[i]) > 0.2f) return false; // leeg flash is NaN
    for (int i = 0; i < 3; i++) m->base[i] = m->bias[i] = v[i] / (2 * (float)M_PI) / RAW_TO_REV;
    return true;
}

static void trackBias(Jc2Motion *m, const Jc2Report *r) {
    for (int i = 0; i < 6; i++) {
        const int16_t v = i < 3 ? r->accel[i] : r->gyro[i - 3];
        if (m->n == 0 || v < m->lo[i]) m->lo[i] = v;
        if (m->n == 0 || v > m->hi[i]) m->hi[i] = v;
        if (i >= 3) m->sum[i - 3] = (m->n ? m->sum[i - 3] : 0) + v;
    }
    if (++m->n < WINDOW) return;
    m->n = 0;
    // Alleen als hij echt stil ligt, en nooit ver van de fabriekswaarde: anders wordt langzaam richten weggefilterd
    for (int i = 0; i < 6; i++) if (m->hi[i] - m->lo[i] > (i < 3 ? 160 : 100)) return;
    for (int i = 0; i < 3; i++) if (fabsf(m->sum[i] / WINDOW - m->base[i]) > 50) return; // 3 graden/s
    for (int i = 0; i < 3; i++) m->bias[i] += 0.3f * (m->sum[i] / WINDOW - m->bias[i]);
}

void motionUpdate(Jc2Motion *m, const Jc2Report *r, float accel[3], float rate[3]) {
    trackBias(m, r);
    for (int i = 0; i < 3; i++) {
        accel[i] = -r->accel[i] * (8.0f / 32767);
        rate[i] = (r->gyro[i] - m->bias[i]) * RAW_TO_REV;
    }
}

void probePattern(float t, float accel[3], float angle[3]) {
    const bool ramp = t >= PROBE_SECONDS / 2;
    accel[0] = ramp ? -0.3f : 0.3f;
    accel[1] = 0.4f;
    accel[2] = -0.8f;
    angle[0] = PROBE_ANGLE + (ramp ? (t - PROBE_SECONDS / 2) * PROBE_RATE : 0);
    angle[1] = angle[2] = 0;
}

void probeAdd(MotionProbe *p, const float a[3], float v, float angle) {
    if (fabsf(a[1] - 0.4f) > 0.06f || fabsf(a[2] + 0.8f) > 0.06f || fabsf(fabsf(a[0]) - 0.3f) > 0.06f) return;
    const int k = a[0] < 0;
    if (p->count[k]++ < 60) { p->first_angle[k] = angle; return; } // de sprong aan het begin van een fase telt niet
    if (!p->used[k]++) p->lo[k] = p->hi[k] = v;
    if (v < p->lo[k]) p->lo[k] = v;
    if (v > p->hi[k]) p->hi[k] = v;
    p->sum[k] += v;
    p->last_angle[k] = angle;
}

MotionField probeResult(const MotionProbe *p, float *scale) {
    *scale = 1;
    if (p->used[0] < 30 || p->used[1] < 30) return MotionField_None;
    const float a = p->sum[0] / p->used[0], b = p->sum[1] / p->used[1];
    if (fabsf(a) < 0.01f && fabsf(b) > 0.02f) { *scale = PROBE_RATE / b; return MotionField_Angle; }
    if (fabsf(a) > 0.02f && fabsf(b) > fabsf(a)) { *scale = PROBE_ANGLE / a; return MotionField_Rate; }
    return MotionField_None;
}
