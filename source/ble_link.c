#include "ble_link.h"
#include "log.h"
#include "vpad.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// UUID's zoals ze in de documentatie staan (big-endian). HOS geeft ze vermoedelijk omgekeerd terug, dus
// er wordt in beide richtingen vergeleken en daarna altijd de door HOS gemelde vorm gebruikt.
static const u8 UUID_SERVICE[16]  = { 0xab,0x7d,0xe9,0xbe,0x89,0xfe,0x49,0xad,0x82,0x8f,0x11,0x8f,0x09,0xdf,0x7f,0xd0 };
static const u8 UUID_INPUT[16]    = { 0xab,0x7d,0xe9,0xbe,0x89,0xfe,0x49,0xad,0x82,0x8f,0x11,0x8f,0x09,0xdf,0x7f,0xd2 };
static const u8 UUID_COMMAND[16]  = { 0x64,0x9d,0x4a,0xc9,0x8e,0xb7,0x4e,0x6c,0xaf,0x44,0x1e,0xa5,0x4f,0xe5,0xf0,0x05 };
static const u8 UUID_RESPONSE[16] = { 0xc7,0x65,0xa9,0x61,0xd9,0xd8,0x4d,0x36,0xa2,0x0a,0x53,0x15,0xb1,0x11,0x83,0x6a };

static const u8 UUID_RUMBLE[JC2_SIDES][16] = {
    { 0x28,0x93,0x26,0xcb,0xa4,0x71,0x48,0x5d,0xa8,0xf4,0x24,0x0c,0x14,0xf1,0x82,0x41 },
    { 0xfa,0x19,0xb0,0xfb,0xcd,0x1f,0x46,0xa7,0x84,0xa1,0xbb,0xb0,0x9e,0x00,0xc1,0x49 },
};

#define INVALID_CONN 0xFFFFFFFFu
#define MAX_ATTR 32
#define CONTROLLER_APPLET_ID 0x0100000000001003ull // het scherm "Houvast/volgorde wijzigen"
// Zelfde waarde als BtdrvGattOperationType_Notification, die in oudere libnx-uitgaven nog ontbreekt
#define GATT_OP_NOTIFICATION 4

// Adres van een characteristic. Bewust niet via de btdev-objecten van libnx: die weigeren een actie op grond van
// een 'properties'-veld dat op firmware 22.5.0 niet klopt (fout 0x41671).
typedef struct {
    u32 conn;
    u16 handle;
    BtdrvGattId service, id;
} GattChar;

typedef struct {
    LinkInfo info;
    u32 conn;
    bool raw; // buiten btm om verbonden, zie connectRaw
    BtdrvAddress addr;
    u32 response_count;
    u8 response[0x100];
    u32 response_size;
    bool stick_seen;
    Jc2Motion motion;
    u32 motion_reports;
    GattChar cmd, rumble;
    u8 rumble_counter, leds;
    u32 rate_reports; // stand bij de vorige meting
    u64 rate_since;
    u16 ce_length;
    u64 combo_since, last_input;
} Device;

static Mutex g_lock; // beschermt g_dev
static Device g_dev[JC2_SIDES];
static Event g_op_event;
static Thread g_link_thread, g_event_thread;
static volatile bool g_run, g_drop_request, g_btdrv_ok, g_radio_kicked;
static volatile bool g_pause, g_paused;
static bool g_background, g_sys_ok, g_user_ok, g_menu_ok;
static bool g_scan_refused;
static bool g_we_restarted; // het zoeken van het controllermenu is door ons hervat
static bool g_sys;          // systeemroute (btm) in plaats van de app-route (btm:u)
static bool g_route_proven; // er is al eens invoer ontvangen, dus niet meer van route wisselen
static struct { bool ok; BtdrvAddress addr; } g_known[JC2_SIDES]; // laatst gebruikte Joy-Con 2 per kant
static volatile u64 g_rejoin_until; // tot dan de ontbrekende Joy-Con blijven roepen terwijl de andere verbonden is
static u64 g_rejoin_next, g_rejoin_deadline;
static int g_last_failed = -1; // die komt de volgende keer als tweede aan de beurt
static volatile u64 g_fast_until;    // tot dan (systeemtikken) zonder pauzes zoeken
static volatile u32 g_op_count, g_op_result, g_op_conn;
static volatile bool g_adv_seen;
static const char *volatile g_activity = "starting";

// Indeling van de eerst verbonden Joy-Con. Links en rechts zijn hierin gelijk, dus connectRaw kan hem hergebruiken.
static struct { bool valid; GattChar input, cmd, resp, rumble; BtdrvGattAttributeUuid cccd; } g_layout;

// Dezelfde BLE-functies zijn op twee manieren te bereiken: btm:u is voor apps en houdt bij welke app op de voorgrond is,
// btm is voor het systeem zelf en dus de logische keuze voor een achtergrondproces.
static Result bleStartScan(BtdrvBleAdvertisePacketParameter p) { return g_sys ? btmStartBleScanForGeneral(p) : btmuStartBleScanForGeneral(p); }
static Result bleStopScan(void) { return g_sys ? btmStopBleScanForGeneral() : btmuStopBleScanForGeneral(); }
static Result bleScanResults(BtdrvBleScanResult *r, u8 n, u8 *t) { return g_sys ? btmGetBleScanResultsForGeneral(r, n, t) : btmuGetBleScanResultsForGeneral(r, n, t); }
static Result bleConnect(BtdrvAddress a) { return g_sys ? btmBleConnect(a) : btmuBleConnect(a); }
static Result bleDisconnect(u32 c) { return g_sys ? btmBleDisconnect(c) : btmuBleDisconnect(c); }
static Result bleConnections(BtdrvBleConnectionInfo *i, u8 n, u8 *t) { return g_sys ? btmBleGetConnectionState(i, n, t) : btmuBleGetConnectionState(i, n, t); }
static Result bleServices(u32 c, BtmGattService *s, u8 n, u8 *t) { return g_sys ? btmGetGattServices(c, s, n, t) : btmuGetGattServices(c, s, n, t); }
static Result bleCharacteristics(u32 c, u16 h, BtmGattCharacteristic *s, u8 n, u8 *t) { return g_sys ? btmGetGattCharacteristics(c, h, s, n, t) : btmuGetGattCharacteristics(c, h, s, n, t); }
static Result bleDescriptors(u32 c, u16 h, BtmGattDescriptor *s, u8 n, u8 *t) { return g_sys ? btmGetGattDescriptors(c, h, s, n, t) : btmuGetGattDescriptors(c, h, s, n, t); }
static Result bleSetMtu(u32 c, u16 m) { return g_sys ? btmConfigureBleMtu(c, m) : btmuConfigureBleMtu(c, m); }
static Result bleGetMtu(u32 c, u16 *m) { return g_sys ? btmGetBleMtu(c, m) : btmuGetBleMtu(c, m); }
static Result bleDataPath(const BtmBleDataPath *p) { return g_sys ? btmRegisterBleGattDataPath(p) : btmuRegisterBleGattDataPath(p); }

