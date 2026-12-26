#include "power.h"
#include "ble_link.h"
#include "log.h"

// Een open BLE-verbinding maakt de Switch vlak na het slapen weer wakker; daarom wordt die eerst verbroken.
// Na onze bevestiging gaat ook het bestandssysteem slapen. Wie dan nog de SD-kaart gebruikt, blijft hangen en kan het
// volgende verzoek niet meer bevestigen, waarna de console vastloopt. Daarom komt deze functie pas terug als alles weer
// wakker is, en doet ze tot dan niets anders dan bevestigen.
void handlePower(PscPmModule *pm) {
    PscPmState state;
    u32 flags;
    if (R_FAILED(pscPmModuleGetRequest(pm, &state, &flags))) return;
    if (state != PscPmState_ReadySleep && state != PscPmState_ReadySleepCritical && state != PscPmState_ReadyShutdown) {
        pscPmModuleAcknowledge(pm, state);
        return;
    }
    const bool clean = linkPause(true);
    logf_("%s%s", state == PscPmState_ReadyShutdown ? "shutting down" : "going to sleep", clean ? "" : ", disconnecting took too long");
    logSuspend(true);
    pscPmModuleAcknowledge(pm, state);

    u32 requests = 0;
    while (state != PscPmState_Awake) {
        PscPmState next;
        if (R_FAILED(eventWait(&pm->event, UINT64_MAX)) || R_FAILED(pscPmModuleGetRequest(pm, &next, &flags))) {
            svcSleepThread(50000000ll);
            continue;
        }
        state = next;
        requests++;
        pscPmModuleAcknowledge(pm, state);
    }
    logSuspend(false);
    logf_("awake again after %u power changes", requests);
    linkPause(false);
}
