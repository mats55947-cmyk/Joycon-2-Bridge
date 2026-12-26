#include "vpad.h"
#include "log.h"
#include <string.h>

_Static_assert(NX_A == HidNpadButton_A && NX_DOWN == HidNpadButton_Down && NX_MINUS == HidNpadButton_Minus, "knoppen");
_Static_assert(NX_LEFT_SL == HidNpadButton_LeftSL && NX_RIGHT_SR == HidNpadButton_RightSR, "knoppen");
_Static_assert(NX_HOME == HiddbgNpadButton_Home && NX_CAPTURE == HiddbgNpadButton_Capture, "knoppen");

#define RC_DETACHED 0x1c24ca // HOS heeft de virtuele controller zelf weggehaald, bijvoorbeeld bij het starten van een game

enum { Slot_L = JC2_LEFT, Slot_R = JC2_RIGHT, Slot_Pro, Slot_Count };

static alignas(0x1000) u8 g_workmem[0x1000];
static Mutex g_lock;
static HiddbgHdlsSessionId g_session;
static bool g_ready;
static VpadMode g_mode = VpadMode_JoyCon;
static VpadHalf g_half[JC2_SIDES];
static MotionField g_field = MotionField_Angle;
static float g_scale = 1;
static double g_angle[JC2_SIDES][3]; // opgetelde draaiing in omwentelingen
static u64 g_ticked, g_probe_start, g_fresh[JC2_SIDES];
static Thread g_thread;
static volatile bool g_run;
static volatile u32 g_attach_count;
static struct { bool attached; HiddbgHdlsHandle handle; Result last; u64 lost; } g_slot[Slot_Count];

static void motionThread(void *arg);

Result vpadInit(void) {
    Result rc = hiddbgInitialize();
    logf_("hiddbgInitialize: 0x%x", rc);
    if (R_FAILED(rc)) return rc;
    rc = hiddbgAttachHdlsWorkBuffer(&g_session, g_workmem, sizeof(g_workmem));
    logf_("hiddbgAttachHdlsWorkBuffer: 0x%x", rc);
    if (R_FAILED(rc)) { hiddbgExit(); return rc; }
    g_ready = true;
    g_run = true;
    rc = threadCreate(&g_thread, motionThread, NULL, NULL, 0x4000, 0x2C, -2);
    if (R_SUCCEEDED(rc)) rc = threadStart(&g_thread);
    if (R_FAILED(rc)) { logf_("motion thread: 0x%x", rc); g_run = false; }
    return 0;
}

// Zet de beweging van een helft (of de testbeweging) in een virtuele controller
static void putMotion(HiddbgHdlsState *s, int side) {
    const VpadHalf *h = &g_half[side];
    float accel[3], field[3];
    if (g_probe_start) {
        probePattern(armTicksToNs(armGetSystemTick() - g_probe_start) / 1e9f, accel, field);
    } else {
        if (!h->motion) return;
        memcpy(accel, h->accel, sizeof(accel));
        for (int i = 0; i < 3; i++) field[i] = (g_field == MotionField_Rate ? h->rate[i] : (float)g_angle[side][i]) * g_scale;
    }
    s->six_axis_sensor_acceleration = (HidVector){ accel[0], accel[1], accel[2] };
    s->six_axis_sensor_angle = (HidVector){ field[0], field[1], field[2] };
    s->attribute = HiddbgHdlsAttribute_HasVirtualSixAxisSensorAcceleration | HiddbgHdlsAttribute_HasVirtualSixAxisSensorAngle;
}