// Waar zolang de verbindingsthread door mag gaan met waar hij mee bezig is
static bool active(void) { return g_run && !g_pause; }
static bool menuOpen(void);
static bool menuSearching(void);
static void sleepMs(s64 ms) { svcSleepThread(ms * 1000000ll); }
static const char *sideName(Jc2Side s) { return s == JC2_LEFT ? "L" : "R"; }
const char *linkActivity(void) { return g_activity; }
void linkRequestDrop(void) { g_drop_request = true; }

static void searchFast(void) { g_fast_until = armGetSystemTick() + armNsToTicks(900ull * 1000000000ull); }
static void rejoinSoon(void) { g_rejoin_until = armGetSystemTick() + armNsToTicks(120ull * 1000000000ull); }
void linkRequestSearch(void) { searchFast(); rejoinSoon(); }

void linkGet(Jc2Side side, LinkInfo *out) {
    mutexLock(&g_lock);
    *out = g_dev[side].info;
    mutexUnlock(&g_lock);
}

static bool uuidIs(const BtdrvGattAttributeUuid *u, const u8 want[16]) {
    if (u->size != 16) return false;
    bool same = true, reversed = true;
    for (int i = 0; i < 16; i++) {
        if (u->uuid[i] != want[i]) same = false;
        if (u->uuid[i] != want[15 - i]) reversed = false;
    }
    return same || reversed;
}

static bool uuidIsCccd(const BtdrvGattAttributeUuid *u) {
    if (u->size == 2) return u->uuid[0] == 0x02 && u->uuid[1] == 0x29;
    // 00002902-0000-1000-8000-00805f9b34fb, als de stack hem uitgeschreven teruggeeft
    static const u8 full[16] = { 0,0,0x29,0x02,0,0,0x10,0,0x80,0,0,0x80,0x5f,0x9b,0x34,0xfb };
    return uuidIs(u, full);
}

// ---------------------------------------------------------------- binnenkomende data (eigen thread)

u32 linkBatteryLevel(u16 mv) {
    return mv == 0 || mv >= 3950 ? 4 : mv >= 3800 ? 3 : mv >= 3650 ? 2 : mv >= 3500 ? 1 : 0;
}

static void onInput(Jc2Side side, const u8 *data, size_t size) {
    Jc2Report r;
    if (!jc2_parse_report(data, size, &r)) return;
    VpadHalf half = { .connected = true, .buttons = jc2_map_buttons(r.buttons, side), .battery = linkBatteryLevel(r.battery_mv) };

    mutexLock(&g_lock);
    Device *d = &g_dev[side];
    if (!d->stick_seen) {
        logHex("first input report", data, size);
        d->stick_seen = true;
        // Voorlopig midden, tot de fabriekskalibratie gelezen is
        if (!d->info.cal.valid) jc2_default_stick_cal(r.stick_x[side], r.stick_y[side], &d->info.cal);
    }
    jc2_apply_stick_cal(&d->info.cal, r.stick_x[side], r.stick_y[side], &half.stick.x, &half.stick.y);
    if (r.has_motion) {
        half.motion = true;
        motionUpdate(&d->motion, &r, half.accel, half.rate);
        if (++d->motion_reports == 200) logf_("motion %s: accel %d %d %d, gyro %d %d %d, gyro rest %.1f %.1f %.1f", sideName(side),
            r.accel[0], r.accel[1], r.accel[2], r.gyro[0], r.gyro[1], r.gyro[2], d->motion.bias[0], d->motion.bias[1], d->motion.bias[2]);
    }
    d->info.report = r;
    d->info.stick = half.stick;
    d->info.reports++;
    d->last_input = armGetSystemTick();
    const bool ready = d->info.state == Link_Ready;
    // SL + SR 3 seconden vasthouden: loskoppelen, zodat er weer (samen met een tweede) gekoppeld kan worden
    const u32 combo = side == JC2_LEFT ? JC2_BTN_L_SL | JC2_BTN_L_SR : JC2_BTN_R_SL | JC2_BTN_R_SR;
    const u64 now = armGetSystemTick();
    if (!ready || (r.buttons & combo) != combo) d->combo_since = 0;
    else if (!d->combo_since) d->combo_since = now;
    else if (d->combo_since != UINT64_MAX && armTicksToNs(now - d->combo_since) >= 3000000000ull) {
        d->combo_since = UINT64_MAX; // pas opnieuw na loslaten
        g_drop_request = true;
    }
    // Binnen het slot, zodat een gelijktijdige verbreking altijd als laatste aankomt
    if (ready) vpadSetHalf(side, &half);
    mutexUnlock(&g_lock);
}

static void onOperation(const BtdrvBleClientGattOperationInfo *op) {
    // Trilpakketten gaan los van de rest; hun bevestiging mag niet voor die van een commando worden aangezien
    if (op->unk_x8 != GATT_OP_NOTIFICATION && (uuidIs(&op->uuid1, UUID_RUMBLE[0]) || uuidIs(&op->uuid1, UUID_RUMBLE[1]))) {
        static u32 rumble_errors;
        if (op->unk_x0 != 0 && rumble_errors++ < 5) logf_("rumble write failed: %u", op->unk_x0);
        return;
    }
    static u32 logged;
    if (logged < 60 && !(op->unk_x8 == GATT_OP_NOTIFICATION && uuidIs(&op->uuid1, UUID_INPUT))) {
        logged++;
        logf_("GATT-event: type %u result %u connection %u channel %02x..%02x size %lu", op->unk_x8, op->unk_x0, op->unk_x4,
            op->uuid1.uuid[0], op->uuid1.uuid[15], (unsigned long)op->size);
    }
    if (op->unk_x8 != GATT_OP_NOTIFICATION) {
        // Resultaat van een eigen schrijfactie. unk_x0: 0 = gelukt
        if (op->unk_x0 != 0) logf_("GATT operation type %u failed: %u", op->unk_x8, op->unk_x0);
        g_op_result = op->unk_x0;
        g_op_conn = op->unk_x4;
        g_op_count++;
        return;
    }

    int side = -1;
    mutexLock(&g_lock);
    for (int s = 0; s < JC2_SIDES; s++)
        if (g_dev[s].info.state != Link_None && g_dev[s].conn == op->unk_x4) side = s;
    if (side >= 0 && uuidIs(&op->uuid1, UUID_RESPONSE)) {
        Device *d = &g_dev[side];
        d->response_size = op->size < sizeof(d->response) ? op->size : sizeof(d->response);
        memcpy(d->response, op->data, d->response_size);
        d->response_count++;
    }
    mutexUnlock(&g_lock);

    if (side < 0) {
        static u32 warned;
        if (warned++ < 5) logf_("notification from unknown connection %u", op->unk_x4);
    } else if (uuidIs(&op->uuid1, UUID_INPUT)) {
        onInput(side, op->data, op->size);
    }
}

