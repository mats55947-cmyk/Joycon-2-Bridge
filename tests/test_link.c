// Draait ble_link.c tegen twee nagebootste Joy-Con 2's.
#include "../source/ble_link.h"
#include "../source/log.h"
#include "../source/vpad.h"
#include <stdarg.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>

#define SPEED 5 // tijd loopt 5x zo snel
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static BtdrvBleClientGattOperationInfo q[256]; static int qh, qt;
static bool radio, path; static int scanning = -1; static volatile bool present[2] = { true, true }; static bool pairing[2] = { false, true };
static struct { bool conn, resp_on, input_on; u32 counter; } dev[2];
static VpadHalf pad[2]; static volatile int pad_calls[2]; static volatile u32 press[2];
static bool scan_while_connected; static volatile int late_scans;
#define RAW 0x105u
static volatile int raw_side = -1; static int second_mode; static u64 first_at; // second_mode: 0 = btm bezet tot de eerste ingesteld is, 1 = btm weigert altijd
static int sideOf(u32 c) { return c == RAW ? raw_side : c >= 1 && c <= 2 && (int)c - 1 != raw_side ? (int)c - 1 : -1; }
u64 armGetSystemTick(void);

void logf_(const char *f, ...) { va_list a; va_start(a, f); printf("   | "); vprintf(f, a); puts(""); va_end(a); }
void logHex(const char *l, const void *d, unsigned n) { (void)d; printf("   | %s (%u)\n", l, n); }
void vpadSetHalf(Jc2Side s, const VpadHalf *h) { pad[s] = *h; pad_calls[s]++; }

