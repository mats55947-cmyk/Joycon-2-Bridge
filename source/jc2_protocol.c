#include "jc2_protocol.h"
#include <math.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | ((uint32_t)rd16(p + 2) << 16); }

static void unpack12(const uint8_t *p, uint16_t *a, uint16_t *b) {
    *a = (uint16_t)(p[0] | ((p[1] & 0x0F) << 8));
    *b = (uint16_t)((p[1] >> 4) | (p[2] << 4));
}

bool jc2_match_advertisement(const uint8_t *d, size_t size, Jc2Side *side, bool *pairing) {
    // Fabrikantdata: 53 05 01 00 03 7E 05 <pid> 00 01 <wek> <hostadres 6> 0F ...
    static const uint8_t head[] = { 0x53, 0x05, 0x01, 0x00, 0x03, 0x7E, 0x05 };
    for (size_t i = 0; i + 18 <= size; i++) {
        if (memcmp(d + i, head, sizeof(head)) != 0) continue;
        uint16_t pid = rd16(d + i + 7);
        if (pid == JC2_PID_LEFT) *side = JC2_LEFT;
        else if (pid == JC2_PID_RIGHT) *side = JC2_RIGHT;
        else continue;
        *pairing = true;
        for (size_t k = 11; k < 18; k++)
            if (d[i + k] != 0) *pairing = false;
        return true;
    }
    return false;
}

void jc2_scan_pattern(Jc2Side side, uint8_t out[6]) {
    uint16_t pid = side == JC2_LEFT ? JC2_PID_LEFT : JC2_PID_RIGHT;
    const uint8_t p[6] = { 0x00, 0x03, JC2_VENDOR_ID & 0xFF, JC2_VENDOR_ID >> 8, pid & 0xFF, pid >> 8 };
    memcpy(out, p, 6);
}

bool jc2_parse_report(const uint8_t *d, size_t size, Jc2Report *r) {
    // Knoppen en sticks zitten in de eerste 16 bytes: die passen zelfs in een niet-vergrote BLE-MTU.
    if (size < 0x10) return false;
    memset(r, 0, sizeof(*r));
    r->counter = rd32(d);
    r->buttons = rd32(d + 4);
    unpack12(d + 0x0A, &r->stick_x[JC2_LEFT], &r->stick_y[JC2_LEFT]);
    unpack12(d + 0x0D, &r->stick_x[JC2_RIGHT], &r->stick_y[JC2_RIGHT]);
    if (size >= 0x21) r->battery_mv = rd16(d + 0x1F);
    if (size >= 0x3C) {
        r->motion_time_us = rd32(d + 0x2A);
        for (int i = 0; i < 3; i++) {
            r->accel[i] = (int16_t)rd16(d + 0x30 + i * 2);
            r->gyro[i]  = (int16_t)rd16(d + 0x36 + i * 2);
            if (r->accel[i] || r->gyro[i]) r->has_motion = true;
        }
    }
    return true;
}

uint64_t jc2_map_buttons(uint32_t b, Jc2Side side) {
    static const struct { uint32_t from; uint64_t to; } left[] = {
        { JC2_BTN_MINUS, NX_MINUS }, { JC2_BTN_LSTICK, NX_STICKL }, { JC2_BTN_CAPTURE, NX_CAPTURE },
        { JC2_BTN_DOWN, NX_DOWN }, { JC2_BTN_UP, NX_UP }, { JC2_BTN_RIGHT, NX_RIGHT }, { JC2_BTN_LEFT, NX_LEFT },
        { JC2_BTN_L, NX_L }, { JC2_BTN_ZL, NX_ZL }, { JC2_BTN_L_SL, NX_LEFT_SL }, { JC2_BTN_L_SR, NX_LEFT_SR },
    }, right[] = {
        { JC2_BTN_A, NX_A }, { JC2_BTN_B, NX_B }, { JC2_BTN_X, NX_X }, { JC2_BTN_Y, NX_Y },
        { JC2_BTN_PLUS, NX_PLUS }, { JC2_BTN_RSTICK, NX_STICKR }, { JC2_BTN_HOME, NX_HOME },
        { JC2_BTN_R, NX_R }, { JC2_BTN_ZR, NX_ZR }, { JC2_BTN_R_SL, NX_RIGHT_SL }, { JC2_BTN_R_SR, NX_RIGHT_SR },
    };
    uint64_t out = 0;
    for (int i = 0; i < 11; i++) {
        if (side == JC2_LEFT  && (b & left[i].from))  out |= left[i].to;
        if (side == JC2_RIGHT && (b & right[i].from)) out |= right[i].to;
    }
    return out;
}

