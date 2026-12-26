// Trillen: leest wat games naar onze virtuele controllers sturen en geeft het door aan de Joy-Con 2's.
#pragma once
#include <switch.h>
void rumbleInit(void);
void rumbleExit(void);
void rumbleTest(void); // kort trillen, buiten HOS om
