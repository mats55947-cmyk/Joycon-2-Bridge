#include "rumble.h"
#include "ble_link.h"
#include "log.h"
#include "players.h"
#include "vpad.h"

static Thread g_thread;
static volatile bool g_run;
static volatile u64 g_test_until;

typedef struct { bool ok; HidVibrationDeviceHandle handle; int player; u32 style; } Source;

static bool compatible(u32 style, Jc2Side side) {
    return style & (HidNpadStyleTag_NpadFullKey | HidNpadStyleTag_NpadJoyDual | (side == JC2_LEFT ? HidNpadStyleTag_NpadJoyLeft : HidNpadStyleTag_NpadJoyRight));
}

static void findSource(Jc2Side side, Source *out) {
    const int player = playerOf(side);
    const u32 style = player < 0 ? 0 : hidGetNpadStyleSet(HidNpadIdType_No1 + player);
    if (!compatible(style, side)) { out->ok = false; out->player = -1; return; }
    if (out->player == player && out->style == style) return; // ook een mislukking niet elke seconde herhalen
    const HidNpadStyleTag tag = style & HidNpadStyleTag_NpadFullKey ? HidNpadStyleTag_NpadFullKey : style & HidNpadStyleTag_NpadJoyDual ? HidNpadStyleTag_NpadJoyDual :
        side == JC2_LEFT ? HidNpadStyleTag_NpadJoyLeft : HidNpadStyleTag_NpadJoyRight;
    const int n = tag == HidNpadStyleTag_NpadFullKey || tag == HidNpadStyleTag_NpadJoyDual ? 2 : 1;
    HidVibrationDeviceHandle h[2];
    const Result rc = hidInitializeVibrationDevices(h, n, HidNpadIdType_No1 + player, tag);
    out->player = player;
    out->style = style;
    out->ok = R_SUCCEEDED(rc);
    out->handle = h[n == 2 ? side : 0]; // links staat vooraan
    logf_("rumble %d: player %d style %x: 0x%x", side, player + 1, style, rc);
}

static float amplitude(float v) { return v > 0 ? (v < 1 ? v : 1) : 0; } // vangt ook NaN af

static void rumbleThread(void *arg) {
    Source source[JC2_SIDES] = { { .player = -1 }, { .player = -1 } };
    bool heard[JC2_SIDES] = {0};
    int stopping[JC2_SIDES] = {0};
    u64 refreshed = 0, sent[JC2_SIDES] = {0};
    Result last_rc = 0;
    while (g_run) {
        const u64 now = armGetSystemTick();
        const bool refresh = armTicksToNs(now - refreshed) >= 1000000000ull;
        if (refresh) { refreshed = now; playersUpdate(); }
        bool any = false;
        for (int s = 0; s < JC2_SIDES; s++) {
            LinkInfo info;
            linkGet(s, &info);
            if (info.state != Link_Ready) { source[s].ok = false; source[s].player = -1; stopping[s] = 0; continue; }
            any = true;
            if (refresh) findSource(s, &source[s]);
            float lo = 0, hi = 0;
            if (now < g_test_until) {
                lo = hi = 0.5f;
            } else if (source[s].ok) {
                HidVibrationValue v = {0};
                const Result rc = hidGetActualVibrationValue(source[s].handle, &v);
                if (rc != last_rc) logf_("rumble %d: read 0x%x", s, rc);
                last_rc = rc;
                if (R_SUCCEEDED(rc)) { lo = amplitude(v.amp_low); hi = amplitude(v.amp_high); }
                if ((lo > 0 || hi > 0) && !heard[s]) {
                    heard[s] = true;
                    logf_("rumble %d: first value from the Switch: %.2f at %.0f Hz, %.2f at %.0f Hz", s, v.amp_low, v.freq_low, v.amp_high, v.freq_high);
                }
            }
            if (lo > 0 || hi > 0) stopping[s] = 3; // daarna een paar keer 'stil' sturen: schrijven gaat zonder bevestiging
            else if (!stopping[s]) continue;
            if (armTicksToNs(now - sent[s]) < 20000000ull) continue;
            sent[s] = now;
            if (lo <= 0 && hi <= 0) stopping[s]--;
            linkRumble(s, lo, hi);
        }
        svcSleepThread(any ? 10000000ll : 200000000ll);
    }
}

void rumbleTest(void) { g_test_until = armGetSystemTick() + armNsToTicks(400000000ull); }

void rumbleInit(void) {
    Result rc = hidInitialize();
    if (R_SUCCEEDED(rc)) {
        padConfigureInput(8, HidNpadStyleSet_NpadStandard);
        g_run = true;
        rc = threadCreate(&g_thread, rumbleThread, NULL, NULL, 0x4000, 0x2D, -2);
        if (R_SUCCEEDED(rc) && R_FAILED(rc = threadStart(&g_thread))) threadClose(&g_thread);
        if (R_FAILED(rc)) { g_run = false; hidExit(); }
    }
    logf_("rumble: 0x%x", rc);
}

void rumbleExit(void) {
    if (!g_run) return;
    g_run = false;
    threadWaitForExit(&g_thread);
    threadClose(&g_thread);
    hidExit();
}