static u8 want_leds[2] = { 1, 1 }; static volatile u8 leds[2], rumble[2]; static volatile int rumbles, params; u8 vpadPlayerLeds(Jc2Side s) { return want_leds[s]; }
void svcSleepThread(s64 ns) { usleep(ns / 1000 / SPEED); }
Result threadCreate(Thread *t, void (*f)(void *), void *a, void *st, size_t n, int p, int c) { (void)st; (void)n; (void)p; (void)c; t->f = f; t->a = a; return 0; }
static void *tramp(void *t) { ((Thread *)t)->f(((Thread *)t)->a); return NULL; }
Result threadStart(Thread *t) { return pthread_create(&t->t, NULL, tramp, t); }
Result threadWaitForExit(Thread *t) { return pthread_join(t->t, NULL); }
Result threadClose(Thread *t) { (void)t; return 0; }
void eventClose(Event *e) { (void)e; }
Result eventWait(Event *e, u64 ns) {
    (void)e; struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += ns / SPEED; if (ts.tv_nsec >= 1000000000) { ts.tv_nsec -= 1000000000; ts.tv_sec++; }
    pthread_mutex_lock(&m); int r = 0; while (qh == qt && !r) r = pthread_cond_timedwait(&cv, &m, &ts); bool have = qh != qt; pthread_mutex_unlock(&m); return have ? 0 : 1;
}
static void uuid(BtdrvGattAttributeUuid *u, const char *hex) { u->size = 16; for (int i = 0; i < 16; i++) { unsigned v; sscanf(hex + i * 2, "%2x", &v); u->uuid[15 - i] = v; } } // little-endian
#define SVC  "ab7de9be89fe49ad828f118f09df7fd0"
#define IN   "ab7de9be89fe49ad828f118f09df7fd2"
#define CMD  "649d4ac98eb74e6caf441ea54fe5f005"
#define RESP "c765a961d9d84d36a20a5315b111836a"
static bool is(const BtdrvGattAttributeUuid *u, const char *h) { BtdrvGattAttributeUuid w; uuid(&w, h); return !memcmp(u->uuid, w.uuid, 16); }
static void push(int side, u8 type, const char *chr, const void *d, size_t n) {
    pthread_mutex_lock(&m); BtdrvBleClientGattOperationInfo *o = &q[qt++ % 256]; memset(o, 0, sizeof *o);
    o->unk_x4 = side == raw_side ? RAW : (u32)side + 1; o->unk_x8 = type; uuid(&o->uuid1, chr); o->size = n; if (n) memcpy(o->data, d, n);
    pthread_cond_signal(&cv); pthread_mutex_unlock(&m);
}
Result btdevGetGattOperationResult(BtdrvBleClientGattOperationInfo *o) { pthread_mutex_lock(&m); *o = q[qh++ % 256]; pthread_mutex_unlock(&m); return 0; }
Result btInitialize(void) { return 0; } void btExit(void) {} Result btdrvInitialize(void) { return 0; } void btdrvExit(void) {}
Result btdrvEnableBle(void) { radio = true; return 0; }
Result btdrvSetBleConnectionParameter(BtdrvAddress a, const BtdrvBleConnectionParameter *p, bool b) { (void)a; (void)b; params++; return p->min_ce_length != p->max_ce_length; }
Result btRegisterBleEvent(Event *e) { (void)e; return 0; }
static Result m_StartScan(BtdrvBleAdvertisePacketParameter p) { if (dev[0].conn || dev[1].conn) { scan_while_connected = true; late_scans++; } scanning = p.pattern_data[4] == 0x67 ? 0 : 1; return 0; }
static Result m_StopScan(void) { scanning = -1; return 0; }
static Result m_ScanResults(BtdrvBleScanResult *r, u8 n, u8 *t) {
    (void)n; *t = 0; int s = scanning; if (!radio || s < 0 || !present[s] || dev[s].conn) return 0;
    memset(r, 0, sizeof *r); r->addr.address[5] = s + 1;
    const u8 ad[] = { 2, 1, 6, 0xff, 0x53, 5, 1, 0, 3, 0x7e, 5, s ? 0x66 : 0x67, 0x20, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0x0f, 0,0,0,0,0,0,0 };
    memcpy(r->unk_x7, ad, sizeof ad); if (!pairing[s]) r->unk_x7[17] = 0x5f; *t = 1; return 0;
}
static volatile int deaf[2], connects[2];
static Result m_Connect(BtdrvAddress a) {
    if ((dev[0].conn || dev[1].conn) && (second_mode == 1 || armGetSystemTick() - first_at < 1500000000ull)) return 0x668f;
    const int s = a.address[5] - 1; connects[s]++; if (!present[s] || deaf[s] > 0) { deaf[s]--; return 0; } // aangenomen, maar er komt geen antwoord
    first_at = armGetSystemTick(); dev[s].conn = true; return 0;
}
Result btmBleGetGattClientConditionList(BtmGattClientConditionList *l) { memset(l, 0, sizeof *l); return 0; }
Result btdrvConnectGattServer(u8 c, BtdrvAddress a, bool d, u64 r) { if (c < 5) return 0x300c71; raw_side = a.address[5] - 1; dev[raw_side].conn = true; return 0; }
Result btdrvCancelConnectGattServer(u8 c, BtdrvAddress a, bool d) { return 0; } Result btdrvConfigureAttMtu(u32 c, u16 m) { return sideOf(c) < 0; }
Result btdrvDisconnectGattServer(u32 c) { int s = sideOf(c); if (s < 0) return 1; memset(&dev[s], 0, sizeof dev[0]); raw_side = -1; return 0; }
static Result m_Disconnect(u32 c) { if (sideOf(c) < 0) return 1; memset(&dev[c - 1], 0, sizeof dev[0]); return 0; }
static Result m_Conns(BtdrvBleConnectionInfo *l, u8 n, u8 *t) { (void)n; *t = 0; for (int s = 0; s < 2; s++) if (dev[s].conn && s != raw_side) { l[*t].connection_handle = s + 1; memset(&l[*t].addr, 0, 6); l[*t].addr.address[5] = s + 1; ++*t; } return 0; }
static Result m_Services(u32 c, BtmGattService *s, u8 n, u8 *t) { static int calls; if (++calls % 4) { *t = 0; return 0; } memset(s, 0, 2 * sizeof *s); uuid(&s[0].uuid, "00c5af5d19644e308f511956f96bd280"); s[0].handle = 1; uuid(&s[1].uuid, SVC); s[1].handle = 8; *t = 2; return 0; }
static const char *const chr[] = { IN, CMD, RESP, "289326cba471485da8f4240c14f18241", "fa19b0fbcd1f46a784a1bbb09e00c149" }; static const u16 hnd[] = { 0x0a, 0x14, 0x1a, 0x12 };
static Result m_Chars(u32 c, u16 h, BtmGattCharacteristic *o, u8 n, u8 *t) { memset(o, 0, 4 * sizeof *o); if (h != 8) return 1; for (int i = 0; i < 4; i++) { uuid(&o[i].uuid, chr[i == 3 ? 3 + sideOf(c) : i]); o[i].handle = hnd[i]; } *t = 4; return 0; }
static Result m_Descs(u32 c, u16 h, BtmGattDescriptor *d, u8 n, u8 *t) { memset(d, 0, 2 * sizeof *d); uuid(&d[0].uuid, "679d55105a244dee955795df80486ecb"); d[1].uuid = (BtdrvGattAttributeUuid){ 2, { 0x02, 0x29 } }; *t = 2; return 0; }
Result btLeClientRegisterNotification(u32 c, bool p, const BtdrvGattId *s, const BtdrvGattId *i) { return path && is(&s->uuid, SVC) && sideOf(c) >= 0 ? 0 : 1; }
static bool feed_ok = true;
Result btLeClientWriteDescriptor(u32 c, bool p, const BtdrvGattId *sv, const BtdrvGattId *ch, const BtdrvGattId *d, const void *b, size_t n, u8 auth) {
    const u8 *v = b; int s = sideOf(c); if (s < 0) return 1; if (auth || d->uuid.size != 2 || n != 2 || v[0] != 1) return 1;
    bool in = is(&ch->uuid, IN); if (in) dev[s].input_on = feed_ok; else dev[s].resp_on = true; push(s, 3, in ? IN : RESP, NULL, 0); return 0;
}
Result btLeClientWriteCharacteristic(u32 c, bool p, const BtdrvGattId *sv, const BtdrvGattId *ch, const void *b, size_t sz, u8 auth, bool rsp) {
    if (sideOf(c) >= 0 && sz == JC2_RUMBLE_SIZE && is(&ch->uuid, chr[3 + sideOf(c)])) { rumble[sideOf(c)] = ((const u8 *)b)[6]; rumbles++; push(sideOf(c), 1, chr[3 + sideOf(c)], NULL, 0); return 0; }
    if (auth || rsp || !is(&ch->uuid, CMD)) return 1;
    const u8 *v = b; int s = sideOf(c); if (s < 0) return 1; push(s, 1, CMD, NULL, 0); if (!dev[s].resp_on) return 0;
    if (v[0] == 9) leds[s] = v[8];
    u8 r[80] = { v[0], 1, 1, v[3], 0x10, 0x78 }; size_t n = 12;
    if (v[0] == 2) { u8 len = v[8]; memset(r + 16, 0xff, 64); r[8] = len; memcpy(r + 12, v + 12, 4); n = 16 + len;
        const u8 cal[9] = { 0x14, 0x98, 0x82, 0xa3, 0xb4, 0x49, 0x9b, 0x94, 0x4b }; u32 a; memcpy(&a, v + 12, 4); if (a == 0x130A8) memcpy(r + 16, cal, 9); }
    push(s, 4, RESP, r, n); return 0;
}
static Result m_SetMtu(u32 c, u16 n) { (void)c; (void)n; return 0; } static Result m_GetMtu(u32 c, u16 *o) { (void)c; *o = 0x100; return 0; }
static Result m_Path(const BtdrvGattAttributeUuid *u) { path = is(u, SVC); return !path; }

