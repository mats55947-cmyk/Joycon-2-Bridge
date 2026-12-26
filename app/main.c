// Joy-Con 2 Bridge: bedieningspaneel voor de sysmodule (starten, stoppen, automatisch starten) en controllertest.
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include "jc2_protocol.h"
#include "control.h"
#include "log.h"
#include "motion.h"

#define EOL "\x1b[K\n"
#define LOG_LINES 13
#define OVERLAY_FOLDER "sdmc:/switch/.overlays"
#define OVERLAY_PATH OVERLAY_FOLDER "/joycon2-bridge.ovl"

static char g_message[100] = "";

static const char *g_overlay = "";

static void start(void) {
    const Result rc = launch();
    if (R_FAILED(rc)) snprintf(g_message, sizeof(g_message), "\x1b[31mStart failed: 0x%x\x1b[0m", rc);
    else snprintf(g_message, sizeof(g_message), "Started");
}

static bool stop(void) {
    touch(STOP_PATH);
    // Zelf laten opruimen; pas als dat niet lukt hard stoppen
    for (int i = 0; i < 80 && running(); i++) svcSleepThread(100000000ll);
    const bool forced = running();
    const Result rc = forced ? pmshellTerminateProgram(SYSMODULE_ID) : 0;
    for (int i = 0; i < 20 && running(); i++) svcSleepThread(100000000ll);
    remove(STOP_PATH);
    if (running()) snprintf(g_message, sizeof(g_message), "\x1b[31mStop failed: 0x%x\x1b[0m", rc);
    else snprintf(g_message, sizeof(g_message), forced ? "Stopped (forced)" : "Stopped");
    return !running();
}

static bool sameFile(const char *a, const char *b) {
    static u8 x[0x2000], y[0x2000];
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    bool same = f && g;
    while (same) {
        const size_t n = fread(x, 1, sizeof(x), f), m = fread(y, 1, sizeof(y), g);
        same = n == m && memcmp(x, y, n) == 0;
        if (n < sizeof(x)) break;
    }
    if (f) fclose(f);
    if (g) fclose(g);
    return same;
}

static bool copyFile(const char *from, const char *to) {
    static u8 buf[0x2000];
    FILE *f = fopen(from, "rb"), *g = fopen(to, "wb");
    bool ok = f && g;
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof(buf), f)) > 0) ok = fwrite(buf, 1, n, g) == n;
    if (f) fclose(f);
    if (g && fclose(g) != 0) ok = false;
    return ok && sameFile(from, to);
}

static void runningVersion(char out[16]) {
    out[0] = 0;
    FILE *f = fopen(VERSION_PATH, "r");
    if (!f) return;
    if (!fgets(out, 16, f)) out[0] = 0;
    fclose(f);
}

// De sysmodule zit in de app zelf, zodat ze nooit van versie kunnen verschillen: installeren, bijwerken en herstarten.
static void installAndStart(void) {
    mkdir("sdmc:/switch", 0777);
    mkdir(LOG_DIR, 0777);
    const bool current = sameFile("romfs:/exefs.nsp", SYSMODULE_FOLDER "/exefs.nsp");
    char version[16];
    runningVersion(version);
    if (current && running() && strcmp(version, APP_VERSION_STR) == 0) return;

    printf("Updating background program..." EOL);
    consoleUpdate(NULL);
    if (running() && !stop()) return;
    if (!current) {
        mkdir("sdmc:/atmosphere", 0777);
        mkdir("sdmc:/atmosphere/contents", 0777);
        mkdir(SYSMODULE_FOLDER, 0777);
        if (!copyFile("romfs:/exefs.nsp", SYSMODULE_FOLDER "/exefs.nsp") || !copyFile("romfs:/toolbox.json", SYSMODULE_FOLDER "/toolbox.json")) {
            snprintf(g_message, sizeof(g_message), "\x1b[31mCould not install the background program on the SD card\x1b[0m");
            return;
        }
    }
    start();
    if (running()) snprintf(g_message, sizeof(g_message), current ? "Background program started" : "Background program " APP_VERSION_STR " installed and started");
}

static void toggleBoot(void) {
    const bool on = !exists(BOOT_FLAG);
    snprintf(g_message, sizeof(g_message), !setBoot(on) ? "\x1b[31mChange failed\x1b[0m" : on ? "Now starts together with the Switch" : "No longer starts automatically");
}