static void eventThread(void *arg) {
    static BtdrvBleClientGattOperationInfo op;
    u32 errors = 0;
    while (g_run) {
        if (R_FAILED(eventWait(&g_op_event, 100000000ull))) continue;
        Result rc = btdevGetGattOperationResult(&op);
        if (R_FAILED(rc)) {
            if (errors++ < 10) logf_("btdevGetGattOperationResult: 0x%x", rc);
            continue;
        }
        onOperation(&op);
    }
}

// ---------------------------------------------------------------- verbinden (eigen thread)

static bool isConnected(const BtdrvAddress *addr, u32 *conn) {
    BtdrvBleConnectionInfo list[4] = {0};
    u8 total = 0;
    if (R_FAILED(bleConnections(list, 4, &total))) return false;
    for (int i = 0; i < total && i < 4; i++) {
        if (list[i].connection_handle != INVALID_CONN && memcmp(&list[i].addr, addr, sizeof(*addr)) == 0) {
            *conn = list[i].connection_handle;
            return true;
        }
    }
    return false;
}

static bool stillThere(Jc2Side s) {
    u32 conn;
    // btm kent een rauwe verbinding niet; dan telt alleen of er nog invoer komt
    if (g_dev[s].raw) return armTicksToNs(armGetSystemTick() - g_dev[s].last_input) < 3000000000ull;
    return isConnected(&g_dev[s].addr, &conn);
}

static void disconnectDevice(Jc2Side s) {
    if (g_dev[s].conn == INVALID_CONN) return;
    if (g_dev[s].raw) btdrvDisconnectGattServer(g_dev[s].conn);
    else bleDisconnect(g_dev[s].conn);
}

static int connectedCount(void) {
    int n = 0;
    for (int s = 0; s < JC2_SIDES; s++) n += g_dev[s].info.state != Link_None;
    return n;
}

static void clearDevice(Jc2Side side) {
    mutexLock(&g_lock);
    memset(&g_dev[side], 0, sizeof(g_dev[side]));
    g_dev[side].conn = INVALID_CONN;
    vpadSetHalf(side, &(VpadHalf){0});
    mutexUnlock(&g_lock);
}

static void dropDevice(Jc2Side side, const char *why) {
    // Genoeg om te zien of de Joy-Con stil viel, of dat HOS een werkende verbinding verbrak
    const Device *d = &g_dev[side];
    if (d->last_input) logf_("Joy-Con 2 (%s) disconnected: %s (%u reports, last one %lu ms ago, battery %u mV, controller menu %s)", sideName(side), why,
        d->info.reports, (unsigned long)(armTicksToNs(armGetSystemTick() - d->last_input) / 1000000), d->info.report.battery_mv, menuOpen() ? "open" : "closed");
    else logf_("Joy-Con 2 (%s) disconnected: %s", sideName(side), why);
    clearDevice(side);
}

// ---- onthouden Joy-Cons: een bekend adres is te roepen zonder te zoeken, dus ook als de andere al verbonden is

static void loadKnown(void) {
    FILE *f = fopen(KNOWN_PATH, "r");
    if (!f) return;
    char name;
    unsigned a[6];
    while (fscanf(f, " %c %2x:%2x:%2x:%2x:%2x:%2x", &name, &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) == 7) {
        const Jc2Side s = name == 'L' ? JC2_LEFT : JC2_RIGHT;
        for (int i = 0; i < 6; i++) g_known[s].addr.address[i] = a[i];
        g_known[s].ok = true;
    }
    fclose(f);
    logf_("known Joy-Con 2: %s%s", g_known[JC2_LEFT].ok ? "L " : "", g_known[JC2_RIGHT].ok ? "R" : "");
}

static void saveKnown(void) {
    static BtdrvAddress saved[JC2_SIDES];
    if (!memcmp(&saved[0], &g_known[0].addr, sizeof(saved[0])) && !memcmp(&saved[1], &g_known[1].addr, sizeof(saved[1]))) return;
    FILE *f = fopen(KNOWN_PATH, "w");
    if (!f) return;
    for (int s = 0; s < JC2_SIDES; s++) {
        const u8 *a = g_known[s].addr.address;
        if (g_known[s].ok) fprintf(f, "%s %02x:%02x:%02x:%02x:%02x:%02x\n", sideName(s), a[0], a[1], a[2], a[3], a[4], a[5]);
        saved[s] = g_known[s].addr;
    }
    fclose(f);
}

static void remember(Jc2Side side, BtdrvAddress addr) {
    g_known[side].addr = addr;
    g_known[side].ok = true;
}

// Kan een oproep van net nog alsnog beantwoord zijn? Dan mag er niet gezocht worden; adoptOpen neemt hem over.
static bool knownOpen(void) {
    u32 conn;
    for (int s = 0; s < JC2_SIDES; s++) if (g_known[s].ok && isConnected(&g_known[s].addr, &conn)) return true;
    return false;
}

static bool scanFor(Jc2Side side, BtdrvAddress *out, u32 ms, bool retry) {
    static BtdrvBleScanResult results[10];
    static Result last_start = 1, last_get = 1;
    BtdrvBleAdvertisePacketParameter param = { .company_id = JC2_COMPANY_ID };
    jc2_scan_pattern(side, param.pattern_data);
    if (knownOpen()) return false;

    Result rc = bleStartScan(param);
    for (int i = 0; retry && R_FAILED(rc) && i < 20 && active(); i++) { sleepMs(100); rc = bleStartScan(param); }
    static u32 start_logs;
    if (rc != last_start && start_logs++ < 30) logf_("start scan (%s, %s): 0x%x", sideName(side), g_sys ? "btm" : "btm:u", rc);
    last_start = rc;
    g_scan_refused = R_FAILED(rc);
    if (R_FAILED(rc)) { sleepMs(500); return false; }

    bool found = false;
    static u32 logged;
    static BtdrvAddress last_logged;
    for (u32 t = 0; t < ms && active() && !found; t += 200) {
        sleepMs(200);
        if (knownOpen()) break;
        u8 total = 0;
        rc = bleScanResults(results, 10, &total);
        static u32 get_logs;
        if (rc != last_get && get_logs++ < 30) logf_("scan results: 0x%x", rc);
        last_get = rc;
        if (R_FAILED(rc)) continue;
        for (int i = 0; i < total && i < 10 && !found; i++) {
            Jc2Side s; bool pairing;
            // De indeling van dit struct is maar half gedocumenteerd, dus de advertentie wordt opgezocht
            bool match = jc2_match_advertisement((const u8 *)&results[i], sizeof(results[i]), &s, &pairing);
            if (logged < 30 && memcmp(&last_logged, &results[i].addr, sizeof(last_logged)) != 0) {
                logged++;
                last_logged = results[i].addr;
                logHex(match ? "scan result (Joy-Con 2)" : "scan result (unknown)", &results[i], 80);
            }
            if (match) g_adv_seen = true;
            if (match && s == side && pairing) {
                *out = results[i].addr;
                found = true;
            }
        }
    }
    bleStopScan();
    return found;
}

