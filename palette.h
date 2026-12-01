#ifndef PALETTE_H
#define PALETTE_H
// Natural or Cartoon look; see palette.c.
extern int look_natural, pal_world;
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