// Twee routes (btm = systeem, btm:u = app) naar dezelfde nagebootste radio; de systeemroute kan ook weigeren.
static volatile bool inquiry; static bool sys_refuses; static int used_sys, used_user;
#define ROUTE(P, COUNT, REFUSE) \
Result P##Initialize(void) { return 0; } void P##Exit(void) {} \
Result P##StartBleScanForGeneral(BtdrvBleAdvertisePacketParameter p) { if (REFUSE) return 0x99; if (inquiry) return 0x2a871; COUNT++; return m_StartScan(p); } Result P##StopBleScanForGeneral(void) { return m_StopScan(); } \
Result P##GetBleScanResultsForGeneral(BtdrvBleScanResult *r, u8 n, u8 *t) { return m_ScanResults(r, n, t); } Result P##BleConnect(BtdrvAddress a) { return m_Connect(a); } \
Result P##BleDisconnect(u32 c) { return m_Disconnect(c); } Result P##BleGetConnectionState(BtdrvBleConnectionInfo *l, u8 n, u8 *t) { return m_Conns(l, n, t); } \
Result P##GetGattServices(u32 c, BtmGattService *s, u8 n, u8 *t) { return m_Services(c, s, n, t); } Result P##GetGattCharacteristics(u32 c, u16 h, BtmGattCharacteristic *o, u8 n, u8 *t) { return m_Chars(c, h, o, n, t); } \
Result P##GetGattDescriptors(u32 c, u16 h, BtmGattDescriptor *o, u8 n, u8 *t) { return m_Descs(c, h, o, n, t); } Result P##ConfigureBleMtu(u32 c, u16 n) { return m_SetMtu(c, n); } \
Result P##GetBleMtu(u32 c, u16 *o) { return m_GetMtu(c, o); } Result P##RegisterBleGattDataPath(const BtmBleDataPath *p) { return m_Path(&p->uuid); }
ROUTE(btm, used_sys, sys_refuses)
ROUTE(btmu, used_user, false)
u64 armGetSystemTick(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (ts.tv_sec * 1000000000ull + ts.tv_nsec) * SPEED; }

