// Aan/uit en automatisch starten van de sysmodule, gedeeld door de app en de overlay.
#pragma once
#include <stdio.h>
#include <switch.h>
#include <sys/stat.h>
#include "log.h"
#include "program_id.h"

#define BOOT_FLAG SYSMODULE_FOLDER "/flags/boot2.flag"

static inline bool exists(const char *path) { struct stat st; return stat(path, &st) == 0; }
static inline bool running(void) { u64 pid = 0; return R_SUCCEEDED(pmdmntGetProcessId(&pid, SYSMODULE_ID)) && pid; }
static inline bool touch(const char *path) { FILE *f = fopen(path, "w"); if (f) fclose(f); return f != NULL; }

typedef struct { int state[2], battery[2]; char activity[80]; } Status; // state 3 = verbonden, zie LinkState

static inline Status readStatus(void) {
    Status s = {}, empty = {};
    FILE *f = fopen(STATUS_PATH, "r");
    if (!f) return empty;
    const bool ok = fscanf(f, "%d %d %d %d ", &s.state[0], &s.battery[0], &s.state[1], &s.battery[1]) == 4 && fgets(s.activity, sizeof(s.activity), f);
    fclose(f);
    return ok ? s : empty;
}

static inline const char *batteryName(int level) {
    static const char *const names[] = { "battery empty", "battery low", "battery half", "battery good", "battery full" };
    return names[level < 0 ? 0 : level > 4 ? 4 : level];
}

// Hoe Joy-Cons worden gebruikt, zie players.h: 0 = automatisch, 1 = elk liggend, 2 = de Switch beslist
static inline int readUse(void) {
    char text[8] = "";
    FILE *f = fopen(USE_PATH, "r");
    if (f) { if (!fgets(text, sizeof(text), f)) text[0] = 0; fclose(f); }
    return text[0] != 's' ? 0 : text[1] == 'i' ? 1 : 2;
}

static inline bool nextUse(void) {
    static const char *const names[] = { "auto", "single", "system" };
    const int next = (readUse() + 1) % 3;
    mkdir("sdmc:/switch", 0777);
    mkdir(LOG_DIR, 0777);
    FILE *f = fopen(USE_PATH, "w");
    return f && (fputs(names[next], f) >= 0) & (fclose(f) == 0);
}

static inline Result launch(void) {
    remove(STOP_PATH);
    remove(VERSION_PATH);
    NcmProgramLocation loc = {0};
    loc.program_id = SYSMODULE_ID;
    loc.storageID = NcmStorageId_None;
    u64 pid;
    return pmshellLaunchProgram(0, &loc, &pid);
}

static inline bool setBoot(bool on) {
    if (!on) return !exists(BOOT_FLAG) || remove(BOOT_FLAG) == 0;
    mkdir(SYSMODULE_FOLDER "/flags", 0777);
    return touch(BOOT_FLAG);
}
