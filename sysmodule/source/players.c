#include "players.h"
#include "ble_link.h"
#include "log.h"
#include "vpad.h"

#define MAX_TRIES 4

static volatile JoyUse g_use = JoyUse_Auto;

void playersSetUse(JoyUse use) {
    static const char *const names[] = { "automatic", "each one sideways", "left to the Switch" };
    if (use != g_use) logf_("Joy-Con use: %s", names[use]);
    g_use = use;
}

// HOS vertelt niet bij welke speler een virtuele controller hoort, maar geeft wel de spelerlampjes terug
int playerOf(Jc2Side side) {
    static const u8 patterns[8] = { 0x1, 0x3, 0x7, 0xF, 0x9, 0x5, 0xD, 0x6 };
    const u8 leds = vpadPlayerLeds(side);
    for (int i = 0; i < 8; i++) if (patterns[i] == leds) return i;
    return -1;
}

// Zit de andere helft van deze speler ook vast? Dat kan ook een gewone Joy-Con zijn, en dan blijven we eraf.
static bool hasOtherHalf(int player, Jc2Side side) {
    HidNpadJoyDualState st = {0};
    if (!hidGetNpadStatesJoyDual(HidNpadIdType_No1 + player, &st, 1)) return false;
    return st.attributes & (side == JC2_LEFT ? HidNpadAttribute_IsRightConnected : HidNpadAttribute_IsLeftConnected);
}

// Waar = klaar
static bool makeSingle(Jc2Side side, int player) {
    const u32 style = hidGetNpadStyleSet(HidNpadIdType_No1 + player);
    if (!(style & HidNpadStyleTag_NpadJoyDual)) {
        logf_("Joy-Con (%s): player %d, sideways (style %x)", side == JC2_LEFT ? "L" : "R", player + 1, style);
        return true;
    }
    if (g_use == JoyUse_Auto && hasOtherHalf(player, side)) return true;
    const Result rc = hidSetNpadJoyAssignmentModeSingle(HidNpadIdType_No1 + player, side == JC2_LEFT ? HidNpadJoyDeviceType_Left : HidNpadJoyDeviceType_Right);
    logf_("Joy-Con (%s): player %d to sideways: 0x%x", side == JC2_LEFT ? "L" : "R", player + 1, rc);
    return false; // de volgende keer nakijken of het gelukt is
}

static bool makePair(int left, int right) {
    if (left == right) { logf_("Joy-Con pair: player %d", left + 1); return true; }
    const u32 a = hidGetNpadStyleSet(HidNpadIdType_No1 + left), b = hidGetNpadStyleSet(HidNpadIdType_No1 + right);
    if (((a & HidNpadStyleTag_NpadJoyDual) && hasOtherHalf(left, JC2_LEFT)) || ((b & HidNpadStyleTag_NpadJoyDual) && hasOtherHalf(right, JC2_RIGHT))) return true;
    const int first = left < right ? left : right, second = left < right ? right : left;
    const Result rc1 = hidSetNpadJoyAssignmentModeDual(HidNpadIdType_No1 + first), rc2 = hidSetNpadJoyAssignmentModeDual(HidNpadIdType_No1 + second);
    const Result rc = hidMergeSingleJoyAsDualJoy(HidNpadIdType_No1 + first, HidNpadIdType_No1 + second);
    logf_("Joy-Con pair: players %d and %d together: 0x%x 0x%x 0x%x", left + 1, right + 1, rc1, rc2, rc);
    return false;
}

// Alleen na een verandering ingrijpen: wie daarna in het controllermenu iets anders kiest, houdt dat.
void playersUpdate(void) {
    static u32 last_key;
    static int tries = MAX_TRIES;
    static bool done[JC2_SIDES];
    bool on[JC2_SIDES];
    for (int s = 0; s < JC2_SIDES; s++) {
        LinkInfo info;
        linkGet(s, &info);
        on[s] = info.state == Link_Ready;
    }
    const JoyUse use = g_use;
    const VpadMode mode = vpadGetMode();
    const u32 key = 1u | on[0] << 1 | on[1] << 2 | (u32)use << 3 | (u32)mode << 5 | vpadAttachCount() << 8;
    if (key != last_key) { // eerst een ronde wachten, zodat HOS zelf kan indelen
        last_key = key;
        tries = 0;
        done[0] = done[1] = false;
        return;
    }
    if (tries >= MAX_TRIES || use == JoyUse_System || mode != VpadMode_JoyCon || (!on[0] && !on[1])) return;
    const int player[JC2_SIDES] = { on[0] ? playerOf(JC2_LEFT) : -1, on[1] ? playerOf(JC2_RIGHT) : -1 };
    if ((on[0] && player[0] < 0) || (on[1] && player[1] < 0)) return;
    tries++;
    if (on[0] && on[1] && use == JoyUse_Auto) {
        if (makePair(player[0], player[1])) tries = MAX_TRIES;
        return;
    }
    for (int s = 0; s < JC2_SIDES; s++) if (on[s] && !done[s]) done[s] = makeSingle(s, player[s]);
    if ((!on[0] || done[0]) && (!on[1] || done[1])) tries = MAX_TRIES;
}
