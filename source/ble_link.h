// Zoeken, verbinden en uitlezen van Joy-Con 2's via de BLE-functies van HOS zelf (btm of btm:u, plus bt).
#pragma once
#include <switch.h>
#include "jc2_protocol.h"

typedef enum { Link_None, Link_Connecting, Link_Setup, Link_Ready } LinkState;

typedef struct {
    LinkState state;
    Jc2Report report;
    HidAnalogStickState stick;
    Jc2StickCal cal;
    bool factory_cal;
    u32 reports; // totaal ontvangen
    u16 mtu;
} LinkInfo;

// background: voor de sysmodule; gebruikt eerst de systeemroute en zoekt na een tijdje rustiger.
Result linkInit(bool background);
void   linkExit(void);
void   linkGet(Jc2Side side, LinkInfo *out);
// Verbreekt alles en gaat weer zoeken (een tweede erbij kan alleen door samen te koppelen, zie searchRound).
void   linkRequestDrop(void);
// Verbreekt alles en stopt met zoeken (voor de slaapstand), of gaat weer verder. Wacht tot het gebeurd is; waar = gelukt.
bool   linkPause(bool pause);
const char *linkActivity(void);
u32    linkBatteryLevel(u16 millivolt); // 0-4
