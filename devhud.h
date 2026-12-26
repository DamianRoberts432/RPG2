#ifndef DEVHUD_H
#define DEVHUD_H
// Developer overlay (F3): frame rate, frame time, draw calls, place and static
// memory. For diagnostics only; it goes before release.
extern int dev_hud_on, dev_draw_calls;
void DevHudFrame(void);
void DrawDevHud(HDC hdc);
#endif
