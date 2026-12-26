// Joy-Con 2 Bridge, stap 2: hetzelfde als de test-app, maar dan op de achtergrond zodat het ook in games werkt.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>
#include "ble_link.h"
#include "log.h"
#include "players.h"
#include "power.h"
#include "rumble.h"
#include "vpad.h"

u32 __nx_applet_type = AppletType_None;
u32 __nx_fs_num_sessions = 1;

void __libnx_initheap(void) {
    static u8 heap[0x40000]; // threadstacks en bestandsbuffers
    extern void *fake_heap_start, *fake_heap_end;
    fake_heap_start = heap;
    fake_heap_end = heap + sizeof(heap);
}

void __appInit(void) {
    Result rc = smInitialize();
    if (R_FAILED(rc)) diagAbortWithResult(rc);
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) hosversionSet(MAKEHOSVERSION(fw.major, fw.minor, fw.micro));
        setsysExit();
    }
    rc = fsInitialize();
    if (R_FAILED(rc)) diagAbortWithResult(rc);
    fsdevMountSdmc();
}

void __appExit(void) {
    fsdevUnmountAll();
    fsExit();
    smExit();
}

// Voor de overlay. Alleen schrijven als er iets verandert; de accu schommelt, dus die telt hooguit eens per minuut mee.
static void writeStatus(void) {
    static char last[120];
    static int state[JC2_SIDES];
    static u32 battery[JC2_SIDES];
    static u64 battery_tick;
    const u64 now = armGetSystemTick();
    const bool refresh = armTicksToNs(now - battery_tick) >= 60000000000ull;
    if (refresh) battery_tick = now;
    for (int s = 0; s < JC2_SIDES; s++) {
        LinkInfo info;
        linkGet(s, &info);
        if (refresh || (int)info.state != state[s]) battery[s] = linkBatteryLevel(info.report.battery_mv);
        state[s] = info.state;
    }
    char text[120];
    snprintf(text, sizeof(text), "%d %u %d %u\n%s\n", state[JC2_LEFT], battery[JC2_LEFT], state[JC2_RIGHT], battery[JC2_RIGHT], linkActivity());
    if (strcmp(text, last) == 0) return;
    FILE *f = fopen(STATUS_PATH, "w");
    if (!f) return; // de overlay leest net; volgende keer beter
    fputs(text, f);
    fclose(f);
    strcpy(last, text);
}

// Vragen van de app en de overlay, die elk een bestand neerzetten
static bool asked(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && remove(path) == 0;
}

static JoyUse readUse(void) {
    char text[8] = "";
    FILE *f = fopen(USE_PATH, "r");
    if (f) { if (!fgets(text, sizeof(text), f)) text[0] = 0; fclose(f); }
    return text[0] != 's' ? JoyUse_Auto : text[1] == 'i' ? JoyUse_Single : JoyUse_System;
}

// Bewegingstest van de app: die leest mee wat games te zien krijgen, en legt de uitkomst vast in MOTION_PATH
static void handleMotionFiles(void) {
    static bool probing;
    struct stat st;
    if (probing && !vpadProbing()) {
        probing = false;
        remove(PROBING_PATH);
    }
    if (!probing && stat(PROBE_PATH, &st) == 0 && vpadStartProbe()) {
        remove(PROBE_PATH);
        FILE *f = fopen(PROBING_PATH, "w");
        if (f) fclose(f);
        probing = true;
        logf_("motion test started");
    }
    FILE *f = fopen(MOTION_PATH, "r");
    if (!f) return;
    char mode[8] = "";
    float scale = 1;
    if (fscanf(f, "%7s %f", mode, &scale) == 2 && scale > -100 && scale < 100) vpadSetMotionField(mode[0] == 'r' ? MotionField_Rate : MotionField_Angle, scale);
    fclose(f);
}

int main(int argc, char **argv) {
    logInit();
    remove(STOP_PATH);
    remove(PROBE_PATH);
    remove(PROBING_PATH);
    remove(STATUS_PATH);
    FILE *f = fopen(VERSION_PATH, "w");
    if (f) {
        fputs(APP_VERSION_STR, f);
        fclose(f);
    }
    const u32 v = hosversionGet();
    logf_("Joy-Con 2 Bridge sysmodule " APP_VERSION_STR ", firmware %u.%u.%u", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v));

    PscPmModule pm;
    const u32 deps[] = { PscPmModuleId_Fs, PscPmModuleId_Bluetooth }; // wij gaan dus slapen voordat Bluetooth dat doet
    Result rc = pscmInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = pscmGetPmModule(&pm, (PscPmModuleId)0x4A32, deps, 2, true);
        if (R_FAILED(rc)) pscmExit();
    }
    const bool pm_ok = R_SUCCEEDED(rc);
    logf_("sleep notifications: 0x%x", rc);

    if (R_SUCCEEDED(vpadInit())) {
        if (R_SUCCEEDED(linkInit(true))) {
            struct stat st;
            remove(RUMBLE_PATH);
            remove(SEARCH_PATH);
            remove(DROP_PATH);
            playersSetUse(readUse());
            rumbleInit();
            while (stat(STOP_PATH, &st) != 0) {
                vpadSetMode(stat(PRO_PATH, &st) == 0 ? VpadMode_Pro : VpadMode_JoyCon);
                handleMotionFiles();
                writeStatus();
                playersSetUse(readUse());
                if (asked(RUMBLE_PATH)) { logf_("rumble test"); rumbleTest(); }
                if (asked(SEARCH_PATH)) { logf_("search requested"); linkRequestSearch(); }
                if (asked(DROP_PATH)) { logf_("disconnect requested"); linkRequestDrop(); }
                if (!pm_ok) svcSleepThread(1000000000ll);
                else if (R_SUCCEEDED(eventWait(&pm.event, 1000000000ull))) handlePower(&pm);
            }
            rumbleExit();
            linkExit(); // eerst de invoer stoppen, dan pas de virtuele controller weghalen
        }
        vpadExit();
    }

    if (pm_ok) {
        pscPmModuleFinalize(&pm);
        eventClose(&pm.event);
        pscPmModuleClose(&pm);
        pscmExit();
    }
    remove(STOP_PATH);
    remove(PROBING_PATH);
    remove(STATUS_PATH);
    logf_("sysmodule stopped");
    return 0;
}