// Alleen als er al een overlay-menu is; zonder dat doet het bestand niets
static void installOverlay(void) {
    if (!exists(OVERLAY_FOLDER)) g_overlay = "no Ultrahand or Tesla found";
    else if (sameFile("romfs:/bridge.ovl", OVERLAY_PATH) || copyFile("romfs:/bridge.ovl", OVERLAY_PATH)) g_overlay = "installed";
    else g_overlay = "\x1b[31mcould not be installed\x1b[0m";
}

static void toggleView(void) {
    mkdir("sdmc:/switch", 0777);
    mkdir(LOG_DIR, 0777);
    const bool ok = exists(PRO_PATH) ? remove(PRO_PATH) == 0 : touch(PRO_PATH);
    snprintf(g_message, sizeof(g_message), ok ? "View changed" : "\x1b[31mChange failed\x1b[0m");
}

static void openMenu(void) {
    HidLaControllerSupportArg arg;
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_max = 8;
    const Result rc = hidLaShowControllerSupport(NULL, &arg);
    // Zonder keuze sluiten geeft ook een foutcode, dus alleen ter informatie
    snprintf(g_message, sizeof(g_message), "Controller menu closed (0x%x)", rc);
}

// Bewegingstest. De sysmodule laat zijn virtuele controllers een bekende beweging maken; hier wordt gemeten wat een game
// daarvan te zien krijgt. Daaruit volgt hoe HOS het hoekveld opvat, wat nergens beschreven staat.
static struct { HidSixAxisSensorHandle handle; MotionProbe probe; u64 last; HidSixAxisSensorState state; int player; } g_sensor[16];
static int g_sensors;
static bool g_testing, g_asked;
static char g_motion[40] = "";

static void readMotionResult(void) {
    char mode[8] = "";
    FILE *f = fopen(MOTION_PATH, "r");
    if (f) { if (fscanf(f, "%7s", mode) != 1) mode[0] = 0; fclose(f); }
    snprintf(g_motion, sizeof(g_motion), "%s", g_testing ? "testing, please wait..." : !mode[0] ? "not tested yet, pair a Joy-Con 2" :
        mode[0] == 'n' ? "test failed, see log" : mode[0] == 'r' ? "on (rate)" : "on (angle)");
}

static void askMotionTest(void) {
    remove(MOTION_PATH);
    g_asked = touch(PROBE_PATH);
}

static void beginMotionTest(PadState *player) {
    g_sensors = 0;
    memset(g_sensor, 0, sizeof(g_sensor));
    for (int i = 0; i < 8; i++) {
        const u32 s = padGetStyleSet(&player[i]);
        const HidNpadStyleTag style = s & HidNpadStyleTag_NpadFullKey ? HidNpadStyleTag_NpadFullKey : s & HidNpadStyleTag_NpadJoyDual ? HidNpadStyleTag_NpadJoyDual :
            s & HidNpadStyleTag_NpadJoyLeft ? HidNpadStyleTag_NpadJoyLeft : HidNpadStyleTag_NpadJoyRight;
        const int n = style == HidNpadStyleTag_NpadJoyDual ? 2 : 1;
        HidSixAxisSensorHandle h[2];
        if (!padIsConnected(&player[i]) || !(s & style) || R_FAILED(hidGetSixAxisSensorHandles(h, n, HidNpadIdType_No1 + i, style))) continue;
        for (int k = 0; k < n; k++) {
            if (R_FAILED(hidStartSixAxisSensor(h[k]))) continue;
            g_sensor[g_sensors].player = i + 1;
            g_sensor[g_sensors++].handle = h[k];
        }
    }
    g_testing = true;
}

static void sampleMotion(void) {
    static HidSixAxisSensorState st[16];
    for (int i = 0; i < g_sensors; i++) {
        const int n = hidGetSixAxisSensorStates(g_sensor[i].handle, st, 16);
        for (int k = n - 1; k >= 0; k--) { // nieuwste staat vooraan
            if (st[k].sampling_number <= g_sensor[i].last) continue;
            g_sensor[i].last = st[k].sampling_number;
            g_sensor[i].state = st[k];
            const float a[3] = { st[k].acceleration.x, st[k].acceleration.y, st[k].acceleration.z };
            probeAdd(&g_sensor[i].probe, a, st[k].angular_velocity.x, st[k].angle.x);
        }
    }
}