static bool waitOperation(u32 before, u32 ms) {
    for (u32 t = 0; t < ms && active(); t += 5) {
        if (g_op_count != before) return true;
        sleepMs(5);
    }
    return false;
}

static bool subscribe(const GattChar *c, const char *name) {
    static BtmGattDescriptor desc[MAX_ATTR];
    Result rc = btLeClientRegisterNotification(c->conn, true, &c->service, &c->id);
    logf_("register notifications (%s): 0x%x", name, rc);

    BtdrvGattId cccd = { .uuid = { .size = 2, .uuid = { 0x02, 0x29 } } };
    u8 total = 0;
    Result rc2 = bleDescriptors(c->conn, c->handle, desc, MAX_ATTR, &total);
    bool found = false;
    for (int i = 0; R_SUCCEEDED(rc2) && i < total && i < MAX_ATTR; i++)
        if (uuidIsCccd(&desc[i].uuid)) { cccd.uuid = g_layout.cccd = desc[i].uuid; found = true; }
    if (!found && g_layout.cccd.size) cccd.uuid = g_layout.cccd;
    else if (!found) logf_("CCCD (%s) not listed (0x%x, %u entries), using default UUID", name, rc2, total);

    const u8 on[2] = { 1, 0 };
    const u32 before = g_op_count;
    rc2 = btLeClientWriteDescriptor(c->conn, true, &c->service, &c->id, &cccd, on, sizeof(on), 0);
    const bool answered = R_SUCCEEDED(rc2) && waitOperation(before, 2000);
    logf_("CCCD (%s): 0x%x, reply %s", name, rc2, !answered ? "none" : g_op_result ? "error" : "ok");
    return R_SUCCEEDED(rc) && R_SUCCEEDED(rc2);
}

// Stuurt een commando en wacht op het antwoord. Geeft de lengte van het antwoord, 0 = geen.
static size_t command(Jc2Side side, const GattChar *c, const u8 *cmd, size_t size, u8 *resp, size_t cap) {
    mutexLock(&g_lock);
    u32 before = g_dev[side].response_count;
    mutexUnlock(&g_lock);

    Result rc = btLeClientWriteCharacteristic(c->conn, true, &c->service, &c->id, cmd, size, 0, false);
    if (R_FAILED(rc)) { logf_("command %02x/%02x: 0x%x", cmd[0], cmd[3], rc); return 0; }

    for (int t = 0; t < 1000 && active(); t += 5) {
        sleepMs(5);
        size_t n = 0;
        mutexLock(&g_lock);
        Device *d = &g_dev[side];
        if (d->response_count != before && d->response_size >= 8 && d->response[0] == cmd[0] && d->response[3] == cmd[3]) {
            n = d->response_size < cap ? d->response_size : cap;
            memcpy(resp, d->response, n);
        }
        mutexUnlock(&g_lock);
        if (n) return n;
    }
    logf_("command %02x/%02x: no reply", cmd[0], cmd[3]);
    return 0;
}

static bool readFlash(Jc2Side side, const GattChar *c, u32 address, u8 length, u8 *out) {
    u8 cmd[16], resp[0x100];
    size_t n = command(side, c, cmd, jc2_build_flash_read(cmd, sizeof(cmd), address, length), resp, sizeof(resp));
    const u8 *data = n ? jc2_flash_response(resp, n, address, length) : NULL;
    if (n && !data) logHex("unexpected flash reply", resp, n);
    if (data) memcpy(out, data, length);
    return data != NULL;
}

static void configure(Jc2Side side, const GattChar *c) {
    u8 cmd[24], resp[0x100], buf[16];

    // Stick: eigen kalibratie van de gebruiker, anders die van de fabriek, anders het gemeten midden
    Jc2StickCal cal = {0};
    if (readFlash(side, c, JC2_FLASH_USER_STICK, 11, buf) && buf[0] == 0xB2 && buf[1] == 0xA1) jc2_parse_stick_cal(buf + 2, &cal);
    if (!cal.valid && readFlash(side, c, JC2_FLASH_FACTORY_STICK, 9, buf)) jc2_parse_stick_cal(buf, &cal);
    if (cal.valid) {
        mutexLock(&g_lock);
        g_dev[side].info.cal = cal;
        g_dev[side].info.factory_cal = true;
        mutexUnlock(&g_lock);
        logf_("stick calibration: center %u,%u max %u,%u min %u,%u", cal.center_x, cal.center_y, cal.max_x, cal.max_y, cal.min_x, cal.min_y);
    } else {
        logf_("no stick calibration, using measured center");
    }

    if (readFlash(side, c, JC2_FLASH_GYRO_BIAS, 16, buf)) {
        mutexLock(&g_lock);
        const bool ok = motionSetFactoryBias(&g_dev[side].motion, buf);
        mutexUnlock(&g_lock);
        logf_("gyro calibration: %s", ok ? "read" : "not usable");
    }

    // Knoppen + sticks + bewegingssensor
    const u8 features[4] = { 0x07 };
    command(side, c, cmd, jc2_build_command(cmd, sizeof(cmd), 0x0C, 0x02, features, 4), resp, sizeof(resp));
    command(side, c, cmd, jc2_build_command(cmd, sizeof(cmd), 0x0C, 0x04, features, 4), resp, sizeof(resp));
    // Spelerlampje 1: zichtbaar teken dat de verbinding compleet is
    const u8 leds[8] = { 0x01 };
    command(side, c, cmd, jc2_build_command(cmd, sizeof(cmd), 0x09, 0x07, leds, 8), resp, sizeof(resp));
}

static bool bringUp(Jc2Side side, const BtdrvAddress *addr, u32 conn);

// Standaard de instelling die op firmware 22.5.0 bewezen goed werkt. Krijgt op nieuwere firmware (gezien op 23.0.1) de ene
// Joy-Con bijna alle radiotijd en de andere bijna niets, dan een beurt van beperkte lengte per 15 ms (in stappen van
// 0,625 ms). Gemeten en opgelost door SleepyDarlin, issue 1 op GitHub.
static void setRadioTime(Jc2Side side, u16 ce_length) {
    if (!g_btdrv_ok) return;
    const BtdrvBleConnectionParameter p = { .min_conn_interval = ce_length ? 12 : 8, .max_conn_interval = 12,
        .min_ce_length = ce_length, .max_ce_length = ce_length, .supervision_tout = 300 };
    const Result rc = btdrvSetBleConnectionParameter(g_dev[side].addr, &p, false);
    static u32 logged;
    if (logged++ < 20) logf_("radio time %s: %u, 0x%x", sideName(side), ce_length, rc);
    g_dev[side].ce_length = ce_length;
}

