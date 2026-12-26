#include "../source/motion.h"
#include <math.h>
// Draait op een gewone pc: make test
#include "../source/jc2_protocol.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail, g_checks;
#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; printf("FOUT regel %d: %s\n", __LINE__, #c); } } while (0)

static size_t unhex(const char *s, uint8_t *out, size_t cap) {
    size_t n = 0; unsigned v;
    while (n < cap && sscanf(s, "%2x", &v) == 1) { out[n++] = (uint8_t)v; s += 2; }
    return n;
}

int main(void) {
    uint8_t b[256]; size_t n; Jc2Side side; bool pairing;

    // Echte advertentie van een rechter Joy-Con 2 (btle_joycon2_advertise.pcapng), met wat ruis ervoor
    n = unhex("0201061bff53050100037e0566200001000000000000000f00000000000000", b, sizeof b);
    CHECK(jc2_match_advertisement(b, n, &side, &pairing) && side == JC2_RIGHT && pairing);
    // Het filter van HOS = 53 05 01 + patroon + 00 en moet exact op die advertentie vallen
    uint8_t filter[10] = { 0x53, 0x05, 0x01 }; jc2_scan_pattern(JC2_RIGHT, filter + 3);
    CHECK(memcmp(filter, b + 5, 10) == 0);
    b[12] = 0x67; CHECK(jc2_match_advertisement(b, n, &side, &pairing) && side == JC2_LEFT);
    b[12] = 0x69; CHECK(!jc2_match_advertisement(b, n, &side, &pairing)); // Pro Controller 2
    // Herverbinden met een andere console: wel herkennen, niet kapen
    n = unhex("53050100037e05662000010" "05f1185ebf1480f00000000000000", b, sizeof b);
    CHECK(jc2_match_advertisement(b, n, &side, &pairing) && !pairing);
    for (size_t k = 0; k < 18; k++) CHECK(!jc2_match_advertisement(b, k, &side, &pairing));

    // Commando's: byte voor byte gelijk aan wat een echte Switch 2 stuurt
    uint8_t c[64], w[64]; const uint8_t feat[4] = { 0x37 };
    n = jc2_build_command(c, sizeof c, 0x0C, 0x04, feat, 4);
    CHECK(n == unhex("0c9101040004000037000000", w, sizeof w) && !memcmp(c, w, n));
    n = jc2_build_flash_read(c, sizeof c, 0x13080, 0x40);
    CHECK(n == unhex("0291010400080000407e000080300100", w, sizeof w) && !memcmp(c, w, n));
    CHECK(jc2_build_command(c, 10, 0x0C, 0x04, feat, 4) == 0);

    // Echt kalibratie-antwoord van een Joy-Con 2
    n = unhex("0201010410780000400000008030010002accaaa533555933009933009d2200dd2200dccacd9ccacd9d4422dd4422d"
              "8ff4488ff4480fffff149882a3b4499b944bffffffffffffffffffffffffffffff", b, sizeof b);
    const uint8_t *f = jc2_flash_response(b, n, 0x13080, 0x40);
    CHECK(f != NULL);
    CHECK(!jc2_flash_response(b, n, 0x13000, 0x40));
    CHECK(!jc2_flash_response(b, n - 1, 0x13080, 0x40));
    Jc2StickCal cal;
    CHECK(f && jc2_parse_stick_cal(f + 0x28, &cal));
    printf("kalibratie: midden %u,%u  max %u,%u  min %u,%u\n", cal.center_x, cal.center_y, cal.max_x, cal.max_y, cal.min_x, cal.min_y);
    int32_t x, y;
    jc2_apply_stick_cal(&cal, cal.center_x, cal.center_y, &x, &y); CHECK(x == 0 && y == 0);
    jc2_apply_stick_cal(&cal, 0x816, 0x824, &x, &y); CHECK(x == 0 && y == 0); // ruststand uit dezelfde opname
    jc2_apply_stick_cal(&cal, cal.center_x + cal.max_x, cal.center_y, &x, &y); CHECK(x > 32700 && x <= 32767 && y == 0);
    jc2_apply_stick_cal(&cal, cal.center_x, cal.center_y - cal.min_y, &x, &y); CHECK(y < -32700 && y >= -32767 && x == 0);
    for (int rx = 0; rx < 4096; rx += 15) for (int ry = 0; ry < 4096; ry += 15) {
        jc2_apply_stick_cal(&cal, rx, ry, &x, &y);
        if (x < -32767 || x > 32767 || y < -32767 || y > 32767) { CHECK(!"stick buiten bereik"); rx = 4096; break; }
    }
    uint8_t ff[9]; memset(ff, 0xFF, 9); CHECK(!jc2_parse_stick_cal(ff, &cal));

    // Elke knop: precies één uitgang, aan de juiste kant
    for (int i = 0; i < 32; i++) {
        uint64_t l = jc2_map_buttons(1u << i, JC2_LEFT), r = jc2_map_buttons(1u << i, JC2_RIGHT);
        CHECK(!(l && r)); CHECK((l & (l - 1)) == 0 && (r & (r - 1)) == 0);
    }
    CHECK(__builtin_popcountll(jc2_map_buttons(~0u, JC2_LEFT)) == 11);
    CHECK(__builtin_popcountll(jc2_map_buttons(~0u, JC2_RIGHT)) == 11);
    CHECK(jc2_map_buttons(JC2_BTN_A, JC2_RIGHT) == NX_A && jc2_map_buttons(JC2_BTN_ZL, JC2_LEFT) == NX_ZL);

    // Report 0x05 uit een echte opname (stdin: één report per regel in hex), via 'make test CAPTURE=bestand'
    char line[1024]; int reports = 0, motion = 0; double gsum = 0; Jc2Report r;
    while (fgets(line, sizeof line, stdin)) {
        n = unhex(line, b, sizeof b);
        CHECK(jc2_parse_report(b, n, &r));
        reports++;
        if (r.has_motion) {
            motion++;
            double g = 0; for (int i = 0; i < 3; i++) { double a = r.accel[i] * 8.0 / 32767; g += a * a; }
            gsum += __builtin_sqrt(g);
        }
        if (reports == 1) printf("eerste report: teller %u knoppen %08x stick L %u,%u R %u,%u accu %u mV\n", r.counter, r.buttons,
            r.stick_x[0], r.stick_y[0], r.stick_x[1], r.stick_y[1], r.battery_mv);
    }
    if (reports) printf("opname: %d reports, %d met beweging, gemiddeld |accel| = %.2f G\n", reports, motion, motion ? gsum / motion : 0);
    for (size_t k = 0; k < 0x10; k++) CHECK(!jc2_parse_report(b, k, &r));

    // Trilpakket: heen en terug, tegen de bitindeling 10-10-10-10
    uint8_t rp[JC2_RUMBLE_SIZE]; jc2_build_rumble(rp, 0x1F, 1, 0.5f); uint64_t bits = 0; for (int i = 0; i < 5; i++) bits |= (uint64_t)rp[2 + i] << (8 * i);
    CHECK(rp[0] == 0 && rp[1] == 0x5F && (bits & 0x3FF) == 0x187 && (bits >> 10 & 0x3FF) == 14500 >> 6 && (bits >> 20 & 0x3FF) == 0x112 && bits >> 30 == 29000 >> 6);
    // Beweging: plat en stil, dan draaien om x
    Jc2Motion mo = {0}; float ac[3], ra[3]; Jc2Report q = { .accel = {0, 0, 4096}, .gyro = {-18, 3, 20}, .has_motion = true };
    for (int i = 0; i < 48 * 20; i++) motionUpdate(&mo, &q, ac, ra);
    CHECK(fabsf(ac[2] + 1) < .001f && fabsf(ra[0]) < 1e-4f && fabsf(ra[2]) < 1e-4f);
    q.gyro[0] = 5898 - 18; for (int i = 0; i < 500; i++) motionUpdate(&mo, &q, ac, ra);
    CHECK(fabsf(ra[0] - 1) < .001f && fabsf(ra[1]) < 1e-3f); // 360 graden/s, en niet weggefilterd
    n = unhex("3BE0D341C6606ABC4DD7A2BB711EDD37", b, sizeof b); CHECK(motionSetFactoryBias(&mo, b) && fabsf(mo.bias[0] + 13.4f) < .2f);
    memset(b, 255, 16); CHECK(!motionSetFactoryBias(&mo, b));
    // Bewegingstest tegen vier denkbare soorten HOS; de sensor leest elke 5 ms, de achtergrond schrijft elke 4 ms
    for (int hos = 0; hos < 4; hos++) {
        MotionProbe p = {0}; float prev = 0, scale;
        for (float t = 0; t < PROBE_SECONDS; t += .005f) {
            float f[3]; probePattern((int)(t / .004f) * .004f, ac, f);
            const float v = hos == 0 ? (f[0] - prev) / .005f : hos == 1 ? f[0] : hos == 2 ? 0 : (f[0] - prev) / .005f * 6.2832f; prev = f[0];
            probeAdd(&p, ac, v, f[0]);
        }
        const MotionField r2 = probeResult(&p, &scale);
        CHECK(r2 == (hos == 1 ? MotionField_Rate : hos == 2 ? MotionField_None : MotionField_Angle));
        CHECK(fabsf(scale - (hos == 3 ? 1 / 6.2832f : 1)) < .02f);
    }

    printf("%d controles, %d fouten\n", g_checks, g_fail);
    return g_fail != 0;
}