static void endMotionTest(void) {
    static const char *names[] = { "angle", "rate", "none" };
    MotionField best = MotionField_None;
    float scale = 1;
    g_testing = g_asked = false;
    for (int i = 0; i < g_sensors; i++) {
        const MotionProbe *p = &g_sensor[i].probe;
        const HidSixAxisSensorState *s = &g_sensor[i].state;
        float k;
        const MotionField f = probeResult(p, &k);
        if (f != MotionField_None && best == MotionField_None) { best = f; scale = k; }
        logf_("motion test P%d: %s x%.3f, last accel %.2f %.2f %.2f attributes %x", g_sensor[i].player, names[f], k,
            s->acceleration.x, s->acceleration.y, s->acceleration.z, s->attributes);
        for (int j = 0; j < 2; j++)
            if (p->used[j]) logf_("  phase %c: %d samples, velocity %.4f (%.4f to %.4f), angle %.3f to %.3f", 'A' + j, p->used[j],
                p->sum[j] / p->used[j], p->lo[j], p->hi[j], p->first_angle[j], p->last_angle[j]);
        hidStopSixAxisSensor(g_sensor[i].handle);
    }
    logf_("motion test result: %s x%.3f (%d sensors)", names[best], scale, g_sensors);
    FILE *f = fopen(MOTION_PATH, "w");
    if (f) { fprintf(f, "%s %f\n", names[best], scale); fclose(f); }
}

// Triltest in twee delen: eerst laat het achtergrondprogramma de Joy-Con 2's zelf trillen, daarna doet de app het zoals een
// game dat doet. Voel je alleen de eerste, dan geeft HOS het trillen niet door aan een virtuele controller.
static u64 g_rumble_start;

static void rumbleTestFrame(PadState *player) {
    static HidVibrationDeviceHandle h[16];
    static int n;
    static bool logged;
    if (!g_rumble_start) return;
    const u64 ms = armTicksToNs(armGetSystemTick() - g_rumble_start) / 1000000;
    if (ms < 3000) { n = -1; logged = false; return; }
    if (n < 0) {
        n = 0;
        for (int i = 0; i < 8; i++) {
            const u32 s = padGetStyleSet(&player[i]);
            const HidNpadStyleTag style = s & HidNpadStyleTag_NpadFullKey ? HidNpadStyleTag_NpadFullKey : s & HidNpadStyleTag_NpadJoyDual ? HidNpadStyleTag_NpadJoyDual :
                s & HidNpadStyleTag_NpadJoyLeft ? HidNpadStyleTag_NpadJoyLeft : HidNpadStyleTag_NpadJoyRight;
            const int k = style == HidNpadStyleTag_NpadFullKey || style == HidNpadStyleTag_NpadJoyDual ? 2 : 1;
            if (padIsConnected(&player[i]) && (s & style) && R_SUCCEEDED(hidInitializeVibrationDevices(&h[n], k, HidNpadIdType_No1 + i, style))) n += k;
        }
        bool allowed = false;
        hidIsVibrationPermitted(&allowed);
        logf_("rumble test: second buzz to %d devices, vibration in System Settings %s", n, allowed ? "on" : "OFF");
        snprintf(g_message, sizeof(g_message), allowed ? "Rumble test: buzz 2 (like a game does it)" : "\x1b[31mController vibration is OFF in System Settings\x1b[0m");
    }
    const bool stop = ms >= 3800;
    for (int i = 0; i < n; i++) {
        const HidVibrationValue v = { .amp_low = stop ? 0 : 0.5f, .freq_low = 160, .amp_high = stop ? 0 : 0.5f, .freq_high = 320 };
        const Result rc = hidSendVibrationValue(h[i], &v);
        if (ms < 3400 || logged) continue;
        HidVibrationValue back = {0};
        const Result rc2 = hidGetActualVibrationValue(h[i], &back);
        logf_("  device %d: send 0x%x, read back 0x%x %.2f %.2f", i, rc, rc2, back.amp_low, back.amp_high);
    }
    if (ms >= 3400) logged = true;
    if (stop) {
        g_rumble_start = 0;
        snprintf(g_message, sizeof(g_message), "Rumble test done. Only felt the first buzz? Please send the log.");
    }
}

static const char *styleName(PadState *p) {
    const u32 s = padGetStyleSet(p);
    const u32 halves = padGetAttributes(p) & (HidNpadAttribute_IsLeftConnected | HidNpadAttribute_IsRightConnected);
    if (padIsConnected(p) && !(s & HidNpadStyleTag_NpadFullKey) && (s & HidNpadStyleTag_NpadJoyDual)) {
        if (halves == HidNpadAttribute_IsLeftConnected) return "(L) upright";
        if (halves == HidNpadAttribute_IsRightConnected) return "(R) upright";
    }
    return !padIsConnected(p) ? "-" : s & HidNpadStyleTag_NpadFullKey ? "Pro Controller" : s & HidNpadStyleTag_NpadJoyDual ? "Joy-Con pair" :
        s & HidNpadStyleTag_NpadJoyLeft ? "(L) sideways" : s & HidNpadStyleTag_NpadJoyRight ? "(R) sideways" : "other";
}

