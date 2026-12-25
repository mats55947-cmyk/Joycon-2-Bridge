#pragma once
#define LOG_DIR      "sdmc:/switch/joycon2-bridge"
#define LOG_PATH     LOG_DIR "/log.txt"
#define LOG_PREVIOUS LOG_DIR "/log-previous.txt"
#define STOP_PATH    LOG_DIR "/stop" // de app maakt dit bestand om de sysmodule netjes te laten stoppen
#define PRO_PATH     LOG_DIR "/show-as-pro-controller" // bestaat dit, dan samen een Pro Controller in plaats van losse Joy-Cons
#define MOTION_PATH  LOG_DIR "/motion-mode"         // uitkomst van de bewegingstest: "angle 1.0", "rate 1.0" of "none 1.0"
#define PROBE_PATH   LOG_DIR "/motion-test"         // de app vraagt hiermee om de testbeweging
#define PROBING_PATH LOG_DIR "/motion-test-running" // bestaat zolang de sysmodule die uitvoert
#define STATUS_PATH  LOG_DIR "/status"              // voor de overlay: "<staat L> <accu L> <staat R> <accu R>" en wat hij doet
#define VERSION_PATH LOG_DIR "/running-version" // hierin zet de sysmodule zijn versie

void logInit(void);
void logf_(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void logHex(const char *label, const void *data, unsigned size);