// Af en toe nakijken of beide Joy-Cons genoeg reports sturen (normaal zo'n 66 per seconde)
static void checkRate(Jc2Side side) {
    Device *d = &g_dev[side];
    const u64 now = armGetSystemTick(), ns = armTicksToNs(now - d->rate_since);
    if (d->rate_since && ns < 3000000000ull) return;
    mutexLock(&g_lock);
    const u32 reports = d->info.reports, rate = d->rate_since ? (u32)((reports - d->rate_reports) * 1000000000ull / ns) : 66;
    d->rate_reports = reports;
    d->rate_since = now;
    mutexUnlock(&g_lock);
    if (rate >= 50 && rate <= 130) return;
    if (armTicksToNs(now - d->last_input) > 500000000ull) return; // helemaal stil: dan valt hij weg, daar helpt dit niet tegen
    static u32 logged;
    if (logged++ < 20) logf_("Joy-Con 2 (%s) sends %u reports per second, adjusting", sideName(side), rate);
    setRadioTime(side, d->ce_length == 4 ? 6 : 4);
}

static bool setupDevice(Jc2Side side, const BtdrvAddress *addr, u32 conn) {
    static BtmGattService services[MAX_ATTR];
    static BtmGattCharacteristic chars[MAX_ATTR];
    u8 total = 0;
    int si = -1;

    // HOS inventariseert de services zelf na het verbinden
    for (int t = 0; t < 10000 && si < 0; t += 100) {
        u32 now;
        if (!active()) return false;
        if (!isConnected(addr, &now)) { logf_("connection lost during discovery"); return false; }
        if (R_SUCCEEDED(bleServices(conn, services, MAX_ATTR, &total)))
            for (int i = 0; i < total && i < MAX_ATTR; i++)
                if (uuidIs(&services[i].uuid, UUID_SERVICE)) si = i;
        if (si < 0) sleepMs(100);
    }
    logf_("%u services, input service: %s", total, si >= 0 ? "found" : "NOT found");
    if (si < 0) return false;
    logHex("service", &services[si], sizeof(services[si]));

    GattChar input = {0}, cmd = {0}, resp = {0}, rumble = {0};
    Result rc = bleCharacteristics(conn, services[si].handle, chars, MAX_ATTR, &total);
    for (int i = 0; R_SUCCEEDED(rc) && i < total && i < MAX_ATTR; i++) {
        GattChar *c = uuidIs(&chars[i].uuid, UUID_INPUT) ? &input : uuidIs(&chars[i].uuid, UUID_COMMAND) ? &cmd :
                      uuidIs(&chars[i].uuid, UUID_RESPONSE) ? &resp : uuidIs(&chars[i].uuid, UUID_RUMBLE[side]) ? &rumble : NULL;
        if (!c) continue;
        logHex(c == &input ? "input" : c == &cmd ? "command" : c == &rumble ? "rumble" : "response", &chars[i], sizeof(chars[i]));
        *c = (GattChar){ .conn = conn, .handle = chars[i].handle,
            .service = { .instance_id = (u8)services[si].instance_id, .uuid = services[si].uuid },
            .id = { .instance_id = (u8)chars[i].instance_id, .uuid = chars[i].uuid } };
    }
    logf_("characteristics: 0x%x, %u found, input %d command %d response %d", rc, total, input.handle != 0, cmd.handle != 0, resp.handle != 0);
    if (!input.handle) return false;
    g_layout.input = input;
    g_layout.cmd = cmd;
    g_layout.resp = resp;
    g_layout.rumble = rumble;
    g_layout.valid = cmd.handle && resp.handle;
    return bringUp(side, addr, conn);
}

static bool bringUp(Jc2Side side, const BtdrvAddress *addr, u32 conn) {
    const bool raw = g_dev[side].raw;
    GattChar input = g_layout.input, cmd = g_layout.cmd, resp = g_layout.resp;
    input.conn = cmd.conn = resp.conn = conn;

    // Alleen het UUID van het trillen verschilt tussen links en rechts; de rauwe route kent alleen dat van de eerste
    GattChar rumble = g_layout.rumble;
    rumble.conn = conn;
    if (rumble.handle && !uuidIs(&rumble.id.uuid, UUID_RUMBLE[side])) {
        const bool reversed = rumble.id.uuid.uuid[0] == UUID_RUMBLE[!side][15];
        for (int i = 0; i < 16; i++) rumble.id.uuid.uuid[i] = UUID_RUMBLE[side][reversed ? 15 - i : i];
    }
    mutexLock(&g_lock);
    g_dev[side].cmd = cmd;
    g_dev[side].rumble = rumble;
    g_dev[side].leds = 0x01; // zie configure
    mutexUnlock(&g_lock);

    // Een volledig report is 63 bytes; de standaard-MTU laat er 20 door (genoeg voor knoppen en sticks)
    u16 mtu = 0;
    Result rc = raw ? btdrvConfigureAttMtu(conn, 0x100) : bleSetMtu(conn, 0x100);
    if (raw) sleepMs(300); // de uitkomst krijgt alleen btm te zien
    for (int t = 0; !raw && R_SUCCEEDED(rc) && t < 3000 && mtu < 66 && active(); t += 100) {
        sleepMs(100);
        bleGetMtu(conn, &mtu);
    }
    logf_("MTU: 0x%x, now %u", rc, mtu);

    setRadioTime(side, 0);

    // Zonder dit pad levert HOS de meldingen van deze service niet bij ons af
    const BtmBleDataPath path = { .unk_x0 = 0, .uuid = input.service.uuid };
    logf_("data path: 0x%x", bleDataPath(&path));

    mutexLock(&g_lock);
    g_dev[side].info.mtu = mtu;
    mutexUnlock(&g_lock);

    if (resp.handle) subscribe(&resp, "response");
    if (cmd.handle) configure(side, &cmd);
    subscribe(&input, "input");

    // Het enige dat telt: komt er invoer binnen?
    for (int t = 0; t < 4000 && active(); t += 50) {
        LinkInfo info;
        linkGet(side, &info);
        if (info.reports) return true;
        sleepMs(50);
    }
    logf_("no input received");
    return false;
}

static void beginDevice(Jc2Side side, BtdrvAddress addr) {
    g_activity = "connecting";
    mutexLock(&g_lock);
    memset(&g_dev[side], 0, sizeof(g_dev[side]));
    g_dev[side].conn = INVALID_CONN;
    g_dev[side].addr = addr;
    g_dev[side].info.state = Link_Connecting;
    mutexUnlock(&g_lock);
}

static bool connectedAs(Jc2Side side, u32 conn, bool raw) {
    logf_("connected, handle 0x%x%s", conn, raw ? " (raw)" : "");
    mutexLock(&g_lock);
    g_dev[side].conn = conn;
    g_dev[side].raw = raw;
    g_dev[side].info.state = Link_Setup;
    mutexUnlock(&g_lock);
    return true;
}

