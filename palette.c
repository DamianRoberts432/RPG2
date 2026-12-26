#define PALETTE_IMPL
#include "game.h"

// Two looks for the same world. Cartoon is the original bright set with black
// outlines. Natural grades every world colour as its brush or pen is made: less
// saturated, a little warmer and darker, with tree, cactus and ruin outlines
// dropped and other thin dark lines softened to a dark earth tone. It is a
// colour-table swap, the way the Saturn swaps CRAM palettes, so it costs nothing
// per pixel. pal_world is set while the world is drawn, so the HUD and menus keep
// their own colours.
int look_natural = 1, pal_world = 0, pal_tone = PT_NATURE;
static uint32_t pal_key[256];
static COLORREF pal_val[256];

static int Clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

COLORREF PalColor(COLORREF c) {
    if (!look_natural || !pal_world) return c;
    uint32_t key = (uint32_t)c | ((uint32_t)(pal_tone & 3) << 24) | 0x80000000u;
    unsigned h = (key * 2654435761u) >> 24;
    if (pal_key[h] == key) return pal_val[h];
    int r = GetRValue(c), g = GetGValue(c), b = GetBValue(c), l = (r * 77 + g * 150 + b * 29) >> 8;
    static const int sat[4] = { 180, 170, 105, 135 }; // nature, foliage, figures and buildings, ground (out of 256)
    int s = sat[pal_tone & 3];
    r = l + (r - l) * s / 256; g = l + (g - l) * s / 256; b = l + (b - l) * s / 256;
    if (pal_tone == PT_FOLIAGE) { r = r * 80 / 100; g = g * 90 / 100; b = b + 12; } // leaves: deeper, cooler green than the grass
    else if (pal_tone == PT_GROUND) { r += 10; g -= 8; b -= 8; } // grass: a drab olive, like Diablo's fields
    else if (pal_tone == PT_FIGURE) { r = (r * 7 + 112) / 8; g = (g * 7 + 106) / 8; b = (b * 7 + 96) / 8; } // cloth and hide lean to a warm grey
    int dark = 255 - l; // warm, earthy shadows and mid-tones; whites (snow, cloud) stay neutral
    r = r * (256 + 10 * dark / 255) / 256; b = b * (256 - 30 * dark / 255) / 256;
    r -= 3 * r * (255 - Clamp8(r)) / 2550; g -= 3 * g * (255 - g) / 2550; b -= 3 * b * (255 - Clamp8(b)) / 2550; // deeper mid-tones keep shapes apart
    r = Clamp8(r) * 244 / 256 + 6; g = g * 244 / 256 + 6; b = Clamp8(b) * 244 / 256 + 6; // softer highlights, lifted blacks
    COLORREF out = RGB(Clamp8(r), Clamp8(g), Clamp8(b));
    pal_key[h] = key; pal_val[h] = out;
    return out;
}

HBRUSH PalSolidBrush(COLORREF c) { dev_draw_calls++; return CreateSolidBrush(PalColor(c)); }

HPEN PalPen(int style, int width, COLORREF c) {
    COLORREF p = PalColor(c);
    dev_draw_calls++;
    if (look_natural && pal_world && style == PS_SOLID && width <= 1) {
        int l = (GetRValue(p) * 77 + GetGValue(p) * 150 + GetBValue(p) * 29) >> 8;
        if (l < 64) p = RGB((GetRValue(p) + 92) / 2, (GetGValue(p) + 88) / 2, (GetBValue(p) + 72) / 2);
    }
    return CreatePen(style, width, p);
}

// An outline pen: drawn in the Cartoon look, left out in the Natural look.
HPEN InkPen(COLORREF c) { return look_natural && pal_world ? CreatePen(PS_NULL, 0, 0) : PalPen(PS_SOLID, 1, c); }

static void SaveLookSetting(void) {
    FILE *f = fopen("look.cfg", "w");
    if (f) { fprintf(f, "%d\n", look_natural); fclose(f); }
}
void ToggleLook(void) { look_natural = !look_natural; SaveLookSetting(); }
void LoadLookSetting(void) {
    FILE *f = fopen("look.cfg", "r"); int v;
    if (f) { if (fscanf(f, "%d", &v) == 1) look_natural = v != 0; fclose(f); }
}
