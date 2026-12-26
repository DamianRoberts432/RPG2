#ifndef PALETTE_H
#define PALETTE_H
// Natural or Cartoon look; see palette.c.
// Colour banks in the Natural look, like separate CRAM palettes on the Saturn: nature
// keeps the most colour, leaves sit deeper and cooler than the grass under them,
// and people, monsters and houses get plain, realistic tones.
enum { PT_NATURE, PT_FOLIAGE, PT_FIGURE, PT_GROUND };
extern int look_natural, pal_world, pal_tone;
COLORREF PalColor(COLORREF c);
HBRUSH PalSolidBrush(COLORREF c);
HPEN PalPen(int style, int width, COLORREF c);
HPEN InkPen(COLORREF c);
void ToggleLook(void);
void LoadLookSetting(void);
#ifndef PALETTE_IMPL
#define CreateSolidBrush(c) PalSolidBrush(c)
#define CreatePen(s, w, c) PalPen((s), (w), (c))
#define SetDCBrushColor(h, c) SetDCBrushColor((h), PalColor(c))
#define SetDCPenColor(h, c) SetDCPenColor((h), PalColor(c))
#endif
#endif