// Controllermenu: zolang inquiry loopt weigert de radio BLE-scans, net als op de console
static volatile bool menu, inquiry; static volatile int cancels, restarts;
Result pmdmntInitialize(void) { return 0; } void pmdmntExit(void) {} Result btmsysInitialize(void) { return 0; } void btmsysExit(void) {}
Result pmdmntGetProcessId(u64 *p, u64 id) { *p = 1; return id == 0x0100000000001003ull && menu ? 0 : 1; }
Result btmsysIsGamepadPairingStarted(bool *o) { *o = inquiry; return 0; }
Result btmsysCancelGamepadPairing(void) { inquiry = false; cancels++; return 0; } Result btmsysStartGamepadPairing(void) { inquiry = true; restarts++; return 0; }

static volatile bool feed = true;
static void *feeder(void *x) {
    (void)x; while (feed) { for (int s = 0; s < 2; s++) if (dev[s].conn && dev[s].input_on) { u8 r[63] = {0}; memcpy(r, &dev[s].counter, 4); dev[s].counter++; u32 p = press[s]; memcpy(r + 4, &p, 4);
        const u8 mid[3] = { 0x14, 0x98, 0x82 }; memcpy(r + 10, mid, 3); memcpy(r + 13, mid, 3); push(s, 4, IN, r, 63); } usleep(3000); } return NULL;
}
static int fails;
#define EXPECT(what, cond, secs) do { bool ok_ = false; for (int i_ = 0; i_ < (secs) * 100 && !ok_; i_++) { usleep(10000); ok_ = (cond); } printf("%s %s\n", ok_ ? "ok  " : "FOUT", what); fails += !ok_; } while (0)
static LinkState st(Jc2Side s) { LinkInfo i; linkGet(s, &i); return i.state; }

