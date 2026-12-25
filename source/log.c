#include "log.h"
#include <stdarg.h>
#include <stdio.h>
#include <switch.h>
#include <sys/stat.h>

#define MAX_LINES 3000 // de sysmodule kan dagen draaien

static Mutex g_lock;
static u32 g_lines;
static u64 g_start;

void logInit(void) {
    struct stat st;
    mkdir("sdmc:/switch", 0777);
    mkdir(LOG_DIR, 0777);
    remove(LOG_PREVIOUS);
    // Na een crash en herstart blijft het vorige log zo bewaard. Lukt niet als de app het net aan het lezen is.
    for (int i = 0; i < 50 && rename(LOG_PATH, LOG_PREVIOUS) != 0 && stat(LOG_PATH, &st) == 0; i++) svcSleepThread(20000000ll);
    g_start = armGetSystemTick();
}

void logf_(const char *fmt, ...) {
    static char msg[400];
    mutexLock(&g_lock);
    if (g_lines++ < MAX_LINES) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(msg, sizeof(msg), fmt, ap);
        va_end(ap);
        // Per regel open en dicht: zo is het log compleet na een crash, en kan de app ondertussen meelezen
        const u64 ms = armTicksToNs(armGetSystemTick() - g_start) / 1000000;
        FILE *f = NULL;
        for (int i = 0; i < 10 && !(f = fopen(LOG_PATH, "a")); i++) svcSleepThread(3000000ll); // de app leest misschien net
        if (f) {
            fprintf(f, "[%5lu.%03lu] %s\n", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000), msg);
            fclose(f);
        }
    }
    mutexUnlock(&g_lock);
}

void logHex(const char *label, const void *data, unsigned size) {
    char hex[2 * 160 + 1] = "";
    const u8 *p = data;
    for (unsigned i = 0; i < size && i < 160; i++) {
        hex[i * 2] = "0123456789abcdef"[p[i] >> 4];
        hex[i * 2 + 1] = "0123456789abcdef"[p[i] & 15];
        hex[i * 2 + 2] = 0;
    }
    logf_("%s (%u): %s", label, size, hex);
}
