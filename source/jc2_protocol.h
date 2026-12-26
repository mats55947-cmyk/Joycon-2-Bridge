// Joy-Con 2 protocol: puur C, zonder libnx, zodat het op een gewone pc te testen is.
// Bron van de formaten: github.com/ndeadly/switch2_controller_research
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { JC2_LEFT = 0, JC2_RIGHT = 1, JC2_SIDES = 2 } Jc2Side;

#define JC2_COMPANY_ID 0x0553
#define JC2_VENDOR_ID  0x057E
#define JC2_PID_RIGHT  0x2066
#define JC2_PID_LEFT   0x2067

// 32-bits knoppenveld van input report 0x05
enum {
    JC2_BTN_Y = 1u << 0, JC2_BTN_X = 1u << 1, JC2_BTN_B = 1u << 2, JC2_BTN_A = 1u << 3,
    JC2_BTN_R_SR = 1u << 4, JC2_BTN_R_SL = 1u << 5, JC2_BTN_R = 1u << 6, JC2_BTN_ZR = 1u << 7,
    JC2_BTN_MINUS = 1u << 8, JC2_BTN_PLUS = 1u << 9, JC2_BTN_RSTICK = 1u << 10, JC2_BTN_LSTICK = 1u << 11,
    JC2_BTN_HOME = 1u << 12, JC2_BTN_CAPTURE = 1u << 13, JC2_BTN_C = 1u << 14,
    JC2_BTN_DOWN = 1u << 16, JC2_BTN_UP = 1u << 17, JC2_BTN_RIGHT = 1u << 18, JC2_BTN_LEFT = 1u << 19,
    JC2_BTN_L_SR = 1u << 20, JC2_BTN_L_SL = 1u << 21, JC2_BTN_L = 1u << 22, JC2_BTN_ZL = 1u << 23,
};

// Knoppen zoals HOS ze verwacht (gelijk aan HidNpadButton / HiddbgNpadButton; vpad.c controleert dat)
#define NX_A        (1ull << 0)
#define NX_B        (1ull << 1)
#define NX_X        (1ull << 2)
#define NX_Y        (1ull << 3)
#define NX_STICKL   (1ull << 4)
#define NX_STICKR   (1ull << 5)
#define NX_L        (1ull << 6)
#define NX_R        (1ull << 7)
#define NX_ZL       (1ull << 8)
#define NX_ZR       (1ull << 9)
#define NX_PLUS     (1ull << 10)
#define NX_MINUS    (1ull << 11)
#define NX_LEFT     (1ull << 12)
#define NX_UP       (1ull << 13)
#define NX_RIGHT    (1ull << 14)
#define NX_DOWN     (1ull << 15)
#define NX_HOME     (1ull << 18)
#define NX_CAPTURE  (1ull << 19)
#define NX_LEFT_SL  (1ull << 24)
#define NX_LEFT_SR  (1ull << 25)
#define NX_RIGHT_SL (1ull << 26)
#define NX_RIGHT_SR (1ull << 27)

typedef struct {
    uint32_t counter;
    uint32_t buttons;
    uint16_t stick_x[JC2_SIDES], stick_y[JC2_SIDES]; // ruw, 12 bits
    uint16_t battery_mv;                             // 0 = onbekend
    bool     has_motion;
    uint32_t motion_time_us;
    int16_t  accel[3], gyro[3];                      // 8/32767 G en 2000/32767 graden/s per stap
} Jc2Report;

typedef struct {
    bool     valid;
    uint16_t center_x, center_y, max_x, max_y, min_x, min_y; // max/min = afstand tot het midden
} Jc2StickCal;

// Zoekt een Joy-Con 2 in ruwe advertentiedata. 'pairing' is alleen waar als hij in koppelmodus staat;
// bij herverbinden/wekken bevat de advertentie het adres van een ander apparaat (bijv. een Switch 2).
bool jc2_match_advertisement(const uint8_t *data, size_t size, Jc2Side *side, bool *pairing);
// De 6 patroonbytes voor het BLE-scanfilter van de Switch (die zet zelf 53 05 01 ervoor en 00 erachter).
void jc2_scan_pattern(Jc2Side side, uint8_t out[6]);

bool     jc2_parse_report(const uint8_t *data, size_t size, Jc2Report *out);
uint64_t jc2_map_buttons(uint32_t buttons, Jc2Side side);

// Bouwt een commando (Bluetooth-variant); geeft de lengte, of 0 als het niet past.
size_t jc2_build_command(uint8_t *out, size_t cap, uint8_t cmd, uint8_t sub, const uint8_t *data, uint8_t size);
size_t jc2_build_flash_read(uint8_t *out, size_t cap, uint32_t address, uint8_t length);
// Haalt de data uit een flash-antwoord. NULL als dit niet het antwoord op dit adres is.
const uint8_t *jc2_flash_response(const uint8_t *data, size_t size, uint32_t address, uint8_t length);

// Trilpakket voor de vibratie-characteristic; sterkte 0..1 voor de lage en de hoge band.
#define JC2_RUMBLE_SIZE 0x2A
void jc2_build_rumble(uint8_t out[JC2_RUMBLE_SIZE], uint8_t counter, float low, float high);

#define JC2_FLASH_FACTORY_STICK 0x130A8 // 9 bytes
#define JC2_FLASH_USER_STICK    0x1FC040 // 2 bytes magic (B2 A1) + 9 bytes
bool jc2_parse_stick_cal(const uint8_t data[9], Jc2StickCal *out);
void jc2_default_stick_cal(uint16_t center_x, uint16_t center_y, Jc2StickCal *out);
void jc2_apply_stick_cal(const Jc2StickCal *cal, uint16_t raw_x, uint16_t raw_y, int32_t *x, int32_t *y);