static void slotUpdate(int slot, bool wanted, const HiddbgHdlsState *state) {
    if (!wanted) {
        if (g_slot[slot].attached) {
            Result rc = hiddbgDetachHdlsVirtualDevice(g_slot[slot].handle);
            logf_("virtual controller %d removed: 0x%x", slot, rc);
            g_slot[slot].attached = false;
        }
        g_slot[slot].last = 0;
        g_slot[slot].lost = 0;
        return;
    }
    if (!g_slot[slot].attached) {
        if (g_slot[slot].lost) {
            // Net als een echte controller: terugkomen bij een druk op een knop, en niet vaker dan eens per seconde
            if (!state->buttons || armTicksToNs(armGetSystemTick() - g_slot[slot].lost) < 1000000000ull) return;
            g_slot[slot].lost = armGetSystemTick();
        } else if (R_FAILED(g_slot[slot].last)) return; // niet bij elk report opnieuw proberen
        HiddbgHdlsDeviceInfo info = {
            .deviceType = slot == Slot_Pro ? HidDeviceType_FullKey3 : slot == Slot_L ? HidDeviceType_JoyLeft2 : HidDeviceType_JoyRight1,
            .npadInterfaceType = HidNpadInterfaceType_Bluetooth,
            .singleColorBody = slot == Slot_L ? RGBA8_MAXALPHA(0, 180, 230) : slot == Slot_R ? RGBA8_MAXALPHA(255, 90, 60) : RGBA8_MAXALPHA(40, 40, 45),
            .singleColorButtons = slot == Slot_Pro ? RGBA8_MAXALPHA(230, 230, 230) : RGBA8_MAXALPHA(20, 20, 25),
            .colorLeftGrip = RGBA8_MAXALPHA(0, 180, 230),
            .colorRightGrip = RGBA8_MAXALPHA(255, 90, 60),
        };
        Result rc = g_slot[slot].last = hiddbgAttachHdlsVirtualDevice(&g_slot[slot].handle, &info);
        logf_("virtual controller %d added: 0x%x", slot, rc);
        if (R_FAILED(rc)) return;
        g_slot[slot].attached = true;
        g_attach_count++;
        g_slot[slot].lost = 0;
    }
    Result rc = hiddbgSetHdlsState(g_slot[slot].handle, state);
    if (rc != g_slot[slot].last) logf_("hiddbgSetHdlsState %d: 0x%x", slot, rc);
    g_slot[slot].last = rc;
    if (rc == RC_DETACHED) {
        logf_("virtual controller %d was removed by the Switch, press a button to bring it back", slot);
        g_slot[slot].attached = false;
        g_slot[slot].lost = armGetSystemTick();
        return;
    }

    // HOS wist volgens de documentatie SL en SR uit virtuele controllers; een keer nakijken wat er overblijft
    static bool checked;
    const u64 rail = state->buttons & (NX_LEFT_SL | NX_LEFT_SR | NX_RIGHT_SL | NX_RIGHT_SR);
    if (slot != Slot_Pro && rail && !checked) {
        static HiddbgHdlsStateList list;
        checked = true;
        rc = hiddbgDumpHdlsStates(g_session, &list);
        logf_("SL/SR check: 0x%x, %d controllers, sent %lx", rc, list.total_entries, (unsigned long)state->buttons);
        for (int i = 0; R_SUCCEEDED(rc) && i < list.total_entries && i < 16; i++)
            logf_("  type %u: buttons %lx%s", list.entries[i].device.deviceType, (unsigned long)list.entries[i].state.buttons,
                list.entries[i].handle.handle == g_slot[slot].handle.handle ? " (this one)" : "");
    }
}

static void updateLocked(void) {
    if (!g_ready) return;
    const VpadHalf *l = &g_half[JC2_LEFT], *r = &g_half[JC2_RIGHT];
    HiddbgHdlsState s[Slot_Count] = {0};
    s[Slot_L].buttons = l->buttons;
    s[Slot_L].analog_stick_l = l->stick;
    s[Slot_L].battery_level = l->battery;
    s[Slot_R].buttons = r->buttons;
    s[Slot_R].analog_stick_r = r->stick;
    s[Slot_R].battery_level = r->battery;
    // Een Pro Controller heeft geen SL/SR
    s[Slot_Pro].buttons = (l->buttons | r->buttons) & ~(NX_LEFT_SL | NX_LEFT_SR | NX_RIGHT_SL | NX_RIGHT_SR);
    // Met maar een helft ontbreekt L of R (nodig voor o.a. "Houvast/volgorde wijzigen"): daar dienen SL en SR dan voor
    if (l->connected != r->connected) {
        const u64 b = l->buttons | r->buttons;
        if (b & (NX_LEFT_SL | NX_RIGHT_SL)) s[Slot_Pro].buttons |= NX_L;
        if (b & (NX_LEFT_SR | NX_RIGHT_SR)) s[Slot_Pro].buttons |= NX_R;
    }
    s[Slot_Pro].analog_stick_l = l->stick;
    s[Slot_Pro].analog_stick_r = r->stick;
    s[Slot_Pro].battery_level = !l->connected ? r->battery : !r->connected ? l->battery : l->battery < r->battery ? l->battery : r->battery;

    putMotion(&s[Slot_L], JC2_LEFT);
    putMotion(&s[Slot_R], JC2_RIGHT);
    putMotion(&s[Slot_Pro], r->connected ? JC2_RIGHT : JC2_LEFT); // een Pro Controller heeft maar een sensor

    const bool pro = g_mode == VpadMode_Pro;
    slotUpdate(Slot_L, !pro && l->connected, &s[Slot_L]);
    slotUpdate(Slot_R, !pro && r->connected, &s[Slot_R]);
    slotUpdate(Slot_Pro, pro && (l->connected || r->connected), &s[Slot_Pro]);
}

