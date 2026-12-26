// Slaapstand: na de eerste bevestiging mag er tot 'Awake' niets meer naar de SD-kaart, en elk verzoek wordt bevestigd.
#include <stdint.h>
#include <switch.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "../sysmodule/source/power.h"
#include "../source/log.h"
static const PscPmState seq[] = { PscPmState_ReadySleep, PscPmState_ReadySleepCritical, PscPmState_ReadyAwakenCritical, PscPmState_ReadyAwaken,
    PscPmState_ReadySleep, PscPmState_ReadySleepCritical, PscPmState_ReadyAwakenCritical, PscPmState_ReadyAwaken, PscPmState_Awake }; // half wakker, weer slapen, dan pas wakker
static int at, acked, fail, paused; static long size_at_sleep;
static long logSize(void) { struct stat st; return stat(LOG_PATH, &st) == 0 ? st.st_size : -1; }
#define CHECK(c) do { if (!(c)) { fail++; printf("FOUT regel %d: %s\n", __LINE__, #c); } } while (0)
bool linkPause(bool p) { paused = p; if (p) CHECK(at <= 1); else CHECK(acked == 9); return true; }
Result eventWait(Event *e, u64 ns) { return 0; }
Result pscPmModuleGetRequest(PscPmModule *m, PscPmState *s, u32 *f) { *s = seq[at++]; return 0; }
Result pscPmModuleAcknowledge(PscPmModule *m, PscPmState s) {
    CHECK(s == seq[acked]); CHECK(paused);
    if (acked == 0) size_at_sleep = logSize(); else CHECK(logSize() == size_at_sleep);
    acked++; logf_("late regel %d", acked); // een andere thread die nog iets meldt
    return 0;
}
int main(void) {
    mkdir("sdmc:", 0777); remove(LOG_PATH); logInit(); logf_("begin");
    PscPmModule pm; handlePower(&pm);
    CHECK(acked == 9 && !paused);
    static char b[4000]; FILE *f = fopen(LOG_PATH, "r"); b[fread(b, 1, sizeof(b) - 1, f)] = 0; fclose(f);
    CHECK(strstr(b, "going to sleep") && strstr(b, "late regel 1") && strstr(b, "late regel 9") && strstr(b, "awake again after 8"));
    printf("slaapstand: %d fouten\n", fail); return fail != 0;
}