// Vastleggen wat een gewoon programma ziet; dat kan afwijken van wat het achtergrondprogramma ziet
static void logViewChanges(PadState *player) {
    static const char *last[8];
    for (int i = 0; i < 8; i++) {
        const char *now = styleName(&player[i]);
        if (last[i] ? strcmp(last[i], now) != 0 : now[0] != '-') logf_("app sees player %d: %s", i + 1, now);
        last[i] = now;
    }
}

static void printJoycon(const char *name, int state, int battery) {
    if (state == 3) printf("%s \x1b[%dm%s\x1b[0m   ", name, battery ? 32 : 31, batteryName(battery));
    else printf("%s %s   ", name, state ? "connecting..." : "not connected");
}

static void printButtons(u64 b) {
    static const struct { u64 bit; const char *name; } names[] = {
        { NX_A, "A" }, { NX_B, "B" }, { NX_X, "X" }, { NX_Y, "Y" }, { NX_L, "L" }, { NX_R, "R" }, { NX_ZL, "ZL" }, { NX_ZR, "ZR" },
        { NX_PLUS, "+" }, { NX_MINUS, "-" }, { NX_UP, "Up" }, { NX_DOWN, "Down" }, { NX_LEFT, "Left" }, { NX_RIGHT, "Right" },
        { NX_STICKL, "LS" }, { NX_STICKR, "RS" },
        { NX_LEFT_SL | NX_RIGHT_SL, "SL" }, { NX_LEFT_SR | NX_RIGHT_SR, "SR" },
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (b & names[i].bit) printf("%s ", names[i].name);
}

static void printLogTail(void) {
    static char lines[LOG_LINES][78];
    int n = 0;
    FILE *f = fopen(LOG_PATH, "r");
    if (f) {
        // Alleen het einde lezen; de eerste regel daarvan is meestal half en valt af
        const bool partial = fseek(f, -6000, SEEK_END) == 0;
        if (!partial) rewind(f);
        static char buf[512];
        if (partial && !fgets(buf, sizeof(buf), f)) buf[0] = 0;
        while (fgets(buf, sizeof(buf), f)) {
            buf[strcspn(buf, "\r\n")] = 0;
            snprintf(lines[n++ % LOG_LINES], sizeof(lines[0]), "%.77s", buf);
        }
        fclose(f);
    }
    for (int i = 0; i < LOG_LINES; i++) printf(" %s" EOL, i < n ? lines[(n > LOG_LINES ? n + i : i) % LOG_LINES] : "");
}

int main(int argc, char **argv) {
    consoleInit(NULL);
    romfsInit();
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    PadState any, player[8];
    padInitializeAny(&any);
    for (int i = 0; i < 8; i++) padInitialize(&player[i], HidNpadIdType_No1 + i);
    const Result rc_dmnt = pmdmntInitialize(), rc_shell = pmshellInitialize();
    if (R_FAILED(rc_dmnt) || R_FAILED(rc_shell)) snprintf(g_message, sizeof(g_message), "\x1b[31mpm: 0x%x 0x%x\x1b[0m", rc_dmnt, rc_shell);

    installAndStart();
    installOverlay();
    char version[16] = "";
    bool is_running = false, boot = false, pro = false;
    u64 frame = 0;
    Status status = {};
    int use = 0;
    while (appletMainLoop()) {
        padUpdate(&any);
        for (int i = 0; i < 8; i++) padUpdate(&player[i]);
        const u64 down = padGetButtonsDown(&any);
        // Alles met '-' erbij, want de knoppen van de Joy-Con 2 komen hier ook binnen
        bool changed = false;
        if (padGetButtons(&any) & HidNpadButton_Minus) {
            if (down & HidNpadButton_Plus) break;
            if (down & HidNpadButton_X) {
                printf("\x1b[H" EOL EOL "Please wait..." EOL);
                consoleUpdate(NULL);
                if (running()) stop(); else installAndStart();
                changed = true;
            }
            if (down & HidNpadButton_Y) { toggleBoot(); changed = true; }
            if (down & HidNpadButton_A) { toggleView(); changed = true; }
            if (down & HidNpadButton_B) { openMenu(); changed = true; }
            if (down & HidNpadButton_ZL) {
                snprintf(g_message, sizeof(g_message), nextUse() ? "Joy-Con use changed" : "\x1b[31mChange failed\x1b[0m");
                changed = true;
            }
            if (down & HidNpadButton_ZR) {
                snprintf(g_message, sizeof(g_message), touch(SEARCH_PATH) ? "Searching: hold SYNC on the Joy-Con 2" : "\x1b[31mSearch failed\x1b[0m");
                changed = true;
            }
            if ((down & HidNpadButton_R) && !g_rumble_start && status.state[0] != 3 && status.state[1] != 3) {
                snprintf(g_message, sizeof(g_message), "Rumble test: connect a Joy-Con 2 first");
                changed = true;
            } else if ((down & HidNpadButton_R) && !g_rumble_start && touch(RUMBLE_PATH)) {
                g_rumble_start = armGetSystemTick();
                snprintf(g_message, sizeof(g_message), "Rumble test: buzz 1 (directly to the Joy-Con 2)");
                changed = true;
            }
            if ((down & HidNpadButton_L) && !g_testing) { askMotionTest(); changed = true; }
        }
        const bool slow = changed || frame % 60 == 0;
        if (slow) { is_running = running(); boot = exists(BOOT_FLAG); pro = exists(PRO_PATH); runningVersion(version); use = readUse(); }
        if (changed || frame % 30 == 0) status = is_running ? readStatus() : (Status){};
        logViewChanges(player);
        rumbleTestFrame(player);
        if (g_testing) sampleMotion();
        if (frame % 10 == 0) {
            const bool probing = exists(PROBING_PATH);
            if (is_running && !g_asked && !g_testing && !exists(MOTION_PATH)) askMotionTest(); // de eerste keer vanzelf
            if (!g_testing && probing) beginMotionTest(player);
            else if (g_testing && !probing) endMotionTest();
            readMotionResult();
        }
        if (slow || frame % 4 == 0) {
            printf("\x1b[H\x1b[33mJoy-Con 2 Bridge " APP_VERSION_STR "\x1b[0m by Mats" EOL EOL);
            printf("Background program : %s %s" EOL, is_running ? "\x1b[32mRUNNING\x1b[0m" : "\x1b[31mOFF\x1b[0m", is_running ? version : "");
            printf("Start with Switch  : %s" EOL, boot ? "on" : "off");
            printf("Shown as           : %s" EOL, pro ? "one Pro Controller" : "separate Joy-Cons (L) and (R)");
            static const char *const uses[] = { "automatic: one = sideways, two = pair", "each one sideways, for its own player", "the Switch decides" };
            printf("Joy-Con use        : %s" EOL, uses[use]);
            printf("Motion controls    : %s" EOL, g_motion);
            printf("Overlay            : %s" EOL, g_overlay);
            printf("Joy-Con 2          : ");
            printJoycon("L", status.state[0], status.battery[0]);
            printJoycon("R", status.state[1], status.battery[1]);
            printf(EOL "                     %.55s" EOL, status.activity);
            printf("%s" EOL, g_message);
            printf("Pair: hold SYNC until the lights run. For two: right after each other." EOL);
            printf("One already works? Hold SYNC on the other one, then press - and ZR." EOL EOL);
            printf("\x1b[36mWhat the Switch sees per player\x1b[0m" EOL);
            for (int i = 0; i < 8; i++) {
                const HidAnalogStickState l = padGetStickPos(&player[i], 0), r = padGetStickPos(&player[i], 1);
                printf("  P%d %-14s ", i + 1, styleName(&player[i]));
                if (padIsConnected(&player[i])) printf("L %6d %6d  R %6d %6d  ", l.x, l.y, r.x, r.y);
                printButtons(padGetButtons(&player[i]));
                printf(EOL);
            }
        }
        if (slow) {
            printf("\x1b[26;1H\x1b[36mLog\x1b[0m (" LOG_PATH ")" EOL);
            printLogTail();
            printf(EOL "\x1b[33mHold - and press:  X start/stop  Y start with Switch  A view  + exit" EOL
                "  ZL Joy-Con use  ZR find Joy-Con 2  B controller menu" EOL "  L motion test  R rumble test\x1b[0m\x1b[K");
        }
        frame++;
        consoleUpdate(NULL);
    }
    remove(RUMBLE_PATH);
    remove(PROBE_PATH); // anders begint de test later midden in een game
    if (R_SUCCEEDED(rc_shell)) pmshellExit();
    if (R_SUCCEEDED(rc_dmnt)) pmdmntExit();
    romfsExit();
    consoleExit(NULL);
    return 0;
}