size_t jc2_build_command(uint8_t *out, size_t cap, uint8_t cmd, uint8_t sub, const uint8_t *data, uint8_t size) {
    if (cap < 8u + size) return 0;
    const uint8_t head[8] = { cmd, 0x91, 0x01, sub, 0x00, size, 0x00, 0x00 };
    memcpy(out, head, 8);
    if (size) memcpy(out + 8, data, size);
    return 8u + size;
}

size_t jc2_build_flash_read(uint8_t *out, size_t cap, uint32_t a, uint8_t length) {
    const uint8_t d[8] = { length, 0x7E, 0, 0, a & 0xFF, (a >> 8) & 0xFF, (a >> 16) & 0xFF, a >> 24 };
    return jc2_build_command(out, cap, 0x02, 0x04, d, sizeof(d));
}

const uint8_t *jc2_flash_response(const uint8_t *d, size_t size, uint32_t address, uint8_t length) {
    if (size < 16u + length) return NULL;
    if (d[0] != 0x02 || d[1] != 0x01 || d[3] != 0x04) return NULL;
    if (d[8] < length || rd32(d + 12) != address) return NULL;
    return d + 16;
}

bool jc2_parse_stick_cal(const uint8_t d[9], Jc2StickCal *c) {
    unpack12(d,     &c->center_x, &c->center_y);
    unpack12(d + 3, &c->max_x, &c->max_y);
    unpack12(d + 6, &c->min_x, &c->min_y);
    // Leeg flash is FF; onzinwaarden zouden een permanent scheve stick geven.
    const uint16_t centers[2] = { c->center_x, c->center_y };
    const uint16_t ranges[4] = { c->max_x, c->max_y, c->min_x, c->min_y };
    c->valid = true;
    for (int i = 0; i < 2; i++) if (centers[i] < 0x500 || centers[i] > 0xB00) c->valid = false;
    for (int i = 0; i < 4; i++) if (ranges[i] < 0x200 || ranges[i] > 0x900) c->valid = false;
    return c->valid;
}

void jc2_default_stick_cal(uint16_t cx, uint16_t cy, Jc2StickCal *c) {
    // Een stick die al uitgeduwd is, mag niet het nieuwe midden worden.
    if (cx < 0x600 || cx > 0xA00) cx = 0x800;
    if (cy < 0x600 || cy > 0xA00) cy = 0x800;
    *c = (Jc2StickCal){ true, cx, cy, 1450, 1450, 1450, 1450 };
}

void jc2_apply_stick_cal(const Jc2StickCal *c, uint16_t rx, uint16_t ry, int32_t *x, int32_t *y) {
    const float deadzone = 0.08f, edge = 0.97f;
    float dx = (float)rx - c->center_x, dy = (float)ry - c->center_y;
    dx /= dx >= 0 ? c->max_x : c->min_x;
    dy /= dy >= 0 ? c->max_y : c->min_y;
    float mag = sqrtf(dx * dx + dy * dy);
    if (mag < deadzone) { *x = *y = 0; return; }
    float target = (mag - deadzone) / (edge - deadzone);
    if (target > 1.0f) target = 1.0f;
    *x = (int32_t)(dx / mag * target * 32767.0f);
    *y = (int32_t)(dy / mag * target * 32767.0f);
}

// Indeling volgens de Switch 2-driver van SDL. De toonhoogten zijn vast: hoe Hz wordt omgerekend is niet beschreven.
void jc2_build_rumble(uint8_t out[JC2_RUMBLE_SIZE], uint8_t counter, float low, float high) {
    const uint16_t hf = 0x187, lf = 0x112, max = 29000; // SDL begrenst de sterkte om de Joy-Con te sparen
    const uint16_t ha = (uint16_t)(high * max), la = (uint16_t)(low * max);
    memset(out, 0, JC2_RUMBLE_SIZE);
    out[1] = 0x50 | (counter & 0x0F);
    out[2] = hf & 0xFF;
    out[3] = ((ha >> 4) & 0xFC) | (hf >> 8);
    out[4] = (uint8_t)((ha >> 12) | (lf << 4));
    out[5] = (la & 0xC0) | ((lf >> 4) & 0x3F);
    out[6] = la >> 8;
}
