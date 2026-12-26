#pragma once
#include <stdbool.h>
#define LOG_DIR      "sdmc:/switch/joycon2-bridge"
#define LOG_PATH     LOG_DIR "/log.txt"
#define LOG_PREVIOUS LOG_DIR "/log-previous.txt"
#define STOP_PATH    LOG_DIR "/stop" // de app maakt dit bestand om de sysmodule netjes te laten stoppen
#define PRO_PATH     LOG_DIR "/show-as-pro-controller" // bestaat dit, dan samen een Pro Controller in plaats van losse Joy-Cons
#define MOTION_PATH  LOG_DIR "/motion-mode"         // uitkomst van de bewegingstest: "angle 1.0", "rate 1.0" of "none 1.0"
#define PROBE_PATH   LOG_DIR "/motion-test"         // de app vraagt hiermee om de testbeweging
#define PROBING_PATH LOG_DIR "/motion-test-running" // bestaat zolang de sysmodule die uitvoert
#define RUMBLE_PATH  LOG_DIR "/rumble-test"         // de app vraagt hiermee om kort te trillen
#define SEARCH_PATH  LOG_DIR "/search-now"          // vraagt om (weer) naar Joy-Con 2's te zoeken
#define DROP_PATH    LOG_DIR "/disconnect-now"      // vraagt om alles los te koppelen
#define USE_PATH     LOG_DIR "/joycon-use"          // "auto", "single" of "system", zie players.h
#define KNOWN_PATH   LOG_DIR "/known-joycons"       // Bluetooth-adressen van de laatst gebruikte Joy-Con 2's
#define STATUS_PATH  LOG_DIR "/status"              // voor de overlay: "<staat L> <accu L> <staat R> <accu R>" en wat hij doet
#define VERSION_PATH LOG_DIR "/running-version" // hierin zet de sysmodule zijn versie

void logInit(void);
void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// Tijdens de slaapstand mag niemand de SD-kaart aanraken: regels blijven dan in het geheugen tot logSuspend(false).
void logSuspend(bool on);
void logHex(const char *label, const void *data, unsigned size);