// HOS leidt de draaisnelheid mogelijk zelf af uit de hoek. De Joy-Con meldt zich maar eens per ~15 ms, dus loopt de hoek
// hier tussendoor gelijkmatig door; anders zou de snelheid in stoten binnenkomen.
static void motionThread(void *arg) {
    while (g_run) {
        mutexLock(&g_lock);
        const u64 now = armGetSystemTick();
        const double dt = g_ticked ? armTicksToNs(now - g_ticked) / 1e9 : 0;
        g_ticked = now;
        if (g_probe_start && armTicksToNs(now - g_probe_start) / 1e9 > PROBE_SECONDS) g_probe_start = 0;
        bool busy = g_probe_start != 0;
        for (int s = 0; s < JC2_SIDES; s++) {
            if (!g_half[s].motion) continue;
            busy = true;
            if (armTicksToNs(now - g_fresh[s]) < 100000000ull) // valt de Joy-Con stil, dan niet door blijven draaien
                for (int i = 0; i < 3; i++) g_angle[s][i] += g_half[s].rate[i] * dt;
        }
        if (busy && (g_probe_start || g_field == MotionField_Angle)) updateLocked();
        mutexUnlock(&g_lock);
        svcSleepThread(busy ? 4000000ll : 50000000ll);
    }
}

void vpadSetMotionField(MotionField field, float scale) {
    mutexLock(&g_lock);
    if (field != g_field || scale != g_scale) logf_("motion: sent as %s, scale %.3f", field == MotionField_Rate ? "rate" : "angle", scale);
    g_field = field;
    g_scale = scale;
    mutexUnlock(&g_lock);
}

bool vpadStartProbe(void) {
    mutexLock(&g_lock);
    bool any = false;
    for (int i = 0; i < Slot_Count; i++) any |= g_slot[i].attached;
    if (any) g_probe_start = armGetSystemTick();
    mutexUnlock(&g_lock);
    return any;
}

u8 vpadPlayerLeds(Jc2Side side) {
    static HiddbgHdlsStateList list;
    u8 leds = 0;
    mutexLock(&g_lock);
    const int slot = g_mode == VpadMode_Pro ? Slot_Pro : (int)side;
    if (g_ready && g_slot[slot].attached && R_SUCCEEDED(hiddbgDumpHdlsStates(g_session, &list)))
        for (int i = 0; i < list.total_entries && i < 16; i++)
            if (list.entries[i].handle.handle == g_slot[slot].handle.handle) leds = list.entries[i].state.indicator;
    mutexUnlock(&g_lock);
    return leds & 0x0F;
}

u32 vpadAttachCount(void) { return g_attach_count; }

bool vpadProbing(void) { return g_probe_start != 0; }

void vpadSetHalf(Jc2Side side, const VpadHalf *half) {
    mutexLock(&g_lock);
    g_half[side] = *half;
    g_fresh[side] = armGetSystemTick();
    if (!half->connected) memset(&g_half[side], 0, sizeof(g_half[side])); // geen knoppen laten hangen
    updateLocked();
    mutexUnlock(&g_lock);
}

void vpadSetMode(VpadMode mode) {
    if (mode == g_mode) return;
    mutexLock(&g_lock);
    g_mode = mode;
    logf_("shown as: %s", mode == VpadMode_Pro ? "Pro Controller" : "separate Joy-Cons");
    updateLocked();
    mutexUnlock(&g_lock);
}

VpadMode vpadGetMode(void) { return g_mode; }

void vpadExit(void) {
    if (g_run) {
        g_run = false;
        threadWaitForExit(&g_thread);
        threadClose(&g_thread);
    }
    mutexLock(&g_lock);
    if (g_ready) {
        memset(g_half, 0, sizeof(g_half));
        updateLocked();
        g_ready = false;
        logf_("hiddbgReleaseHdlsWorkBuffer: 0x%x", hiddbgReleaseHdlsWorkBuffer(g_session));
        hiddbgExit();
    }
    mutexUnlock(&g_lock);
}
