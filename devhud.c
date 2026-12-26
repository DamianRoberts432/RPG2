#include "game.h"

int dev_hud_on = 0, dev_draw_calls = 0;
static int fps, frames, draws_last;
static DWORD fps_from;
static LARGE_INTEGER qpf, prev;
static int frame_us, worst_us;

// MinGW's linker marks where the static data and zeroed tables start and end.
extern char __data_start__[], __data_end__[], __bss_start__[], __bss_end__[];

// Once per drawn frame: F3 toggles, and the frame rate and time are measured.
void DevHudFrame(void) {
    static int f3;
    int k = (GetAsyncKeyState(VK_F3) & 0x8000) != 0;
    if (k && !f3) dev_hud_on = !dev_hud_on;
    f3 = k;
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!qpf.QuadPart) { QueryPerformanceFrequency(&qpf); prev = now; fps_from = GetTickCount(); }
    frame_us = (int)((now.QuadPart - prev.QuadPart) * 1000000 / qpf.QuadPart); prev = now;
    if (frame_us > worst_us) worst_us = frame_us;
    frames++;
    DWORD t = GetTickCount();
    if (t - fps_from >= 1000) { fps = frames; frames = 0; fps_from = t; worst_us = frame_us; }
    draws_last = dev_draw_calls; dev_draw_calls = 0;
}

void DrawDevHud(HDC hdc) {
    if (!dev_hud_on) return;
    static const char *const biome_name[] = { "Grasslands", "Forest", "Desert", "Mountain", "Prairie", "Tundra", "Swamp", "Oasis", "Jungle", "Beach", "Ocean", "Lake", "River", "Cave", "Castle" };
    long data = (long)(__data_end__ - __data_start__), bss = (long)(__bss_end__ - __bss_start__);
    char line[6][96];
    snprintf(line[0], sizeof line[0], "DEV  F3 to hide   %s view", AfkViewActive() ? "AFK" : "top-down");
    snprintf(line[1], sizeof line[1], "FPS %d   frame %d.%d ms   worst %d.%d ms", fps, frame_us / 1000, frame_us / 100 % 10, worst_us / 1000, worst_us / 100 % 10);
    snprintf(line[2], sizeof line[2], "Draw calls %d (brushes + pens made)", draws_last);
    snprintf(line[3], sizeof line[3], "Screen %d (%d,%d)  %s%s", current_screen_index, screen_grid_x, screen_grid_y,
             (unsigned)current_biome < sizeof biome_name / sizeof biome_name[0] ? biome_name[current_biome] : "?", screen_wasteland ? " wasteland" : "");
    snprintf(line[4], sizeof line[4], "Hero %d.%02d, %d.%02d", FxTrunc(player_x), (int)((FxBits(player_x) & 0xFFFF) * 100 >> 16), FxTrunc(player_y), (int)((FxBits(player_y) & 0xFFFF) * 100 >> 16));
    snprintf(line[5], sizeof line[5], "Static RAM %ld KB (data %ld + tables %ld)  Saturn: 2048 KB + 4096 KB cart", (data + bss) / 1024, data / 1024, bss / 1024);
    int x = WINDOW_WIDTH - 470, y = 8;
    HBRUSH bg = GetStockObject(BLACK_BRUSH); RECT r = { x - 6, y - 4, WINDOW_WIDTH - 6, y + 6 * 16 + 4 };
    FillRect(hdc, &r, bg);
    SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(120, 255, 140));
    for (int i = 0; i < 6; i++) TextOut(hdc, x, y + i * 16, line[i], (int)strlen(line[i]));
}
