// Losse Joy-Con liggend, twee als paar, en niet meer ingrijpen als het klaar is. De nagebootste HOS verdeelt helften over spelers.
#include <switch.h>
#include <stdio.h>
#include <string.h>
#include "../sysmodule/source/players.h"
#include "../source/ble_link.h"
#include "../source/vpad.h"
static bool on[2]; static int at[2]; static u32 style[8]; static u32 attach; static int calls, fail, refuse; static VpadMode mode = VpadMode_JoyCon; static u64 foreign;
#define CHECK(c) do { if (!(c)) { fail++; printf("FOUT regel %d: %s\n", __LINE__, #c); } } while (0)
void logf_(const char *f, ...) {}
void linkGet(Jc2Side s, LinkInfo *o) { memset(o, 0, sizeof *o); o->state = on[s] ? Link_Ready : Link_None; }
VpadMode vpadGetMode(void) { return mode; } u32 vpadAttachCount(void) { return attach; }
u8 vpadPlayerLeds(Jc2Side s) { static const u8 p[] = { 1, 3, 7, 15 }; return on[s] ? p[at[s]] : 0; }
u32 hidGetNpadStyleSet(HidNpadIdType id) { return style[id]; }
size_t hidGetNpadStatesJoyDual(HidNpadIdType id, HidNpadJoyDualState *st, size_t n) { st->attributes = foreign; for (int s = 0; s < 2; s++) if (on[s] && at[s] == (int)id) st->attributes |= s ? HidNpadAttribute_IsRightConnected : HidNpadAttribute_IsLeftConnected; return 1; }
Result hidSetNpadJoyAssignmentModeSingle(HidNpadIdType id, HidNpadJoyDeviceType t) { calls++; if (refuse) return 1;
    if (on[0] && on[1] && at[0] == at[1]) { at[!t] = 3; style[3] = t ? HidNpadStyleTag_NpadJoyLeft : HidNpadStyleTag_NpadJoyRight; }
    style[id] = t ? HidNpadStyleTag_NpadJoyRight : HidNpadStyleTag_NpadJoyLeft; return 0; }
Result hidSetNpadJoyAssignmentModeDual(HidNpadIdType id) { calls++; style[id] = HidNpadStyleTag_NpadJoyDual; return 0; }
Result hidMergeSingleJoyAsDualJoy(HidNpadIdType a, HidNpadIdType b) { calls++; CHECK(a < b); at[0] = at[1] = a; style[a] = HidNpadStyleTag_NpadJoyDual; style[b] = 0; return 0; }
static void run(int n) { for (int i = 0; i < n; i++) playersUpdate(); }
int main(void) {
    on[1] = true; at[1] = 1; style[1] = HidNpadStyleTag_NpadJoyDual; attach++; run(8); CHECK(style[1] == HidNpadStyleTag_NpadJoyRight && calls == 1);
    on[0] = true; at[0] = 0; style[0] = HidNpadStyleTag_NpadJoyDual; attach++; run(8); CHECK(at[0] == 0 && at[1] == 0 && style[0] == HidNpadStyleTag_NpadJoyDual && calls == 4);
    at[1] = 1; style[0] = HidNpadStyleTag_NpadJoyLeft; style[1] = HidNpadStyleTag_NpadJoyRight; run(8); CHECK(calls == 4); // zelf gesplitst in het menu: blijft zo
    at[1] = 0; style[0] = HidNpadStyleTag_NpadJoyDual; style[1] = 0; playersSetUse(JoyUse_Single); run(8);
    CHECK(at[0] != at[1] && style[at[0]] == HidNpadStyleTag_NpadJoyLeft && style[at[1]] == HidNpadStyleTag_NpadJoyRight);
    on[1] = false; style[at[0]] = HidNpadStyleTag_NpadJoyDual; playersSetUse(JoyUse_System); calls = 0; run(8); CHECK(calls == 0);
    foreign = HidNpadAttribute_IsRightConnected; playersSetUse(JoyUse_Auto); run(8); CHECK(calls == 0); // paar met een gewone Joy-Con
    foreign = 0; mode = VpadMode_Pro; run(8); CHECK(calls == 0);
    mode = VpadMode_JoyCon; refuse = 1; run(30); CHECK(calls == 4); // weigert HOS het, dan niet eindeloos proberen
    printf("spelers: %d fouten\n", fail); return fail != 0;
}