static bool waitConnected(Jc2Side side, u32 ms) {
    u32 conn;
    for (u32 t = 0; t < ms && active(); t += 100) {
        sleepMs(100);
        if (isConnected(&g_dev[side].addr, &conn)) return connectedAs(side, conn, false);
    }
    return false;
}

static bool connectFirst(Jc2Side side, BtdrvAddress addr, u32 ms) {
    beginDevice(side, addr);
    const Result rc = bleConnect(addr);
    logf_("connect %s via %s: 0x%x", sideName(side), g_sys ? "btm" : "btm:u", rc);
    if (R_SUCCEEDED(rc) && waitConnected(side, ms)) return true;
    dropDevice(side, "connecting failed");
    return false;
}

// Bestaat deze verbinding? Zo ja, dan beantwoordt de Joy-Con het aanzetten van de antwoordmeldingen.
static bool probe(u32 conn) {
    const GattChar *c = &g_layout.resp;
    const BtdrvGattId cccd = { .uuid = g_layout.cccd };
    const u8 on[2] = { 1, 0 };
    if (R_FAILED(btLeClientRegisterNotification(conn, true, &c->service, &c->id))) return false;
    const u32 before = g_op_count;
    if (R_FAILED(btLeClientWriteDescriptor(conn, true, &c->service, &c->id, &cccd, on, sizeof(on), 0))) return false;
    return waitOperation(before, 400) && g_op_result == 0 && g_op_conn == conn;
}

// Laatste redmiddel voor de tweede Joy-Con: rechtstreeks aan de Bluetooth-driver vragen, op een van de registraties die
// btm daar al heeft (3 en hoger, ervaring uit de MissionControl-forks). Alleen btm hoort het verbindingsnummer, maar de
// Broadcom-stack bouwt dat op als (plek << 8) | registratie, en de eerste verbinding zit op plek 0.
static bool connectRaw(Jc2Side side) {
    if (!g_btdrv_ok || !g_layout.valid || !g_layout.cccd.size) return false;
    const BtdrvAddress addr = g_dev[side].addr;
    for (int n = 0; n < 5 && active(); n++) {
        const u8 client = n < 4 ? 4 + n : 3;
        const Result rc = btdrvConnectGattServer(client, addr, true, 0);
        logf_("raw connect, client %u: 0x%x", client, rc);
        if (R_FAILED(rc)) continue;
        for (int t = 0; t < 3500 && active(); t += 250) {
            u32 conn;
            sleepMs(250);
            if (isConnected(&addr, &conn)) return connectedAs(side, conn, false); // btm heeft hem overgenomen
            conn = 0x100u | client;
            if (t >= 1000 && probe(conn)) return connectedAs(side, conn, true);
        }
        logf_("no link, cancel: 0x%x", btdrvCancelConnectGattServer(client, addr, true));
    }
    return false;
}

// btm weigerde de tweede (0x668f) toen de eerste nog ingesteld werd; daarom pas daarna, en een paar keer.
static bool connectSecond(Jc2Side side, BtdrvAddress addr) {
    beginDevice(side, addr);
    BtmGattClientConditionList list;
    if (g_sys && R_SUCCEEDED(btmBleGetGattClientConditionList(&list))) logHex("btm GATT clients", &list, sizeof(list));

    Result rc = 1, last = 0;
    for (int i = 0; i < 8 && R_FAILED(rc) && active(); i++) {
        if (i) sleepMs(400);
        rc = bleConnect(addr);
        if (rc != last) logf_("connect second via %s, attempt %d: 0x%x", g_sys ? "btm" : "btm:u", i + 1, rc);
        last = rc;
    }
    if (R_SUCCEEDED(rc) && waitConnected(side, 5000)) return true;
    if (g_sys && g_user_ok && active()) {
        rc = btmuBleConnect(addr);
        logf_("connect second via btm:u: 0x%x", rc);
        if (R_SUCCEEDED(rc) && waitConnected(side, 5000)) return true;
    }
    if (active() && connectRaw(side)) return true;
    dropDevice(side, "connecting failed");
    return false;
}

static void finishDevice(Jc2Side side) {
    const BtdrvAddress addr = g_dev[side].addr;
    const u32 conn = g_dev[side].conn;
    g_activity = "setting up";
    if (g_dev[side].raw ? !bringUp(side, &addr, conn) : !setupDevice(side, &addr, conn)) {
        disconnectDevice(side);
        dropDevice(side, "setup failed");
        return;
    }
    mutexLock(&g_lock);
    g_dev[side].info.state = Link_Ready;
    mutexUnlock(&g_lock);
    g_route_proven = true;
    logf_("Joy-Con 2 (%s) ready", sideName(side));
    remember(side, addr);
    saveKnown();
    rejoinSoon();
}

static void kickRadio(void) {
    // Op sommige consoles staat BLE uit. Aanzetten herstart Bluetooth kort; gewone controllers vallen even weg.
    g_radio_kicked = true;
    if (!g_btdrv_ok) return;
    g_activity = "enabling BLE radio (controllers drop briefly)";
    logf_("btdrvEnableBle: 0x%x", btdrvEnableBle());
    for (int i = 0; i < 80 && active(); i++) sleepMs(100);
}

// Alleen als de huidige route het zoeken zelf weigert: op firmware 22.5.0 werkt btm, terwijl btm:u vanaf de achtergrond wel
// verbindt maar de MTU weigert (0x5528f), en dan komt er geen invoer binnen.
static void switchRoute(void) {
    if (!g_scan_refused || menuSearching() || g_route_proven || !g_sys_ok || !g_user_ok) return;
    g_sys = !g_sys;
}

static void disconnectAll(const char *why) {
    for (int s = 0; s < JC2_SIDES; s++) {
        disconnectDevice(s);
        if (g_dev[s].info.state != Link_None) dropDevice(s, why);
    }
}

// Voor de slaapstand: pas verder als de verbindingen echt weg zijn, want verbreken loopt na de aanvraag nog even door
static void disconnectForSleep(void) {
    BtdrvAddress addr[JC2_SIDES];
    bool wait[JC2_SIDES];
    for (int s = 0; s < JC2_SIDES; s++) {
        addr[s] = g_dev[s].addr;
        wait[s] = g_dev[s].conn != INVALID_CONN;
    }
    disconnectAll("sleep");
    u32 conn;
    for (int t = 0; t < 1500; t += 50) {
        bool busy = false;
        for (int s = 0; s < JC2_SIDES; s++) busy |= wait[s] && isConnected(&addr[s], &conn);
        if (!busy) return;
        sleepMs(50);
    }
}

// ---------------------------------------------------------------- controllermenu ("Houvast/volgorde wijzigen")

static bool menuOpen(void) {
    u64 pid;
    return g_menu_ok && R_SUCCEEDED(pmdmntGetProcessId(&pid, CONTROLLER_APPLET_ID));
}

