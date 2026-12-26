// Virtuele controller(s) in HOS, via hid:dbg HDLS.
#pragma once
#include <switch.h>
#include "motion.h"

typedef enum {
    VpadMode_Pro,    // alle Joy-Con 2's samen als één Pro Controller
    VpadMode_JoyCon, // elke Joy-Con 2 als losse Joy-Con (L)/(R)
} VpadMode;

typedef struct {
    bool connected;
    u64 buttons;
    HidAnalogStickState stick;
    u32 battery; // 0-4
    bool motion;
    float accel[3], rate[3]; // zie motion.h
} VpadHalf;

Result   vpadInit(void);
void     vpadExit(void);
void     vpadSetHalf(Jc2Side side, const VpadHalf *half);
void     vpadSetMode(VpadMode mode);
VpadMode vpadGetMode(void);
void     vpadSetMotionField(MotionField field, float scale);
bool     vpadStartProbe(void); // testbeweging op alle virtuele controllers; onwaar als er geen is
bool     vpadProbing(void);
u32      vpadAttachCount(void); // telt op bij elke nieuwe virtuele controller
u8       vpadPlayerLeds(Jc2Side side); // spelerlampjes die HOS bij deze helft wil zien (een bit per lampje), 0 = onbekend
