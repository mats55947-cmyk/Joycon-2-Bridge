// Hoe de Switch onze Joy-Cons over spelers verdeelt: een losse liggend, twee samen als paar.
#pragma once
#include <switch.h>
#include "jc2_protocol.h"

typedef enum {
    JoyUse_Auto,   // een losse Joy-Con liggend, twee als paar
    JoyUse_Single, // elke Joy-Con liggend voor een eigen speler
    JoyUse_System, // niets doen, de Switch beslist
} JoyUse;

void playersSetUse(JoyUse use);
int  playerOf(Jc2Side side);  // 0 = speler 1, -1 = onbekend
void playersUpdate(void);     // eens per seconde; hid moet geopend zijn