static bool menuSearching(void) {
    bool on = false;
    return g_menu_ok && R_SUCCEEDED(btmsysIsGamepadPairingStarted(&on)) && on;
}

// Zolang het menu open is zoekt HOS onafgebroken naar gewone controllers, en dan weigert de radio BLE. Daarom
// zetten we dat zoeken steeds kort stil. Waar = stilgezet, dus menuGiveBack() is nodig.
static bool menuTakeRadio(void) {
    if (!menuOpen() || !menuSearching()) return false;
    const Result rc = btmsysCancelGamepadPairing();
    static u32 logged;
    if (logged++ < 10) logf_("controller menu open, taking over the radio: 0x%x", rc);
    return R_SUCCEEDED(rc);
}

static void menuGiveBack(void) {
    if (!menuOpen() || menuSearching()) return;
    const Result rc = btmsysStartGamepadPairing();
    static u32 logged;
    if (logged++ < 10) logf_("controller menu searches again: 0x%x", rc);
    g_we_restarted = R_SUCCEEDED(rc);
}

// Is het menu net gesloten terwijl wij het zoeken hervatten, dan zou dat eindeloos doorgaan
static void menuCleanUp(void) {
    if (!g_we_restarted || menuOpen()) return;
    g_we_restarted = false;
    if (menuSearching()) logf_("stopped leftover search: 0x%x", btmsysCancelGamepadPairing());
}

// Zoekt een ronde en verbindt wat gevonden is. Zoeken tijdens een BLE-verbinding laat de Bluetooth-stack crashen
// (ervaring uit andere projecten), dus de tweede Joy-Con wordt opgezocht voordat de eerste verbonden wordt.
static bool searchRound(void) {
    static Jc2Side next = JC2_LEFT;
    BtdrvAddress addr[JC2_SIDES];
    bool found[JC2_SIDES] = { false, false };
    const bool took_radio = menuTakeRadio();

    g_activity = "searching: hold SYNC on the Joy-Con 2";
    for (int tries = 0; tries < 2 && !found[0] && !found[1] && active(); tries++) {
        const Jc2Side side = next;
        next = side == JC2_LEFT ? JC2_RIGHT : JC2_LEFT;
        found[side] = scanFor(side, &addr[side], 3000, took_radio);
        if (found[side]) remember(side, addr[side]);
    }
    const bool any = found[0] || found[1];
    if (any && active()) {
        Jc2Side first = found[JC2_LEFT] ? JC2_LEFT : JC2_RIGHT, other = first == JC2_LEFT ? JC2_RIGHT : JC2_LEFT;
        logf_("%s found, still looking for %s", sideName(first), sideName(other));
        g_activity = "one found, hold SYNC on the second one (or wait)";
        // Een bekende kan er later nog bij (zie rejoin); alleen een nieuwe moet nu gevonden worden
        found[other] = scanFor(other, &addr[other], g_known[other].ok ? 2500 : 8000, true);
        if (found[other]) remember(other, addr[other]);
        logf_("second one %s", found[other] ? "found too" : "not found, continuing with one");
        if (found[other] && g_last_failed == (int)first) { const Jc2Side t = first; first = other; other = t; }
        g_last_failed = -1;
        if (active() && connectFirst(first, addr[first], 10000)) finishDevice(first);
        else if (active()) g_last_failed = first;
        if (found[other] && active()) {
            // Is de eerste mislukt, dan is dit gewoon de enige. Hij wacht in de Bluetooth-stack op zijn beurt tot die de
            // eerste opgeeft, na zo'n 17 seconden (gezien op firmware 22.5.0). Daarna krijgt de eerste via rejoin een nieuwe kans.
            const bool alone = g_dev[first].info.state != Link_Ready;
            if (alone ? connectFirst(other, addr[other], 15000) : connectSecond(other, addr[other])) finishDevice(other);
        }
    }
    if (took_radio) menuGiveBack();
    return any;
}

// Staat er nog een verbinding open van een eerdere poging of een vorige start? Dan die gebruiken: zoeken mag dan niet.
static bool adoptOpen(void) {
    bool any = false;
    for (int s = 0; s < JC2_SIDES && active(); s++) {
        u32 conn;
        if (g_dev[s].info.state != Link_None || !g_known[s].ok || !isConnected(&g_known[s].addr, &conn)) continue;
        logf_("%s is still connected, using that", sideName(s));
        beginDevice(s, g_known[s].addr);
        connectedAs(s, conn, false);
        finishDevice(s);
        any = true;
    }
    return any;
}

// Een van de twee is verbonden: de andere op zijn bekende adres blijven roepen, zonder te zoeken en zonder te wachten.
// Een tijdje na elke verandering, en zolang het controllermenu open is.
static void rejoin(void) {
    static bool took_radio;
    static u32 logged;
    const Jc2Side side = g_dev[JC2_LEFT].info.state == Link_Ready ? JC2_RIGHT : JC2_LEFT, other = side == JC2_LEFT ? JC2_RIGHT : JC2_LEFT;
    const LinkState state = g_dev[side].info.state;
    const u64 now = armGetSystemTick();
    if (g_dev[other].info.state != Link_Ready || state == Link_Ready || !g_known[side].ok) return;
    u32 conn;
    if (state == Link_Connecting) {
        const bool there = isConnected(&g_dev[side].addr, &conn);
        if (!there && now < g_rejoin_deadline) return;
        if (there) { connectedAs(side, conn, false); finishDevice(side); }
        else clearDevice(side);
        g_rejoin_next = armGetSystemTick() + armNsToTicks(3000000000ull);
        if (took_radio) menuGiveBack();
        took_radio = false;
        return;
    }
    if (now < g_rejoin_next || (now > g_rejoin_until && !menuOpen())) return;
    g_rejoin_next = now + armNsToTicks(3000000000ull);
    if (isConnected(&g_known[side].addr, &conn)) { // een vorige oproep is alsnog beantwoord
        beginDevice(side, g_known[side].addr);
        connectedAs(side, conn, false);
        finishDevice(side);
        return;
    }
    took_radio = menuTakeRadio();
    const Result rc = bleConnect(g_known[side].addr);
    if (logged++ < 30) logf_("calling %s while %s is connected: 0x%x", sideName(side), sideName(other), rc);
    if (R_SUCCEEDED(rc)) {
        beginDevice(side, g_known[side].addr);
        g_rejoin_deadline = now + armNsToTicks(18000000000ull); // iets langer dan de stack het zelf volhoudt
    } else if (took_radio) {
        menuGiveBack();
        took_radio = false;
    }
}