static int background(bool refuse) {
    pthread_t t; pthread_create(&t, NULL, feeder, NULL);
    sys_refuses = refuse; radio = true; pairing[0] = true; present[0] = false;
    linkInit(true);
    present[1] = false; usleep(3500000); EXPECT("lege rondes: alleen wisselen als btm weigert", !used_user == !refuse, 1); present[1] = true;
    EXPECT(refuse ? "achtergrond: wijkt uit naar btm:u" : "achtergrond: verbindt via btm", st(JC2_RIGHT) == Link_Ready && !used_user == !refuse, 10);
    const bool bad = linkPause(false); usleep(100000); EXPECT("hervatten zonder pauze doet niets", bad && st(JC2_RIGHT) == Link_Ready, 1);
    present[0] = true; press[1] = JC2_BTN_R_SL | JC2_BTN_R_SR; usleep(300000); press[1] = 0; usleep(500000);
    EXPECT("kort SL+SR verbreekt niet", st(JC2_RIGHT) == Link_Ready && st(JC2_LEFT) == Link_None, 1);
    press[1] = JC2_BTN_R_SL | JC2_BTN_R_SR; EXPECT("3 s SL+SR verbreekt", st(JC2_RIGHT) == Link_None, 2); press[1] = 0;
    EXPECT("daarna beide samen", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 8);
    EXPECT("nooit gezocht tijdens een verbinding", !scan_while_connected, 1);
    linkRumble(JC2_LEFT, 1, 0); EXPECT("trillen: alleen de gevraagde kant", rumbles == 1 && rumble[0] == (29000 >> 8) && rumble[1] == 0, 1);
    want_leds[1] = 3; EXPECT("spelerlampjes volgen HOS", leds[1] == 3 && leds[0] == 1, 2); want_leds[1] = 1;
    press[0] = JC2_BTN_L; press[1] = JC2_BTN_R; EXPECT("elke helft eigen knoppen", pad[0].buttons == NX_L && pad[1].buttons == NX_R, 1); press[0] = press[1] = 0;
    // controllermenu met een radio die bezet is
    present[0] = present[1] = false; m_Disconnect(1); m_Disconnect(2); menu = inquiry = true; int r0 = restarts;
    EXPECT("menu krijgt het zoeken steeds terug", cancels > 0 && restarts > r0 && inquiry, 8);
    present[0] = present[1] = true; EXPECT("koppelen in het controllermenu", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 10);
    EXPECT("daarna zoekt het menu weer", inquiry, 1);
    menu = false; EXPECT("na sluiten blijft het zoeken niet hangen", !inquiry, 2);
    // btm weigert de tweede altijd: rauwe route
    second_mode = 1; linkRequestDrop(); usleep(300000);
    EXPECT("tweede via de rauwe route", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready && raw_side >= 0, 14);
    linkRumble(JC2_LEFT, .5f, 0); linkRumble(JC2_RIGHT, .5f, 0); EXPECT("rauw: trillen met het UUID van elke kant", rumbles == 3 && rumble[1] == (14500 >> 8), 1);
    press[0] = JC2_BTN_L; press[1] = JC2_BTN_R; EXPECT("rauw: elke helft eigen knoppen", pad[0].buttons == NX_L && pad[1].buttons == NX_R, 1); press[0] = press[1] = 0;
    usleep(500000); EXPECT("rauw: blijft verbonden", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 1);
    const int rs = raw_side; present[rs] = false; dev[rs].input_on = false;
    EXPECT("rauw: wegvallen wordt gemerkt, de andere blijft", !pad[rs].connected && pad[!rs].connected && raw_side < 0, 2);
    present[rs] = true; linkRequestDrop(); usleep(300000); EXPECT("opnieuw samen", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 14);
    const bool paused = linkPause(true);
    EXPECT("slaapstand verbreekt alles", paused && !dev[0].conn && !dev[1].conn && !pad[0].connected && !pad[1].connected, 1);
    usleep(1000000); EXPECT("tijdens slaapstand niet zoeken", scanning < 0 && !dev[1].conn, 1);
    linkPause(false); EXPECT("na wakker worden weer te koppelen", st(JC2_LEFT) == Link_Ready || st(JC2_RIGHT) == Link_Ready, 10);
    linkPause(true); linkPause(false); scanning = -1; usleep(60000); // slapen terwijl er gezocht wordt
    const bool again = linkPause(true); EXPECT("pauze tijdens zoeken of verbinden lukt ook", again && !dev[0].conn && !dev[1].conn, 1);
    linkExit(); EXPECT("afsluiten vanuit pauze", !pad[0].connected && !pad[1].connected, 1);
    feed = false; pthread_join(t, NULL);
    printf("%d fouten\n", fails); return fails != 0;
}

