// Draait vpad.c tegen een nagebootste hid:dbg: komt de beweging er gelijkmatig en op de juiste plek uit?
#include "../source/vpad.h"
#include "../source/log.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
static HiddbgHdlsState sent[4]; static volatile int calls[4]; static int fail, checks; static bool on[4];
void logf_(const char *f, ...) { va_list a; va_start(a, f); printf("   | "); vprintf(f, a); puts(""); va_end(a); }
void logHex(const char *l, const void *d, unsigned n) { (void)l; (void)d; (void)n; }
Result hiddbgInitialize(void) { return 0; } void hiddbgExit(void) {} Result hiddbgAttachHdlsWorkBuffer(HiddbgHdlsSessionId *s, void *b, size_t n) { return 0; } Result hiddbgReleaseHdlsWorkBuffer(HiddbgHdlsSessionId s) { return 0; }
Result hiddbgAttachHdlsVirtualDevice(HiddbgHdlsHandle *h, const HiddbgHdlsDeviceInfo *i) { h->handle = i->deviceType; on[h->handle] = true; return 0; }
Result hiddbgDetachHdlsVirtualDevice(HiddbgHdlsHandle h) { on[h.handle] = false; return 0; } Result hiddbgDumpHdlsStates(HiddbgHdlsSessionId s, HiddbgHdlsStateList *l) { l->total_entries = 2; for (int i = 0; i < 2; i++) { l->entries[i].handle.handle = i + 1; l->entries[i].state.indicator = i ? 0x3 : 0x7; } return 0; }
Result hiddbgSetHdlsState(HiddbgHdlsHandle h, const HiddbgHdlsState *s) { if (!on[h.handle]) return 0x1c24ca; sent[h.handle] = *s; calls[h.handle]++; return 0; }
#define CHECK(c) do { checks++; if (!(c)) { fail++; printf("FOUT regel %d: %s\n", __LINE__, #c); } } while (0)
static const u64 MS = 1000000;
static void feed(int ms, float rate) { // elke 15 ms een report van beide kanten, links draait andersom
    const u64 end = armGetSystemTick() + ms * MS;
    while (armGetSystemTick() < end) {
        vpadSetHalf(JC2_LEFT, &(VpadHalf){ .connected = true, .buttons = NX_L, .motion = true, .accel = { 0, 0, -1 }, .rate = { -rate, 0, 0 } });
        vpadSetHalf(JC2_RIGHT, &(VpadHalf){ .connected = true, .buttons = NX_R, .motion = true, .accel = { 0, 0.5f, -1 }, .rate = { rate, 0, 0 } });
        svcSleepThread(15 * MS);
    }
}
int main(void) {
    const int L = HidDeviceType_JoyLeft2, R = HidDeviceType_JoyRight1, P = HidDeviceType_FullKey3;
    CHECK(vpadInit() == 0); CHECK(!vpadStartProbe());
    feed(1000, 0.5f);
    const float a = sent[R].six_axis_sensor_angle.x;
    printf("na 1 s met 0,5 omw/s: %.3f, %d aanroepen\n", a, calls[R]);
    CHECK(on[L] && on[R] && !on[P] && fabsf(a - 0.5f) < 0.06f && fabsf(sent[L].six_axis_sensor_angle.x + a) < 0.02f);
    CHECK(sent[R].attribute == 3 && sent[R].six_axis_sensor_acceleration.y == 0.5f && sent[L].six_axis_sensor_acceleration.y == 0);
    CHECK(calls[R] > 150 && sent[R].buttons == NX_R && sent[L].buttons == NX_L);
    svcSleepThread(150 * MS); const float b = sent[R].six_axis_sensor_angle.x; svcSleepThread(200 * MS); CHECK(sent[R].six_axis_sensor_angle.x == b); // stilgevallen
    vpadSetMotionField(MotionField_Rate, 2); feed(50, 0.5f); CHECK(fabsf(sent[R].six_axis_sensor_angle.x - 1) < 1e-4f);
    vpadSetMode(VpadMode_Pro); feed(50, 0.5f); CHECK(on[P] && !on[L] && !on[R] && sent[P].six_axis_sensor_acceleration.y == 0.5f);
    vpadSetMode(VpadMode_JoyCon);
    CHECK(vpadStartProbe()); feed(1000, 0.5f); CHECK(vpadProbing() && fabsf(sent[L].six_axis_sensor_acceleration.x - 0.3f) < 1e-4f && fabsf(sent[L].six_axis_sensor_angle.x - PROBE_ANGLE) < 1e-4f);
    feed(3000, 0.5f); CHECK(sent[R].six_axis_sensor_acceleration.x < 0 && sent[R].six_axis_sensor_angle.x > PROBE_ANGLE + 0.2f);
    feed(2300, 0.5f); CHECK(!vpadProbing() && sent[R].six_axis_sensor_acceleration.y == 0.5f);
    CHECK(vpadPlayerLeds(JC2_LEFT) == 3 && vpadPlayerLeds(JC2_RIGHT) == 7);
    on[R] = false; feed(400, 0); CHECK(!on[R] && on[L]); feed(900, 0); CHECK(on[R] && sent[R].buttons == NX_R); // HOS haalt hem weg, knop brengt hem terug
    vpadExit(); CHECK(!on[L] && !on[R] && !on[P]);
    printf("vpad: %d controles, %d fouten\n", checks, fail);
    return fail != 0;
}