// De spelerlampjes op de Joy-Con gelijk houden met de speler die HOS eraan geeft
static void updateLeds(Jc2Side side) {
    const u8 leds = vpadPlayerLeds(side);
    if (!leds || leds == g_dev[side].leds || !g_dev[side].cmd.handle) return;
    g_dev[side].leds = leds; // ook als het mislukt niet blijven proberen
    u8 cmd[24], resp[0x100];
    const u8 data[8] = { leds };
    const GattChar c = g_dev[side].cmd;
    command(side, &c, cmd, jc2_build_command(cmd, sizeof(cmd), 0x09, 0x07, data, 8), resp, sizeof(resp));
}

void linkRumble(Jc2Side side, float low, float high) {
    mutexLock(&g_lock);
    Device *d = &g_dev[side];
    const bool ok = d->info.state == Link_Ready && d->rumble.handle;
    const GattChar c = d->rumble;
    const u8 counter = d->rumble_counter++;
    mutexUnlock(&g_lock);
    if (!ok) return;
    u8 data[JC2_RUMBLE_SIZE];
    jc2_build_rumble(data, counter, low, high);
    const Result rc = btLeClientWriteCharacteristic(c.conn, true, &c.service, &c.id, data, sizeof(data), 0, false);
    static u32 errors;
    if (R_FAILED(rc) && errors++ < 5) logf_("rumble %s: 0x%x", sideName(side), rc);
}

static void linkThread(void *arg) {
    int empty_scans = 0, ticks = 0;
    searchFast();
    while (g_run) {
        if (g_pause) {
            if (!g_paused) disconnectForSleep();
            g_activity = "paused (sleep)";
            g_drop_request = false;
            g_paused = true;
            sleepMs(50);
            continue;
        }
        if (g_paused) { g_paused = false; searchFast(); }
        menuCleanUp();

        if (g_drop_request) {
            g_drop_request = false;
            if (connectedCount()) { disconnectAll("SL + SR held"); searchFast(); sleepMs(500); }
        }
        for (int s = 0; s < JC2_SIDES; s++) {
            if (g_dev[s].info.state == Link_Ready && !stillThere(s)) { disconnectDevice(s); dropDevice(s, "connection lost"); linkRequestSearch(); }
        }
        const int n = connectedCount();
        if (n > 0) {
            rejoin();
            const bool l = g_dev[JC2_LEFT].info.state == Link_Ready, r = g_dev[JC2_RIGHT].info.state == Link_Ready;
            const bool calling = armGetSystemTick() < g_rejoin_until || menuOpen();
            g_activity = l && r ? "both connected" : !calling || !g_known[l ? JC2_RIGHT : JC2_LEFT].ok ? "one connected" :
                l ? "L connected, hold SYNC on R to add it" : "R connected, hold SYNC on L to add it";
            for (int s = 0; s < JC2_SIDES; s++) {
                if (g_dev[s].info.state != Link_Ready) continue;
                checkRate(s);
                if (ticks % 4 == s) updateLeds(s);
            }
            ticks++;
            sleepMs(250);
            continue;
        }

        const bool found = adoptOpen() || searchRound();
        empty_scans = found ? 0 : empty_scans + 1;
        if (found || !active()) continue;
        const bool menu = menuOpen();
        // Zolang nog niets gelukt is: na elke ronde de andere route proberen
        if (g_background) switchRoute();
        // Alleen als laatste redmiddel: op firmware 22.5.0 bleek het zoeken zonder dit al te werken. Niet op de
        // achtergrond, want het verbreekt ook gewone controllers.
        if (!g_background && empty_scans >= 8 && !g_adv_seen && !g_radio_kicked) kickRadio();
        if (menu) {
            for (int i = 0; i < 50 && active(); i++) sleepMs(100); // gewone controllers ook een kans geven
        } else if (g_background && armGetSystemTick() > g_fast_until) {
            // Na een kwartier rustiger zoeken, om andere controllers en de accu te ontzien; het menu openen telt direct
            for (int i = 0; i < 80 && active() && !menuOpen(); i++) sleepMs(100);
        }
    }
    if (menuOpen()) menuGiveBack();
    menuCleanUp();
}

bool linkPause(bool pause) {
    g_pause = pause;
    for (int t = 0; pause && g_run && !g_paused && t < 3000; t += 20) sleepMs(20);
    return !pause || g_paused;
}

static void closeServices(void) {
    if (g_btdrv_ok) btdrvExit();
    if (g_menu_ok) { btmsysExit(); pmdmntExit(); }
    if (g_sys_ok) btmExit();
    if (g_user_ok) btmuExit();
    btExit();
}

Result linkInit(bool background) {
    g_background = background;
    loadKnown();
    for (int s = 0; s < JC2_SIDES; s++) g_dev[s].conn = INVALID_CONN;
    Result rc = btInitialize();
    logf_("btInitialize: 0x%x", rc);
    if (R_FAILED(rc)) return rc;
    rc = btmuInitialize();
    logf_("btmuInitialize: 0x%x", rc);
    g_user_ok = R_SUCCEEDED(rc);
    if (background) {
        rc = btmInitialize();
        logf_("btmInitialize: 0x%x", rc);
        g_sys_ok = R_SUCCEEDED(rc);
        const Result rc_pm = pmdmntInitialize(), rc_bs = btmsysInitialize();
        logf_("controller menu tracking: 0x%x 0x%x", rc_pm, rc_bs);
        g_menu_ok = R_SUCCEEDED(rc_pm) && R_SUCCEEDED(rc_bs);
        if (!g_menu_ok) {
            if (R_SUCCEEDED(rc_pm)) pmdmntExit();
            if (R_SUCCEEDED(rc_bs)) btmsysExit();
        }
    }
    g_sys = g_sys_ok;
    if (!g_user_ok && !g_sys_ok) { closeServices(); return rc; }
    Result rc2 = btdrvInitialize();
    logf_("btdrvInitialize: 0x%x", rc2);
    g_btdrv_ok = R_SUCCEEDED(rc2);

    rc = btRegisterBleEvent(&g_op_event);
    logf_("btRegisterBleEvent: 0x%x", rc);
    if (R_SUCCEEDED(rc)) {
        g_run = true;
        rc = threadCreate(&g_event_thread, eventThread, NULL, NULL, 0x8000, 0x2B, -2);
        if (R_SUCCEEDED(rc)) {
            rc = threadCreate(&g_link_thread, linkThread, NULL, NULL, 0x8000, 0x2D, -2);
            if (R_FAILED(rc)) threadClose(&g_event_thread);
        }
        if (R_SUCCEEDED(rc)) {
            threadStart(&g_event_thread);
            threadStart(&g_link_thread);
            return 0;
        }
        logf_("threads: 0x%x", rc);
        g_run = false;
        eventClose(&g_op_event);
    }
    closeServices();
    return rc;
}

void linkExit(void) {
    if (!g_run) return;
    g_run = false;
    threadWaitForExit(&g_link_thread);
    threadWaitForExit(&g_event_thread);
    threadClose(&g_link_thread);
    threadClose(&g_event_thread);
    disconnectAll("stopped");
    eventClose(&g_op_event);
    closeServices();
}