// Een Joy-Con die niet of pas later antwoordt, komt er alsnog bij zonder te zoeken en zonder de andere te storen
static int rejoinTest(void) {
    const char *dirs[] = { "build-test/known", "build-test/known/sdmc:", "build-test/known/sdmc:/switch", "build-test/known/sdmc:/switch/joycon2-bridge" };
    for (int i = 0; i < 4; i++) mkdir(dirs[i], 0777);
    if (chdir(dirs[0])) return 1;
    FILE *f = fopen(KNOWN_PATH, "w"); fputs("L 00:00:00:00:00:01\n", f); fclose(f);
    pthread_t t; pthread_create(&t, NULL, feeder, NULL);
    radio = true; pairing[0] = false; // links is door zoeken niet te vinden, alleen op zijn bewaarde adres te roepen
    deaf[0] = 1;
    linkInit(true);
    EXPECT("rechts verbindt", st(JC2_RIGHT) == Link_Ready, 6);
    EXPECT("links wordt geroepen", connects[0] == 1 && st(JC2_LEFT) == Link_Connecting && st(JC2_RIGHT) == Link_Ready, 2);
    press[1] = JC2_BTN_A; EXPECT("rechts blijft intussen werken", pad[1].buttons == NX_A, 1); press[1] = 0;
    EXPECT("links komt er bij de tweede oproep bij", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 7);
    char b[80] = ""; f = fopen(KNOWN_PATH, "r"); b[fread(b, 1, 79, f)] = 0; fclose(f);
    EXPECT("beide adressen bewaard", !strcmp(b, "L 00:00:00:00:00:01\nR 00:00:00:00:00:02\n"), 1);
    present[0] = false; m_Disconnect(1); EXPECT("links valt weg", st(JC2_LEFT) != Link_Ready && st(JC2_RIGHT) == Link_Ready && !pad[0].connected, 2);
    present[0] = true; EXPECT("en komt terug zonder rechts los te koppelen", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 8);
    // de log van 26 december: beide gevonden, links antwoordt niet, rechts wel
    pairing[0] = true; deaf[0] = 1; linkRequestDrop(); usleep(300000);
    EXPECT("links zwijgt eerst, daarna toch samen", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 14);
    // een oproep die pas beantwoord wordt na het loskoppelen
    present[0] = false; m_Disconnect(1); usleep(1500000); present[0] = present[1] = false; linkRequestDrop(); usleep(300000); dev[0].conn = true; present[0] = true;
    EXPECT("late verbinding wordt gebruikt", st(JC2_LEFT) == Link_Ready, 8);
    EXPECT("nooit gezocht tijdens een verbinding die er al was", late_scans == 0, 1);
    linkExit(); feed = false; pthread_join(t, NULL);
    printf("%d fouten\n", fails); return fails != 0;
}

int main(int argc, char **argv) {
    if (argc > 1 && argv[1][0] == 'k') return rejoinTest();
    if (argc > 1) return background(argv[1][0] == 'r');
    pthread_t t; pthread_create(&t, NULL, feeder, NULL);
    linkInit(false);
    EXPECT("rechter verbindt, ook als BLE eerst uit staat", st(JC2_RIGHT) == Link_Ready, 20);
    LinkInfo i; linkGet(JC2_RIGHT, &i);
    EXPECT("kalibratie komt uit de Joy-Con", i.factory_cal && i.cal.center_x == 2068, 1);
    press[1] = JC2_BTN_A | JC2_BTN_ZR; EXPECT("knoppen komen door", pad[1].buttons == (NX_A | NX_ZR), 1);
    press[1] = 0; EXPECT("loslaten komt door", pad[1].connected && pad[1].buttons == 0 && pad[1].stick.x == 0, 1);
    usleep(1500000); bool idle = !scan_while_connected; EXPECT("niet vanzelf zoeken tijdens verbinding", idle, 1);
    EXPECT("linker die een andere console roept wordt niet gekaapt", st(JC2_LEFT) == Link_None, 1);
    pairing[0] = true; linkRequestDrop(); EXPECT("beide na opnieuw koppelen", st(JC2_LEFT) == Link_Ready && st(JC2_RIGHT) == Link_Ready, 8);
    press[0] = JC2_BTN_UP; EXPECT("linker invoer blijft apart", pad[0].buttons == NX_UP && pad[1].buttons == 0, 1);
    press[1] = JC2_BTN_B; usleep(50000); present[1] = false; m_Disconnect(2);
    EXPECT("verbreking laat geen knop hangen", st(JC2_RIGHT) == Link_None && !pad[1].connected && pad[1].buttons == 0, 2);
    usleep(300000); EXPECT("en blijft los", !pad[1].connected && pad[0].connected, 1);
    feed_ok = false; present[1] = true; m_Disconnect(1); present[0] = false;
    EXPECT("zonder invoer geen controller aanbieden", st(JC2_RIGHT) == Link_Setup && !pad[1].connected, 8);
    feed_ok = true; EXPECT("volgende poging lukt vanzelf", st(JC2_RIGHT) == Link_Ready, 8);
    EXPECT("de app gebruikt alleen btm:u", used_sys == 0, 1);
    linkExit(); EXPECT("afsluiten ruimt alles op", !dev[0].conn && !dev[1].conn && !pad[0].connected && !pad[1].connected, 1);
    feed = false; pthread_join(t, NULL);
    printf("%d fouten\n", fails); return fails != 0;
}
