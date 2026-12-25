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
