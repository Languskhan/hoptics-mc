// Pictures of the bare Heltec boards' Site check page (128x64 SSD1306), drawn from the firmware's own oledRows() in
// the screen's own font (Adafruit GFX's 6x8 glcdfont, as SSD1306Display uses), one PPM per state. A preview tool, not
// a test: harness/sitecheck checks the rows themselves. MIT licence.
#include "hx_sitecheck.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#define PROGMEM
#include "glcdfont.c"

using namespace hxsite;

static uint8_t px[64][128];

static void text(int x, int y, const char *s)
{
    for (; *s && x <= 122; s++, x += 6) {
        const unsigned char c = (unsigned char)*s;
        for (int col = 0; col < 5; col++) {
            const uint8_t bits = font[c * 5 + col];
            for (int r = 0; r < 8; r++)
                if (bits >> r & 1)
                    px[y + r][x + col] = 1;
        }
    }
}

static void save(const char *name)
{
    const int S = 5, M = 24; // pixel size, bezel
    const int W = 128 * S + 2 * M, H = 64 * S + 2 * M;
    FILE *f = fopen(name, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const int px_x = (x - M) / S, px_y = (y - M) / S;
            uint8_t rgb[3] = {18, 18, 22}; // the board's black bezel
            if (x >= M && y >= M && px_x < 128 && px_y < 64) {
                const bool on = px[px_y][px_x] && (x - M) % S != S - 1 && (y - M) % S != S - 1; // a hint of pixel grid
                rgb[0] = on ? 236 : 4, rgb[1] = on ? 244 : 6, rgb[2] = on ? 255 : 10;
            }
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

static void page(const char *name)
{
    memset(px, 0, sizeof(px));
    char rows[8][22];
    oledRows(rows);
    for (int i = 0; i < 8; i++)
        if (rows[i][0])
            text(0, i * 8, rows[i]); // as hx_lite's row(): x 0, y = row * 8
    save(name);
}

static Input site(int floor, int boosted, int saving, int band, float peakAt, int peakDb, int width)
{
    Input in;
    in.freq = 910.525f;
    in.nNoise = MAX_NOISE;
    for (int i = 0; i < MAX_NOISE; i++)
        in.noise[i] = (int16_t)(floor + (i % 3) - 1);
    in.hasGain = true;
    in.gainBoosted = (int16_t)boosted;
    in.gainSaving = (int16_t)saving;
    in.nScan = GRID_POINTS;
    in.sweeps = 20;
    for (int i = 0; i < GRID_POINTS; i++) {
        const float f = SCAN_START + SCAN_STEP * i;
        in.scan[i] = (int16_t)(band + (peakDb && std::fabs(f - peakAt) < width / 2.0f + 0.01f ? peakDb : 0));
    }
    in.agcKnown = true;
    return in;
}

static void result(const char *name, const Input &in)
{
    report().r = analyze(in);
    finished(0, 0);
    page(name);
}

int main()
{
    page("oled_1_not_run.ppm");
    request(0);
    page("oled_2_listening.ppm");
    result("oled_3_cavity.ppm", site(-100, -100, -106, -105, 881.5f, 30, 26));
    result("oled_4_no_filter.ppm", site(-117, -117, -115, -110, 0, 0, 1));
    result("oled_5_wont_help.ppm", site(-98, -98, -98, -108, 0, 0, 1));
    result("oled_6_notch.ppm", site(-106, -106, -109, -108, 930, 35, 1));
    return 0;
}
