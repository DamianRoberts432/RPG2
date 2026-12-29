#include "game.h"
#include "pine_sprites.h"
#include "foliage_sprites.h"
#include "worldlife.h"
#include "procmath.h"

void DrawDroppedItems(HDC hdc) {
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        DroppedInventoryItem *drop = &dropped_items[i];
        if (!drop->active || drop->screen_id != current_screen_index) continue;
        DWORD age = GetTickCount() - drop->dropped_at;
        if (!drop->legendary && age > DROPPED_ITEM_LIFETIME_MS - 30000 && (world_frame / 8) % 2) continue;
        int sx, sy; GetIsoCoords(drop->x, drop->y, &sx, &sy);
        if (strcmp(drop->item.name, "Spear") == 0) {
            HPEN shaft = CreatePen(PS_SOLID, 2, RGB(150, 110, 70)); HGDIOBJ old_s = SelectObject(hdc, shaft);
            MoveToEx(hdc, sx - 14, sy + 3, NULL); LineTo(hdc, sx + 12, sy - 3);
            HPEN tip = CreatePen(PS_SOLID, 3, RGB(210, 215, 225)); SelectObject(hdc, tip);
            MoveToEx(hdc, sx + 12, sy - 3, NULL); LineTo(hdc, sx + 17, sy - 4);
            SelectObject(hdc, old_s); DeleteObject(shaft); DeleteObject(tip);
            continue;
        }
        HBRUSH b = CreateSolidBrush(RGB(170, 150, 110)); HGDIOBJ old = SelectObject(hdc, b);
        POINT pack[] = { {sx - 6, sy - 4}, {sx + 6, sy - 4}, {sx + 7, sy + 5}, {sx - 7, sy + 5} };
        Polygon(hdc, pack, 4); SelectObject(hdc, old); DeleteObject(b);
    }
}

static int FloorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

void GetIsoCoords(fx cx, fx cy, int *sx, int *sy) {
    int raw_x = FxTrunc((cx - cy) * (TILE_WIDTH / 2));
    int raw_y = FxTrunc((cx + cy) * (TILE_HEIGHT / 2));
    *sx = raw_x - cam_x + (WINDOW_WIDTH / 2);
    *sy = raw_y - cam_y + (WINDOW_HEIGHT / 2) - HillAt(cx, cy);
}

void TileCorners(int c, int r, POINT q[4]) {
    static const int dc[4] = { 0, 1, 1, 0 }, dr[4] = { 0, 0, 1, 1 };
    for (int k = 0; k < 4; k++) { int x, y; GetIsoCoords(FxI(c + dc[k]), FxI(r + dr[k]), &x, &y); q[k].x = x; q[k].y = y; }
}

// Rolling ground: every tile with a raised corner is redrawn lifted, a little
// brighter on slopes facing the top of the screen and darker on the far side.
// Low-poly ground: every tile is two flat-shaded triangles, lit by its slope,
// the left half catching a little more sun, with a small per-tile tone change.
void DrawHillGround(HDC hdc, COLORREF base) {
    if (current_biome == BIOME_CAVE || in_cave) return;
    HBRUSH br[9];
    for (int k = 0; k < 9; k++) {
        int m = 256 + (k - 4) * 3, rr = GetRValue(base) * m / 256, gg = GetGValue(base) * m / 256, bb = GetBValue(base) * m / 256;
        br[k] = CreateSolidBrush(RGB(rr > 255 ? 255 : rr, gg > 255 ? 255 : gg, bb > 255 ? 255 : bb));
    }
    HGDIOBJ old = SelectObject(hdc, br[4]);
    for (int r = 0; r < MAP_SIZE; r++) for (int c = 0; c < MAP_SIZE; c++) {
        int a = HillCorner(c, r), b = HillCorner(c + 1, r), d = HillCorner(c + 1, r + 1), e = HillCorner(c, r + 1);
        if (VISUAL_MAP[r][c] == 12) continue;
        POINT q[4]; TileCorners(c, r, q);
        if (q[1].x < -TILE_WIDTH || q[3].x > WINDOW_WIDTH + TILE_WIDTH || q[2].y < -TILE_HEIGHT || q[0].y > WINDOW_HEIGHT + TILE_HEIGHT) continue;
        int gx = (b + d) - (a + e), gy = (e + d) - (a + b), lvl = 4 - (2 * gx + gy) / 2;
        // the tone changes in big patches of 3x3 tiles, shifted per row of patches so they don't line up in a grid;
        // only sloped tiles split into a lit and a shaded half
        int pr = r / 3, pc = (c + (pr % 2) * 2) / 3, v = (int)((unsigned)RainHash(current_screen_index * 131 + pr * 97 + pc) % 3u) - 1;
        int slope = abs(2 * gx + gy) >= 6, lt = lvl + v + slope, rt = lvl + v - slope;
        POINT L[3] = { q[0], q[2], q[3] }, Rt[3] = { q[0], q[1], q[2] };
        SelectObject(hdc, br[lt < 0 ? 0 : lt > 8 ? 8 : lt]); Polygon(hdc, L, 3);
        SelectObject(hdc, br[rt < 0 ? 0 : rt > 8 ? 8 : rt]); Polygon(hdc, Rt, 3);
    }
    SelectObject(hdc, old);
    for (int k = 0; k < 9; k++) DeleteObject(br[k]);
}

COLORREF GetTileColor(uint8_t id, int side) {
    if (id == 1)  return side ? RGB(80, 85, 95)    : RGB(110, 115, 125); 
    if (id == 10) return side ? RGB(215, 160, 40)  : RGB(255, 205, 70);
    if (id == 12) return side ? RGB(45, 135, 215)  : RGB(56, 176, 248);
    return side ? RGB(85, 155, 70)   : RGB(105, 185, 85);
}

// Water: two shades of blue. The light web is Voronoi caustics, light where two
// cells meet. The pattern repeats every CAUSTIC_PERIOD tiles and loops over
// CAUSTIC_FRAMES while each cell's point circles slowly. It is baked once into
// 1-bit tile masks (36 KB, a set of animated VDP2 cells on the Saturn), and each
// water tile copies the piece that lines up with its map position.
#define CAUSTIC_PERIOD 3
#define CAUSTIC_CELLS 2
#define CAUSTIC_FRAMES 16
#define CAUSTIC_N (CAUSTIC_PERIOD * CAUSTIC_CELLS)
#define CAUSTIC_TILES (CAUSTIC_PERIOD * CAUSTIC_PERIOD)
static unsigned char caustic_mask[CAUSTIC_FRAMES][CAUSTIC_TILES][TILE_HEIGHT][TILE_WIDTH / 8];
static HDC caustic_dc;

static void BakeCaustics(void) {
    static fx px[CAUSTIC_N][CAUSTIC_N], py[CAUSTIC_N][CAUSTIC_N];
    for (int f = 0; f < CAUSTIC_FRAMES; f++) {
        for (int j = 0; j < CAUSTIC_N; j++)
            for (int i = 0; i < CAUSTIC_N; i++) {
                int h = abs(RainHash(j * 71 + i * 13 + 5));
                uint32_t a = (uint32_t)h * 2654435761u + ((uint32_t)f << 28); // one full circle per loop
                px[j][i] = FxI(i) + FX(0.5) + FxI(h % 41 - 20) / 100 + FxMul(FX(0.2), FxCosTurn(a));
                py[j][i] = FxI(j) + FX(0.5) + FxI(h / 41 % 41 - 20) / 100 + FxMul(FX(0.2), FxSinTurn(a));
            }
        for (int t = 0; t < CAUSTIC_TILES; t++)
            for (int y = 0; y < TILE_HEIGHT; y++)
                for (int x = 0; x < TILE_WIDTH; x++) {
                    fx u = FxI(x - TILE_WIDTH / 2) / TILE_WIDTH + FxI(y) / TILE_HEIGHT, v = FxI(y) / TILE_HEIGHT - FxI(x - TILE_WIDTH / 2) / TILE_WIDTH;
                    if (u < FX(0.0) || v < FX(0.0) || u >= FX(1.0) || v >= FX(1.0)) continue; // outside the diamond
                    fx X = (u + FxI(t % CAUSTIC_PERIOD)) * CAUSTIC_CELLS, Y = (v + FxI(t / CAUSTIC_PERIOD)) * CAUSTIC_CELLS, d1 = FX_MAX, d2 = FX_MAX;
                    for (int dj = -1; dj <= 1; dj++)
                        for (int di = -1; di <= 1; di++) {
                            int i = FxFloor(X) + di, j = FxFloor(Y) + dj, wi = (i + CAUSTIC_N) % CAUSTIC_N, wj = (j + CAUSTIC_N) % CAUSTIC_N;
                            fx d = FxLen(px[wj][wi] + FxI(i - wi) - X, py[wj][wi] + FxI(j - wj) - Y);
                            if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
                        }
                    if (d2 - d1 < FX(0.075)) caustic_mask[f][t][y][x >> 3] |= (unsigned char)(1 << (x & 7));
                }
    }
}

static void BuildCausticSheet(HDC hdc) { // the PC copy: one sheet of the masks in the light shade, magenta elsewhere
    BakeCaustics();
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), TILE_WIDTH, -(TILE_HEIGHT * CAUSTIC_FRAMES * CAUSTIC_TILES), 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
    void *bits = NULL;
    HBITMAP b = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!b || !bits) { if (b) DeleteObject(b); return; }
    uint32_t *p = (uint32_t *)bits;
    for (int f = 0; f < CAUSTIC_FRAMES; f++)
        for (int t = 0; t < CAUSTIC_TILES; t++)
            for (int y = 0; y < TILE_HEIGHT; y++)
                for (int x = 0; x < TILE_WIDTH; x++)
                    *p++ = (caustic_mask[f][t][y][x >> 3] >> (x & 7)) & 1 ? 0x5C94BCu : 0xFF00FFu; // a soft light web, not bright lines
    caustic_dc = CreateCompatibleDC(hdc);
    SelectObject(caustic_dc, b);
}

// Wavy shimmer kept for the peyote mirage.
fx WaveAt(fx x, fx y, fx t) {
    int64_t a = ((int64_t)FxBits(x) * FX(0.9) + (int64_t)FxBits(y) * FX(0.4) + (int64_t)FxBits(t) * FX(1.3)) >> 16;
    int64_t b = (-(int64_t)FxBits(x) * FX(0.35) + (int64_t)FxBits(y) * FX(1.1) + (int64_t)FxBits(t) * FX(0.8)) >> 16;
    return FxSinTurn(FxTurn64(a)) / 2 + FxSinTurn(FxTurn64(b)) / 2;
}

// Water depth: how many tiles each water tile lies from the shore (0-3), worked
// out once per screen into a byte map.
static uint8_t water_depth[MAP_SIZE][MAP_SIZE];
static int water_depth_for = -1;
static int WaterDepthAt(int c, int r) {
    if (c < 0 || r < 0 || c >= MAP_SIZE || r >= MAP_SIZE) return 3;
    if (water_depth_for != current_screen_index) {
        for (int y = 0; y < MAP_SIZE; y++) for (int x = 0; x < MAP_SIZE; x++) {
            int d = 0;
            if (VISUAL_MAP[y][x] == 12) for (d = 1; d < 4; d++) { // grow a square ring until it touches land
                int land = 0;
                for (int k = -d; k <= d && !land; k++) {
                    static const int sgn[2] = { -1, 1 };
                    for (int s = 0; s < 2 && !land; s++) {
                        int ax = x + k, ay = y + sgn[s] * d, bx = x + sgn[s] * d, by = y + k;
                        land = (ax >= 0 && ay >= 0 && ax < MAP_SIZE && ay < MAP_SIZE && VISUAL_MAP[ay][ax] != 12)
                            || (bx >= 0 && by >= 0 && bx < MAP_SIZE && by < MAP_SIZE && VISUAL_MAP[by][bx] != 12);
                    }
                }
                if (land) break;
            }
            water_depth[y][x] = (uint8_t)(d > 3 ? 3 : d);
        }
        water_depth_for = current_screen_index;
    }
    return VISUAL_MAP[r][c] == 12 ? water_depth[r][c] : 0;
}
// A tile corner's depth: the four tiles that meet there, out of 12.
static int WaterCornerDepth(int c, int r) { return WaterDepthAt(c - 1, r - 1) + WaterDepthAt(c, r - 1) + WaterDepthAt(c - 1, r) + WaterDepthAt(c, r); }
static TRIVERTEX WaterVertex(int x, int y, int depth) {
    // Layer 1, the bed: the sandy, weedy floor shows through shallow water.
    // Layer 2, the body: deeper water covers it, mixed by depth like a see-through layer.
    COLORREF shallow = PalColor(RGB(96, 156, 140)), deep = PalColor(RGB(26, 74, 140));
    int k = depth > 12 ? 12 : depth;
    TRIVERTEX v = { x, y, (COLOR16)((GetRValue(shallow) * (12 - k) + GetRValue(deep) * k) / 12 << 8),
                    (COLOR16)((GetGValue(shallow) * (12 - k) + GetGValue(deep) * k) / 12 << 8),
                    (COLOR16)((GetBValue(shallow) * (12 - k) + GetBValue(deep) * k) / 12 << 8), 0 };
    return v;
}

void DrawFlowingRiver(HDC hdc, int sx, int sy, int tile_seed) {
    int c = tile_seed % MAP_SIZE, r = tile_seed / MAP_SIZE;
    // Gouraud-shaded diamond (VDP1 does this per polygon for free): each corner
    // takes its colour from how deep the water is there.
    TRIVERTEX v[4] = { WaterVertex(sx, sy, WaterCornerDepth(c, r)), WaterVertex(sx + TILE_WIDTH / 2, sy + TILE_HEIGHT / 2, WaterCornerDepth(c + 1, r)),
                       WaterVertex(sx, sy + TILE_HEIGHT, WaterCornerDepth(c + 1, r + 1)), WaterVertex(sx - TILE_WIDTH / 2, sy + TILE_HEIGHT / 2, WaterCornerDepth(c, r + 1)) };
    GRADIENT_TRIANGLE tri[2] = { { 0, 1, 2 }, { 0, 2, 3 } };
    GradientFill(hdc, v, 4, tri, 2, GRADIENT_FILL_TRIANGLE);
    HGDIOBJ op = SelectObject(hdc, GetStockObject(NULL_PEN));
    if (!caustic_dc) BuildCausticSheet(hdc);
    if (caustic_dc) {
        int f = (int)(GetTickCount() / 220 % CAUSTIC_FRAMES), k = (f * CAUSTIC_PERIOD + r % CAUSTIC_PERIOD) * CAUSTIC_PERIOD + c % CAUSTIC_PERIOD;
        TransparentBlt(hdc, sx - TILE_WIDTH / 2, sy, TILE_WIDTH, TILE_HEIGHT, caustic_dc, 0, k * TILE_HEIGHT, TILE_WIDTH, TILE_HEIGHT, RGB(255, 0, 255));
    }
    // Layer 3, the surface: a few short sky glints drift across the deeper water.
    int depth = WaterDepthAt(c, r);
    unsigned h = (unsigned)RainHash(tile_seed * 37 + current_screen_index * 17);
    DWORD now = GetTickCount();
    if (depth >= 2 && h % 4u == 0) {
        int t = (int)((now / 90 + h) % 40u), gx = sx - 14 + t * 28 / 40, gy = sy + 6 + (int)(h / 4u % 12u);
        HPEN gp = CreatePen(PS_SOLID, 1, RGB(205, 225, 238)); HGDIOBJ prev = SelectObject(hdc, gp);
        MoveToEx(hdc, gx, gy, NULL); LineTo(hdc, gx + 3 + (int)(h % 3u), gy);
        SelectObject(hdc, prev); DeleteObject(gp);
    }
    // Now and then a fish's dark shape glides under the surface, never a yellow mark.
    if (depth >= 1 && h % 13u == 1u) {
        int dir = h & 64 ? 1 : -1, fx_ = sx + dir * (FxTrunc(FxSinTurn((uint32_t)(now / 16 + h) << 20) * 8)), fy = sy + TILE_HEIGHT / 2;
        HBRUSH fb = CreateSolidBrush(RGB(22, 52, 84)); HGDIOBJ prev = SelectObject(hdc, fb);
        Ellipse(hdc, fx_ - 4, fy - 2, fx_ + 4, fy + 2);
        POINT tail[3] = { { fx_ - dir * 3, fy }, { fx_ - dir * 7, fy - 2 }, { fx_ - dir * 7, fy + 2 } };
        Polygon(hdc, tail, 3); SelectObject(hdc, prev); DeleteObject(fb);
    }
    SelectObject(hdc, op);
}

// Foam: a white band along every edge where water meets land, breathing in and out with the swell.
void DrawShoreFoam(HDC hdc, int c, int r, int sx, int sy) {
    int w = 5 + FxTrunc(FxMul(FX(2.0), FxSinTurn(FxTurn64((int64_t)GetTickCount() * FX_ONE / 700 + c * FX(0.8) + r * FX(0.5)))));
    POINT n[4] = { {sx, sy}, {sx + TILE_WIDTH / 2, sy + TILE_HEIGHT / 2}, {sx, sy + TILE_HEIGHT}, {sx - TILE_WIDTH / 2, sy + TILE_HEIGHT / 2} }, in[4];
    for (int i = 0; i < 4; i++) { in[i].x = n[i].x + (sx - n[i].x) * w / (TILE_HEIGHT / 2); in[i].y = n[i].y + (sy + TILE_HEIGHT / 2 - n[i].y) * w / (TILE_HEIGHT / 2); }
    static const struct { int dc, dr, a, b; } edge[4] = { { 0, -1, 0, 1 }, { -1, 0, 3, 0 }, { 0, 1, 2, 3 }, { 1, 0, 1, 2 } };
    HBRUSH foam = CreateSolidBrush(RGB(236, 246, 252)); HGDIOBJ old = SelectObject(hdc, foam), op = SelectObject(hdc, GetStockObject(NULL_PEN));
    for (int i = 0; i < 4; i++) {
        int nc = c + edge[i].dc, nr = r + edge[i].dr;
        if (nc < 0 || nr < 0 || nc >= MAP_SIZE || nr >= MAP_SIZE || VISUAL_MAP[nr][nc] == 12) continue;
        POINT band[4] = { n[edge[i].a], n[edge[i].b], in[edge[i].b], in[edge[i].a] };
        Polygon(hdc, band, 4);
    }
    SelectObject(hdc, op); SelectObject(hdc, old); DeleteObject(foam);
}

// A soft see-through pool of light: brightest at the centre, fading to nothing
// at the edge, so it reads as a glow and never as a ring. One small cached
// 64x32 sprite per colour (at most 4), stretched and blended like a Saturn VDP1
// half-transparent sprite.
void InjectDynamicGlowPass(HDC hdc, int hx, int hy, int radius, COLORREF light_color, int alpha) {
    enum { GW = 64, GH = 32, GN = 4 };
    static HDC gdc[GN]; static HBITMAP gbm[GN]; static COLORREF gcol[GN]; static int gused;
    if (radius < 2 || alpha <= 0) return;
    int k = 0;
    while (k < gused && gcol[k] != light_color) k++;
    if (k == gused) {
        if (gused == GN) k = 0; // table full: share the first colour rather than grow
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), GW, -GH, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
        void *bits = NULL; gbm[k] = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!gbm[k] || !bits) return;
        unsigned char *px = (unsigned char *)bits;
        for (int j = 0; j < GH; j++) for (int i = 0; i < GW; i++, px += 4) {
            fx dx = FxI(2 * i - GW + 1) / GW, dy = FxI(2 * j - GH + 1) / GH, d2 = FxMul(dx, dx) + FxMul(dy, dy);
            fx f = d2 < FX(1.0) ? FX(1.0) - d2 : FX(0.0);
            int a = FxTrunc(FxMul(FxMul(f, f), FX(255.0))); // premultiplied for AC_SRC_ALPHA
            px[0] = (unsigned char)(GetBValue(light_color) * a / 255);
            px[1] = (unsigned char)(GetGValue(light_color) * a / 255);
            px[2] = (unsigned char)(GetRValue(light_color) * a / 255);
            px[3] = (unsigned char)a;
        }
        gdc[k] = CreateCompatibleDC(hdc); SelectObject(gdc[k], gbm[k]); gcol[k] = light_color; gused++;
    }
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, (BYTE)(alpha > 255 ? 255 : alpha), AC_SRC_ALPHA };
    AlphaBlend(hdc, hx - radius, hy - radius / 2, 2 * radius, radius, gdc[k], 0, 0, GW, GH, bf);
}

// Firelight breathes slowly: one swell about every 4 seconds, not a flicker.
static fx SlowFirePulse(int seed) {
    return FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) + FxI(seed)));
}

void DrawInteractiveTorches(HDC hdc, int sx, int sy) {
    for (int side = -1; side <= 1; side += 2) {
        int tsx = sx + (side * 28); int tsy = sy + 4;
        RECT iron_bracket = { tsx - 3, tsy + 2, tsx + 3, tsy + 16 };
        HBRUSH iron_b = CreateSolidBrush(RGB(45, 48, 55)); FillRect(hdc, &iron_bracket, iron_b); DeleteObject(iron_b);
        int flicker = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 6 + FxI(side))) * 3);
        HBRUSH fire_b = CreateSolidBrush(RGB(255, 130 + flicker * 20, 20));
        RECT fire_core = { tsx - 4, tsy - 6 + flicker, tsx + 4, tsy + 4 };
        FillRect(hdc, &fire_core, fire_b); DeleteObject(fire_b);
        InjectDynamicGlowPass(hdc, tsx, tsy, 26, RGB(255, 160, 40), 70 + FxTrunc(SlowFirePulse(side) * 15));
    }
}

void DrawCampfires(HDC hdc) {
    for (int i = 0; i < MAX_CAMPFIRES; i++) {
        if (!campfires[i].active || campfires[i].screen_id != current_screen_index) continue;
        int csx, csy; GetIsoCoords(campfires[i].x, campfires[i].y, &csx, &csy);
        
        HBRUSH log_b = CreateSolidBrush(RGB(110, 65, 35)); HGDIOBJ old = SelectObject(hdc, log_b);
        RECT log1 = { csx - 8, csy + 2, csx + 8, csy + 6 };
        RECT log2 = { csx - 4, csy - 2, csx + 4, csy + 8 };
        FillRect(hdc, &log1, log_b); FillRect(hdc, &log2, log_b);
        SelectObject(hdc, old); DeleteObject(log_b);

        InjectDynamicGlowPass(hdc, csx, csy + 2, 56, RGB(255, 150, 50), 100 + FxTrunc(SlowFirePulse(i) * 25));
        int flick = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 6 + FxI(i))) * 3);
        HBRUSH fire_b = CreateSolidBrush(RGB(255, 140 + flick * 15, 30)); HGDIOBJ prev_fire = SelectObject(hdc, fire_b);
        POINT flame[] = {{csx, csy - 14 + flick}, {csx + 6, csy + 2}, {csx - 6, csy + 2}};
        Polygon(hdc, flame, 3);
        SelectObject(hdc, prev_fire); DeleteObject(fire_b);

        if (IsNearPoint(campfires[i].x, campfires[i].y, FxI(2))) {
            char label[40];
            sprintf(label, "Wood %d/%d  [X] add", CampfireWoodCount(i), CAMPFIRE_MAX_WOOD);
            SetTextColor(hdc, RGB(255, 225, 150)); SetBkMode(hdc, TRANSPARENT);
            TextOut(hdc, csx - 55, csy - 36, label, (int)strlen(label));
        }
    }
}

static void DrawCanopyBlob(HDC hdc, int cx, int cy, int r, COLORREF color) {
    int h = r * 4 / 5;
    POINT blob[] = {{cx - r, cy}, {cx - r / 2, cy - h}, {cx + r / 2, cy - h}, {cx + r, cy}, {cx + r / 2, cy + h}, {cx - r / 2, cy + h}};
    HBRUSH b = CreateSolidBrush(color); HGDIOBJ old = SelectObject(hdc, b);
    Polygon(hdc, blob, 6); SelectObject(hdc, old); DeleteObject(b);
}

// Broadleaf trees follow the seasons: green in spring/summer, orange, red or
// gold in fall, and bare branches in winter. Apple trees are among these.
static void DrawDeciduousCanopy(HDC hdc, int sx, int sy, int tile_seed) {
    static const COLORREF spring[3] = { RGB(85, 160, 60), RGB(110, 185, 75), RGB(140, 205, 95) };
    static const COLORREF summer[3] = { RGB(55, 125, 45), RGB(75, 150, 60), RGB(95, 180, 75) };
    static const COLORREF fall[3][3] = {
        { RGB(190, 95, 30), RGB(215, 125, 40), RGB(240, 160, 60) },
        { RGB(150, 45, 30), RGB(180, 65, 40), RGB(210, 95, 50) },
        { RGB(190, 150, 35), RGB(215, 180, 55), RGB(235, 205, 85) } };
    if (current_season == SEASON_WINTER || screen_wasteland) {
        // The tapering trunk is drawn with the tree; it forks here into branches
        // that go from a thick limb at the elbow to a thin twig at the tip.
        static const signed char limb[4][6] = { { 0, 2, -6, -3, -11, -8 }, { 0, -2, 6, -7, 11, -12 }, { 0, -6, -3, -12, -5, -17 }, { 0, -10, 0, -15, 1, -20 } };
        HPEN branch = CreatePen(PS_SOLID, 2, RGB(110, 80, 60)), twig = CreatePen(PS_SOLID, 1, RGB(110, 80, 60)); HGDIOBJ old_p = SelectObject(hdc, branch);
        for (int k = 0; k < 4; k++) {
            const signed char *L = limb[k];
            SelectObject(hdc, branch); MoveToEx(hdc, sx + L[0], sy + L[1], NULL); LineTo(hdc, sx + L[2], sy + L[3]);
            SelectObject(hdc, twig); LineTo(hdc, sx + L[4], sy + L[5]);
            if (L[2]) { MoveToEx(hdc, sx + L[2], sy + L[3], NULL); LineTo(hdc, sx + L[2] + (L[2] < 0 ? 2 : -2), sy + L[3] - 5); } // a forked twig
        }
        SelectObject(hdc, old_p); DeleteObject(branch); DeleteObject(twig);
        if (snow_cover > FX(0.25)) {
            HPEN snow = CreatePen(PS_SOLID, 2, RGB(240, 244, 250)); old_p = SelectObject(hdc, snow);
            MoveToEx(hdc, sx - 9, sy - 8, NULL); LineTo(hdc, sx - 4, sy - 4);
            MoveToEx(hdc, sx + 4, sy - 7, NULL); LineTo(hdc, sx + 10, sy - 12);
            SelectObject(hdc, old_p); DeleteObject(snow);
        }
        return;
    }
    const COLORREF *c = current_season == SEASON_SPRING ? spring : current_season == SEASON_SUMMER ? summer : fall[(tile_seed / 3) % 3];
    DrawCanopyBlob(hdc, sx, sy - 12, 12, c[0]);
    DrawCanopyBlob(hdc, sx - 9, sy - 2, 11, c[1]);
    DrawCanopyBlob(hdc, sx + 9, sy - 1, 11, c[1]);
    DrawCanopyBlob(hdc, sx + 1, sy - 8, 9, c[2]);
}

// A few trees (many in forests) are tall old giants: a high crown over the
// normal canopy. When the hero walks just behind one its leaves turn lacy so
// you can still see yourself and anything attacking you.
// What each tree tile grows into, shared by the tree, its giant crown and its shadow
// so they always agree.
enum { TREE_PINE, TREE_SAPLING, TREE_LEAFY, TREE_BARE, TREE_WILLOW };
int IsWillowTree(int tile_seed) { // weeping willows: two trees in three within 2 tiles of water (not in snow or sand)
    if (in_cave || current_biome == BIOME_TUNDRA || current_biome == BIOME_DESERT || (unsigned)RainHash(tile_seed * 13 + current_screen_index) % 3u == 0) return 0;
    int tr = tile_seed / MAP_SIZE, tc = tile_seed % MAP_SIZE;
    for (int r = tr - 2; r <= tr + 2; r++) for (int c = tc - 2; c <= tc + 2; c++)
        if (r >= 0 && c >= 0 && r < MAP_SIZE && c < MAP_SIZE && VISUAL_MAP[r][c] == 12) return 1;
    return 0;
}
static fx SaplingGrowth(int tile_seed) { // young pines grow from half size to full size
    fx full_at = FxI(180) + FxI(tile_seed % 90);
    return world_tick >= full_at ? FxI(1) : FX(0.5) + FxMul(FX(0.4), FxDiv(world_tick, full_at));
}
static int TreeKind(int tile_seed) {
    if (screen_wasteland) return TREE_BARE; // dead trees in a wasteland
    if (IsWillowTree(tile_seed)) return TREE_WILLOW;
    if (IsDeciduousTree(tile_seed)) return current_season == SEASON_WINTER ? TREE_BARE : TREE_LEAFY;
    return tile_seed % 2 != 0 && SaplingGrowth(tile_seed) < FxI(1) ? TREE_SAPLING : TREE_PINE;
}

int IsBigTree(int tile_seed) {
    if (in_cave) return 0;
    int kind = TreeKind(tile_seed);
    if (kind == TREE_SAPLING || kind == TREE_WILLOW) return 0; // young trees and willows never carry a giant crown
    int h = abs(RainHash(tile_seed * 7919 + 17)) % 100;
    if (current_biome == BIOME_FOREST) return h < 10;
    return (current_biome == BIOME_GRASSLANDS || current_biome == BIOME_SWAMP || current_biome == BIOME_OASIS) && h < 6;
}

static void AlphaRegion(HDC hdc, HRGN rg, COLORREF col, int alpha);
// One sway and one height for the whole tree, so the trunk, the canopy and a
// giant's high crown always move together and never come apart.
static int TreeSwayPx(int tile_seed) {
    int phase = (FxMulI(world_tick, FxI(2)) + tile_seed) & 31;
    return FxTrunc(FxSinTurn((uint32_t)phase << 27) * 2) * (3 + abs(wind_dir)) / 3;
}
static int TreeTallPx(int tile_seed) {
    return current_biome == BIOME_FOREST && IsBigTree(tile_seed) && TreeKind(tile_seed) != TREE_PINE ? 16 : 0; // only broad giants stand on a long trunk; a pine giant is just a bigger sprite
}

// Pines are the hand-drawn sprites in pine_sprites.c: 4bpp, one 16-colour palette
// each, scaled to the tree's size (VDP1 scaled sprites on a Saturn). Snow is a
// second palette with the sunlit greens whitened, so it costs no extra pixels.
// The canopy sways over a rooted trunk, and a pine with the hero just behind it
// goes half see-through (VDP1 half-transparency).
#define PINE_TRUNK_ROWS 7
// A squared-off stump, drawn as a little isometric block (shaded left face,
// lit right face, top) with the faintest outline: three flat VDP1 quads.
static void DrawStumpBlock(HDC hdc, int x, int foot_y, int hw, int h) {
    int s = hw / 2 + 1, t = foot_y - h;
    POINT lf[] = { {x - hw, t - s}, {x, t}, {x, foot_y}, {x - hw, foot_y - s} };
    POINT rf[] = { {x, t}, {x + hw, t - s}, {x + hw, foot_y - s}, {x, foot_y} };
    POINT tp[] = { {x - hw, t - s}, {x, t - 2 * s}, {x + hw, t - s}, {x, t} };
    int tone = pal_tone; pal_tone = PT_NATURE; // bark keeps its brown, not the leaf tone
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(74, 54, 40)); HGDIOBJ op = SelectObject(hdc, pen);
    HBRUSH dk = CreateSolidBrush(RGB(92, 66, 48)), lt = CreateSolidBrush(RGB(134, 98, 68)), tb = CreateSolidBrush(RGB(158, 124, 88));
    HGDIOBJ ob = SelectObject(hdc, dk); Polygon(hdc, lf, 4);
    SelectObject(hdc, lt); Polygon(hdc, rf, 4);
    SelectObject(hdc, tb); Polygon(hdc, tp, 4);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(dk); DeleteObject(lt); DeleteObject(tb); DeleteObject(pen);
    pal_tone = tone;
}
#define PINE_SCALE FX(0.86)     // a grown pine stands about 48 px tall
#define PINE_GIANT_SCALE FX(1.3)
static void DrawPineSprite(HDC hdc, int root_x, int sway_x, int foot_y, int tile_seed) {
    static HDC atlas; static uint32_t *apx; static int atlas_look = -1, atlas_w, row_h, col_x[PINE_SPRITE_N];
    int look = look_natural && pal_world;
    if (!atlas) {
        for (int k = 0; k < PINE_SPRITE_N; k++) { col_x[k] = atlas_w; atlas_w += pine_sprites[k].w; if (pine_sprites[k].h > row_h) row_h = pine_sprites[k].h; }
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), atlas_w, -2 * row_h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
        HBITMAP bm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, (void **)&apx, NULL, 0);
        if (!bm || !apx) { if (bm) DeleteObject(bm); return; }
        atlas = CreateCompatibleDC(hdc); SelectObject(atlas, bm);
    }
    if (atlas_look != look) { // unpack every sprite twice (green, snowy) through the current look's palette
        int tone = pal_tone; pal_tone = PT_NATURE; // muted like the rest of nature, but keeping the drawing's greens (not the cooler leaf tone)
        for (int k = 0; k < PINE_SPRITE_N; k++) for (int snow = 0; snow < 2; snow++) {
            const PineSprite *sp = &pine_sprites[k];
            uint32_t lut[16] = { 0 };
            for (int i = 1; i < 16; i++) {
                int v = sp->pal[i], r = (v & 31) << 3, g = (v >> 5 & 31) << 3, b = (v >> 10 & 31) << 3;
                COLORREF c = PalColor(RGB(r, g, b));
                r = GetRValue(c); g = GetGValue(c); b = GetBValue(c);
                int w = !snow || i == 15 ? 0 : (r * 77 + g * 150 + b * 29) >> 8 > 120 ? 75 : 18; // snow sits on the sunlit needles
                r += (236 - r) * w / 100; g += (241 - g) * w / 100; b += (248 - b) * w / 100;
                lut[i] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
            }
            for (int y = 0; y < sp->h; y++) for (int x = 0; x < sp->w; x++) {
                int n = y * sp->w + x, v = sp->px[n >> 1] >> (n & 1 ? 0 : 4) & 15;
                apx[(snow * row_h + y) * atlas_w + col_x[k] + x] = lut[v];
            }
        }
        pal_tone = tone; atlas_look = look;
    }
    int k = (int)((unsigned)RainHash(tile_seed * 5 + 3) % PINE_SPRITE_N), r = tile_seed / MAP_SIZE, c = tile_seed % MAP_SIZE;
    const PineSprite *sp = &pine_sprites[k];
    fx scale = IsBigTree(tile_seed) ? PINE_GIANT_SCALE : PINE_SCALE;
    int dw = FxTrunc(sp->w * scale), dh = FxTrunc(sp->h * scale), ox = FxTrunc(sp->ox * scale), th = FxTrunc(PINE_TRUNK_ROWS * scale);
    fx depth = FxI(c + r) - (player_x + player_y), across = FxI(c - r) - (player_x - player_y);
    int lacy = depth > FX(0.3) && depth < FxI(5) && across > -FX(2.5) && across < FX(2.5); // hero just behind: see-through needles
    int row = snow_cover > FX(0.25) ? row_h : 0;
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, (BYTE)(lacy ? 130 : 255), AC_SRC_ALPHA };
    int hw = (FxTrunc(sp->trunk_w * scale) + 3) / 2; if (hw < 3) hw = 3;
    DrawStumpBlock(hdc, root_x, foot_y, hw, th + 1); // the lowest needles cover its top
    AlphaBlend(hdc, sway_x - ox, foot_y - dh, dw, dh - th, atlas, col_x[k], row, sp->w, sp->h - PINE_TRUNK_ROWS, bf);
    AlphaBlend(hdc, root_x - ox, foot_y - th, dw, th, atlas, col_x[k], row + sp->h - PINE_TRUNK_ROWS, sp->w, PINE_TRUNK_ROWS, bf);
}

void DrawBigCrown(HDC hdc, int sx, int sy, int tile_seed) {
    int r = tile_seed / MAP_SIZE, c = tile_seed % MAP_SIZE, broad = IsDeciduousTree(tile_seed);
    sx += TreeSwayPx(tile_seed); sy -= TreeTallPx(tile_seed); // stacked on the canopy below, swaying with it
    fx depth = FxI(c + r) - (player_x + player_y), across = FxI(c - r) - (player_x - player_y);
    int lacy = depth > FX(0.3) && depth < FxI(5) && across > -FX(2.5) && across < FX(2.5); // hero just behind: see-through leaves
    HPEN ink = InkPen(RGB(24, 48, 28)); HGDIOBJ op = SelectObject(hdc, ink); // outlined like the cacti
    if (!broad) { SelectObject(hdc, op); DeleteObject(ink); return; } // a pine giant is one larger sprite, drawn with the tree
    HBRUSH bark = CreateSolidBrush(RGB(115, 82, 60)); HGDIOBJ ob = SelectObject(hdc, bark);
    if (current_season == SEASON_WINTER) { // a giant's high bare crown: the tapering trunk (drawn with the tree) forks into thinning branches
        static const signed char limb[5][6] = { // start, elbow, tip: thick to the elbow, then a thin twig
            { 0, -22, -8, -29, -14, -35 }, { 0, -28, 7, -35, 13, -41 }, { 0, -37, -3, -44, -6, -51 }, { 0, -35, 4, -42, 7, -49 }, { 0, -40, 0, -46, 1, -54 } };
        HPEN br = CreatePen(PS_SOLID, 2, RGB(110, 80, 60)), tw = CreatePen(PS_SOLID, 1, RGB(110, 80, 60)); HGDIOBJ opn = SelectObject(hdc, br);
        for (int k = 0; k < 5; k++) {
            const signed char *L = limb[k];
            SelectObject(hdc, br); MoveToEx(hdc, sx + L[0], sy + L[1], NULL); LineTo(hdc, sx + L[2], sy + L[3]);
            SelectObject(hdc, tw); LineTo(hdc, sx + L[4], sy + L[5]);
            MoveToEx(hdc, sx + L[2], sy + L[3], NULL); LineTo(hdc, sx + L[2] + (L[2] < 0 ? 3 : -3), sy + L[3] - 6); // a forked twig
        }
        SelectObject(hdc, br); DeleteObject(tw);
        if (snow_cover > FX(0.25)) {
            HPEN sp = CreatePen(PS_SOLID, 2, RGB(240, 244, 250)); SelectObject(hdc, sp);
            MoveToEx(hdc, sx - 10, sy - 32, NULL); LineTo(hdc, sx - 5, sy - 28);
            MoveToEx(hdc, sx + 5, sy - 34, NULL); LineTo(hdc, sx + 10, sy - 38);
            SelectObject(hdc, br); DeleteObject(sp);
        }
        SelectObject(hdc, opn); DeleteObject(br);
    } else {
        COLORREF leaf = current_season == SEASON_FALL ? RGB(190, 105, 40) : RGB(55, 120, 45);
        COLORREF dark = RGB(GetRValue(leaf) * 3 / 4, GetGValue(leaf) * 3 / 4, GetBValue(leaf) * 3 / 4);
        POINT trunk[] = { {sx - 2, sy - 34}, {sx + 2, sy - 34}, {sx + 3, sy - 18}, {sx - 3, sy - 18} };
        Polygon(hdc, trunk, 4);
        if (lacy) {
            HRGN a = CreateEllipticRgn(sx - 26, sy - 44, sx + 2, sy - 20), b = CreateEllipticRgn(sx - 2, sy - 46, sx + 26, sy - 22), t = CreateEllipticRgn(sx - 16, sy - 58, sx + 16, sy - 32);
            CombineRgn(a, a, b, RGN_OR); AlphaRegion(hdc, a, dark, 120); AlphaRegion(hdc, t, leaf, 140);
            DeleteObject(a); DeleteObject(b); DeleteObject(t);
        } else {
            HBRUSH lb = CreateSolidBrush(leaf), db = CreateSolidBrush(dark);
            SelectObject(hdc, db);
            Ellipse(hdc, sx - 26, sy - 44, sx + 2, sy - 20); Ellipse(hdc, sx - 2, sy - 46, sx + 26, sy - 22);
            SelectObject(hdc, lb);
            Ellipse(hdc, sx - 16, sy - 58, sx + 16, sy - 32);
            SelectObject(hdc, bark); DeleteObject(lb); DeleteObject(db);
        }
    }
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(bark); DeleteObject(ink);
}

void DrawLowPolyTree(HDC hdc, int sx, int sy, int tile_seed) {
    static int sway_lut[32], sway_initialized = 0;
    if (!sway_initialized) {
        for (int i = 0; i < 32; i++) sway_lut[i] = FxTrunc(FxSinTurn((uint32_t)i << 27) * 2);
        sway_initialized = 1;
    }
    int wind_strength = abs(wind_dir);
    int sway_phase = (FxMulI(world_tick, FxI(2)) + tile_seed) & 31;
    HPEN ink = InkPen(RGB(24, 48, 28)); HGDIOBJ old_ink = SelectObject(hdc, ink); // outlined like the cacti
    int root_x = sx; // the trunk stays rooted; only the canopy sways
    sx += TreeSwayPx(tile_seed);
    int lean = (sx - root_x) / 2;
    int tall = TreeTallPx(tile_seed); // forest giants: a long bare trunk lifts the crown high
    int kind = TreeKind(tile_seed), tw = kind == TREE_SAPLING ? 3 : 4, top = kind == TREE_SAPLING ? sy + 19 : sy + 10 - tall; // a sapling stands on a short stump
    HBRUSH b; HGDIOBJ old = NULL;
    if (kind == TREE_BARE) { // one tapering piece from a flared root up into the branches
        int up = sy - tall - (IsBigTree(tile_seed) ? 40 : 12); // giants carry on up into their high crown
        POINT trunk[] = {{root_x - tw - 2, sy + 24}, {root_x - tw, sy + 20}, {root_x - 2 + lean, top}, {sx - 1, up}, {sx + 1, up}, {root_x + 2 + lean, top}, {root_x + tw, sy + 20}, {root_x + tw + 2, sy + 24}};
        b = CreateSolidBrush(RGB(115, 82, 60)); old = SelectObject(hdc, b); Polygon(hdc, trunk, 8); SelectObject(hdc, old); DeleteObject(b);
    } else if (kind == TREE_SAPLING) {
        DrawStumpBlock(hdc, root_x, sy + 24, tw, 5);
    } else if (kind != TREE_PINE) { // a pine draws its own stump
        POINT trunk[] = {{root_x - tw + lean, top}, {root_x + tw + lean, top}, {root_x + tw, sy + 24}, {root_x - tw, sy + 24}};
        b = CreateSolidBrush(RGB(130, 95, 70)); old = SelectObject(hdc, b); Polygon(hdc, trunk, 4); SelectObject(hdc, old); DeleteObject(b);
    }
    sy -= tall;

    int deciduous = IsDeciduousTree(tile_seed);
    int willow = kind == TREE_WILLOW;
    if (willow) { // a light green crown with a curtain of long strands hanging almost to the ground, swinging with the wind
        int leafy = current_season != SEASON_WINTER;
        HGDIOBJ prev_pen = SelectObject(hdc, GetStockObject(NULL_PEN));
        HBRUSH wb = CreateSolidBrush(leafy ? RGB(100, 150, 72) : RGB(130, 118, 86)), lb = CreateSolidBrush(leafy ? RGB(160, 206, 112) : RGB(172, 160, 122));
        HGDIOBJ prev = SelectObject(hdc, wb);
        Ellipse(hdc, sx - 15, sy - 14, sx + 15, sy + 16); // the shaded mass inside the curtain
        SelectObject(hdc, lb); Ellipse(hdc, sx - 10, sy - 20, sx + 8, sy - 8); // sunlit crown
        SelectObject(hdc, prev); SelectObject(hdc, prev_pen); DeleteObject(wb); DeleteObject(lb);
        HPEN p1 = CreatePen(PS_SOLID, 2, leafy ? RGB(142, 194, 98) : RGB(142, 128, 92)), p2 = CreatePen(PS_SOLID, 1, leafy ? RGB(104, 156, 74) : RGB(118, 104, 78));
        prev_pen = SelectObject(hdc, p1);
        int blow = wind_dir * 2;
        for (int i = 0; i < 13; i++) { // strands arch out from the crown and fall like a fountain, longest at the sides
            int x0 = sx - 18 + i * 3, y0 = sy - 12 + abs(i - 6), len = 20 + (tile_seed + i * 7) % 8 + abs(i - 6) / 2;
            int swing = blow + sway_lut[(sway_phase + i * 3) & 31] * (2 + abs(wind_dir)) / 2;
            SelectObject(hdc, i & 1 ? p2 : p1);
            MoveToEx(hdc, sx + (x0 - sx) / 4, sy - 17, NULL); LineTo(hdc, x0, y0);
            LineTo(hdc, x0 + swing / 4, y0 + len / 3); LineTo(hdc, x0 + swing * 2 / 3, y0 + len * 2 / 3); LineTo(hdc, x0 + swing, y0 + len);
        }
        SelectObject(hdc, prev_pen); DeleteObject(p1); DeleteObject(p2);
    } else if (deciduous || kind == TREE_BARE) { // wasteland snags of either kind carry bare branches
        DrawDeciduousCanopy(hdc, sx, sy, tile_seed);
    } else if (kind == TREE_PINE) {
        DrawPineSprite(hdc, root_x, sx, sy + 24, tile_seed);
    } else { // a sapling: a plain green pyramid, lit and shaded faces, on its stump
        {
            fx grow_scale = SaplingGrowth(tile_seed);
            int ax = sx, ay = sy + 20; // sits on its short stem, so growth stretches upward, not down through the soil
            POINT raw_left[] = {{sx, sy - 10}, {sx - 18, sy + 14}, {sx, sy + 20}};
            POINT raw_right[] = {{sx, sy - 10}, {sx, sy + 20}, {sx + 18, sy + 14}};
            POINT left_facet[3], right_facet[3];
            for (int i = 0; i < 3; i++) {
                left_facet[i].x = ax + (LONG)FxTrunc((raw_left[i].x - ax) * grow_scale);
                left_facet[i].y = ay + (LONG)FxTrunc((raw_left[i].y - ay) * grow_scale);
                right_facet[i].x = ax + (LONG)FxTrunc((raw_right[i].x - ax) * grow_scale);
                right_facet[i].y = ay + (LONG)FxTrunc((raw_right[i].y - ay) * grow_scale);
            }
            HBRUSH f1 = CreateSolidBrush(RGB(58, 104, 44)); HGDIOBJ prev1 = SelectObject(hdc, f1);
            Polygon(hdc, left_facet, 3); SelectObject(hdc, prev1); DeleteObject(f1);
            HBRUSH f2 = CreateSolidBrush(RGB(112, 160, 62)); HGDIOBJ prev2 = SelectObject(hdc, f2);
            Polygon(hdc, right_facet, 3); SelectObject(hdc, prev2); DeleteObject(f2);
        }
    }
    if (TreeHasApples(tile_seed) && deciduous && !willow && kind != TREE_BARE) { // apples hang inside the leaf blobs
        static const int ax[3] = { -11, 7, 2 }, ay[3] = { -3, 1, -15 };
        HBRUSH apple = CreateSolidBrush(RGB(210, 45, 35)); HGDIOBJ old_apple = SelectObject(hdc, apple), op_apple = SelectObject(hdc, GetStockObject(NULL_PEN));
        for (int k = 0; k < 3; k++) {
            Ellipse(hdc, sx + ax[k] - 3, sy + ay[k] - 3, sx + ax[k] + 3, sy + ay[k] + 3);
            SetPixel(hdc, sx + ax[k] - 1, sy + ay[k] - 1, RGB(255, 170, 150));
        }
        SelectObject(hdc, op_apple); SelectObject(hdc, old_apple); DeleteObject(apple);
    }
    if (old) SelectObject(hdc, old);
    SelectObject(hdc, old_ink); DeleteObject(ink);
}

static void DrawRockCone(HDC hdc, int bx, int by, int w, int h);
// Rock tiles: a big faceted boulder, sometimes with a smaller one leaning on it.
void DrawBoulderTile(HDC hdc, int sx, int sy, int seed) {
    int w = 24 + seed % 7, h = 26 + (seed / 7) % 10;
    DrawRockCone(hdc, sx, sy + 18, w, h);
    if (seed % 3 == 0) DrawRockCone(hdc, sx + 14, sy + 24, w / 2, h / 2);
}

// A faceted low-poly boulder: a sunlit top, a mid-grey left face and a dark right face.
static void DrawRockCone(HDC hdc, int bx, int by, int w, int h) {
    int base_h = w / 2 > 2 ? w / 2 : 2;
    POINT top = { bx - w / 5, by - h }, ridge = { bx + w / 3, by - h * 3 / 4 }, l = { bx - w, by - h / 5 }, r = { bx + w, by - h / 4 }, f = { bx + w / 6, by + base_h }, mid = { bx - w / 3, by - h / 2 };
    HBRUSH lit = CreateSolidBrush(RGB(152, 156, 166)), side = CreateSolidBrush(RGB(112, 116, 128)), dark = CreateSolidBrush(RGB(76, 79, 90));
    HGDIOBJ old = SelectObject(hdc, side), op = SelectObject(hdc, GetStockObject(NULL_PEN));
    POINT lf[] = { mid, l, f }; Polygon(hdc, lf, 3);
    SelectObject(hdc, dark); POINT rf[] = { mid, ridge, r, f }; Polygon(hdc, rf, 4);
    SelectObject(hdc, lit); POINT tf[] = { l, top, ridge, mid }; Polygon(hdc, tf, 4);
    SelectObject(hdc, op); SelectObject(hdc, old); DeleteObject(lit); DeleteObject(side); DeleteObject(dark);
}

// Cave formations: clusters of tall, tapering stalagmite cones.
void DrawSubterraneanGeology(HDC hdc, int sx, int sy, int tile_seed) {
    int h = 28 + (tile_seed % 22), w = 8 + (tile_seed % 5);
    if (tile_seed % 4 == 0) DrawRockCone(hdc, sx - 12, sy + 2, w / 2 + 2, h / 2);
    DrawRockCone(hdc, sx, sy + 6, w, h);
    if (tile_seed % 3 != 0) DrawRockCone(hdc, sx + 11, sy + 11, w / 2 + 2, h * 11 / 20);
}

// Grass tufts grow in almost every biome, palette-swapped to fit: white and pale
// yellow in the frost, straw on sand, olive in swamps. A couple of very thin dark
// blades give each tuft some depth.
int GrassTuftHere(int c, int r) {
    if (in_cave || current_biome == BIOME_CAVE || current_biome == BIOME_CASTLE || inside_home >= 0) return 0;
    unsigned h = (unsigned)RainHash((r * MAP_SIZE + c) * 29 + 3);
    // Tufts gather in clumps: dense where a slow noise field is high, sparse elsewhere.
    int clump = ValueNoise2(FxI(c) / 5, FxI(r) / 5, 0x7F4Au + (uint32_t)current_screen_index) > FX(0.25);
    unsigned every = current_biome == BIOME_DESERT || current_biome == BIOME_BEACH ? (clump ? 6u : 24u) : (clump ? 2u : 9u);
    if (h % every) return 0;
    return !FootpathAt(c, r) && !HighwayAt(c, r) && !TileBlocksPlayer(FxI(c) + FX(0.5), FxI(r) + FX(0.5)); // never on a house, cabin or rock
}
void DrawGrassTuft(HDC hdc, int sx, int sy, int seed) {
    COLORREF a = RGB(150, 210, 90), b = RGB(120, 185, 75);
    if (snow_cover > FX(0.5) || current_biome == BIOME_TUNDRA) { a = RGB(234, 238, 230); b = RGB(214, 204, 140); }
    else if (current_biome == BIOME_DESERT || current_biome == BIOME_BEACH || current_biome == BIOME_OASIS) { a = RGB(212, 184, 100); b = RGB(184, 152, 72); }
    else if (current_season == SEASON_FALL) { a = RGB(186, 176, 84); b = RGB(150, 160, 70); }
    else if (current_biome == BIOME_SWAMP) { a = RGB(118, 156, 72); b = RGB(96, 132, 60); }
    else if (current_biome == BIOME_MOUNTAIN) { a = RGB(136, 176, 92); b = RGB(112, 150, 80); }
    int lean = FxTrunc(FxMul(FxSinTurn(FxTurn64((((int64_t)FxBits(world_tick) * FX(1.5)) >> 16) + sx * FX(0.1))), FX(1.5)));
    int hx, hy; GetIsoCoords(player_x, player_y, &hx, &hy);
    if (abs(sx - hx) < 22 && abs(sy - hy) < 16) lean += sx >= hx ? 4 : -4; // pushed aside as the hero walks through
    static const int base_dx[5] = { -3, -1, 0, 2, 3 }, tip_dx[5] = { -5, -2, 0, 2, 5 }, height[5] = { 6, 9, 10, 8, 6 };
    int tall = seed % 3; // a little variety in height
    static HPEN pa, pb, ink; static COLORREF had_a = 1, had_b = 1; static int had_look = -1; // made once per colour set, not per tuft
    if (a != had_a || b != had_b || look_natural != had_look) {
        if (pa) { DeleteObject(pa); DeleteObject(pb); DeleteObject(ink); }
        pa = CreatePen(PS_SOLID, 1, a); pb = CreatePen(PS_SOLID, 1, b); ink = CreatePen(PS_SOLID, 1, RGB(22, 24, 18));
        had_a = a; had_b = b; had_look = look_natural;
    }
    HGDIOBJ old = SelectObject(hdc, pa);
    static const unsigned char blades[4] = { 0x0A, 0x0E, 0x1B, 0x1F }; // 2, 3, 4 or 5 blades
    unsigned mask = blades[(unsigned)seed % 4u];
    for (int k = 0; k < 5; k++) { if (!(mask >> k & 1)) continue; SelectObject(hdc, k & 1 ? pb : pa); MoveToEx(hdc, sx + base_dx[k], sy + 9, NULL); LineTo(hdc, sx + tip_dx[k] + lean, sy + 9 - height[k] - tall); }
    SelectObject(hdc, ink);
    MoveToEx(hdc, sx - 2, sy + 9, NULL); LineTo(hdc, sx - 3 + lean, sy + 3 - tall);
    if (mask & 0x04) { MoveToEx(hdc, sx + 1, sy + 9, NULL); LineTo(hdc, sx + 3 + lean, sy + 4 - tall); }
    SelectObject(hdc, old);
}

static int PlainGroundAt(int c, int r) { // open ground: no path, road, wall, rock or tree
    if (in_cave || current_biome == BIOME_CAVE || current_biome == BIOME_CASTLE || inside_home >= 0) return 0;
    return !FootpathAt(c, r) && !HighwayAt(c, r) && !TileBlocksPlayer(FxI(c) + FX(0.5), FxI(r) + FX(0.5));
}
static int LushBiome(void) {
    int b = current_biome;
    return b == BIOME_PRAIRIE || b == BIOME_GRASSLANDS || b == BIOME_FOREST || b == BIOME_SWAMP ||
           b == BIOME_OASIS || b == BIOME_ISLAND || b == BIOME_MOUNTAIN;
}

// Ground foliage from foliage_sprites.c, after the user's ink sheet: fallen leaves,
// wildflowers and grass sprigs scattered between the tufts. One 4bpp shape each and
// four CLUTs per kind (seasons, blooms), so on a Saturn they are VDP1 sprites with a
// colour-bank swap; the PC unpacks them once per look into a small atlas.
static const COLORREF fol_pal[FOL_KINDS][4][5] = { // ink, fill, sunlit fill, flower eye, vein / stem
    { { RGB(34, 48, 26), RGB(86, 120, 54), RGB(122, 156, 74), 0, RGB(58, 84, 40) },     // leaf: green
      { RGB(52, 40, 20), RGB(176, 140, 52), RGB(214, 178, 78), 0, RGB(120, 88, 36) },   // gold
      { RGB(50, 26, 18), RGB(158, 74, 40), RGB(196, 108, 58), 0, RGB(104, 50, 28) },    // rust
      { RGB(42, 32, 22), RGB(118, 92, 62), RGB(150, 122, 84), 0, RGB(84, 64, 42) } },   // dry brown
    { { RGB(62, 36, 44), RGB(196, 100, 118), RGB(226, 146, 156), RGB(232, 200, 86), RGB(70, 104, 50) },  // flower: pink
      { RGB(66, 52, 22), RGB(214, 182, 70), RGB(238, 214, 112), RGB(170, 96, 40), RGB(70, 104, 50) },   // yellow
      { RGB(58, 56, 52), RGB(216, 212, 198), RGB(240, 238, 228), RGB(226, 192, 74), RGB(70, 104, 50) }, // white
      { RGB(48, 36, 62), RGB(146, 112, 184), RGB(180, 150, 214), RGB(232, 206, 96), RGB(70, 104, 50) } }, // lavender
    { { RGB(36, 54, 28), RGB(110, 150, 66), RGB(150, 190, 92), 0, RGB(70, 100, 46) },   // sprig: meadow
      { RGB(30, 44, 26), RGB(90, 126, 58), RGB(122, 156, 74), 0, RGB(60, 88, 42) },     // swamp
      { RGB(48, 46, 24), RGB(150, 148, 70), RGB(186, 176, 90), 0, RGB(110, 108, 52) },  // fall
      { RGB(56, 46, 26), RGB(184, 156, 82), RGB(212, 186, 108), 0, RGB(140, 112, 58) } } // dry
};
static void DrawFoliageSprite(HDC hdc, int x, int foot_y, int k, int variant) {
    static HDC atlas; static uint32_t *apx; static int atlas_look = -1, atlas_w, row_h, col_x[FOLIAGE_SPRITE_N];
    int look = look_natural && pal_world;
    if (!atlas) {
        for (int i = 0; i < FOLIAGE_SPRITE_N; i++) { col_x[i] = atlas_w; atlas_w += foliage_sprites[i].w; if (foliage_sprites[i].h > row_h) row_h = foliage_sprites[i].h; }
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), atlas_w, -4 * row_h, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
        HBITMAP bm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, (void **)&apx, NULL, 0);
        if (!bm || !apx) { if (bm) DeleteObject(bm); return; }
        atlas = CreateCompatibleDC(hdc); SelectObject(atlas, bm);
    }
    if (atlas_look != look) {
        int tone = pal_tone; pal_tone = PT_NATURE;
        for (int i = 0; i < FOLIAGE_SPRITE_N; i++) for (int v = 0; v < 4; v++) {
            const FoliageSprite *sp = &foliage_sprites[i];
            uint32_t lut[16] = { 0 };
            for (int n = 1; n <= 5; n++) {
                COLORREF c = PalColor(fol_pal[sp->kind][v][n - 1]);
                lut[n] = 0xFF000000u | (uint32_t)GetRValue(c) << 16 | (uint32_t)GetGValue(c) << 8 | GetBValue(c);
            }
            for (int y = 0; y < sp->h; y++) for (int x = 0; x < sp->w; x++) {
                int n = y * sp->stride + x;
                apx[(v * row_h + y) * atlas_w + col_x[i] + x] = lut[sp->px[n >> 1] >> (n & 1 ? 0 : 4) & 15];
            }
        }
        pal_tone = tone; atlas_look = look;
    }
    const FoliageSprite *sp = &foliage_sprites[k];
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    AlphaBlend(hdc, x - sp->w / 2, foot_y - sp->h, sp->w, sp->h, atlas, col_x[k], variant * row_h, sp->w, sp->h, bf);
}

// About a third of the open tiles get one small sprite: leaves under and near trees
// (many more in fall), flowers in spring and summer meadows, a grass sprig otherwise.
void DrawGroundFoliage(HDC hdc, int sx, int sy, int c, int r) {
    if (snow_cover > FX(0.5) || !LushBiome()) return;
    unsigned h = (unsigned)RainHash((r * MAP_SIZE + c) * 37 + 11);
    if (h % 3u || !PlainGroundAt(c, r)) return;
    int trees = 0;
    for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
        int rr = r + dr, cc = c + dc;
        trees += rr >= 0 && cc >= 0 && rr < MAP_SIZE && cc < MAP_SIZE && VISUAL_MAP[rr][cc] == 11;
    }
    int fall = current_season == SEASON_FALL, roll = (int)(h >> 13 & 15);
    int meadow = ValueNoise2(FxI(c) / 4, FxI(r) / 4, 0x51F3u + (uint32_t)current_screen_index) > FX(0.2);
    int kind = (trees && roll < (fall ? 13 : 6)) || (fall && current_biome == BIOME_FOREST && roll < 9) ? FOL_LEAF
             : current_season <= SEASON_SUMMER && meadow && roll < 10 ? FOL_FLOWER : FOL_GRASS;
    int first = kind == FOL_LEAF ? FOL_LEAF_FIRST : kind == FOL_FLOWER ? FOL_FLOWER_FIRST : FOL_GRASS_FIRST;
    int count = kind == FOL_LEAF ? FOL_LEAF_N : kind == FOL_FLOWER ? FOL_FLOWER_N : FOL_GRASS_N;
    int variant = 0;
    if (kind == FOL_LEAF) variant = fall ? 1 + (int)(h >> 19 & 1) : current_season == SEASON_WINTER || (h >> 19) % 4u == 0 ? 3 : 0;
    if (kind == FOL_FLOWER) variant = (int)((unsigned)RainHash((r / 3) * 97 + c / 3 + current_screen_index * 13) % 4u); // a patch blooms in one colour
    if (kind == FOL_GRASS) variant = current_biome == BIOME_SWAMP ? 1 : fall ? 2 : 0;
    int dy = (int)(h >> 4 & 7) - 3, span = 14 - 2 * abs(dy);
    int x = sx + (int)((h >> 7) % (unsigned)(2 * span + 1)) - span, y = sy + 18 + dy;
    DrawFoliageSprite(hdc, x, y, first + (int)((h >> 21) % (unsigned)count), variant);
    if (kind == FOL_FLOWER && (h >> 26 & 1)) DrawFoliageSprite(hdc, x + 6, y + 3, first + (int)((h >> 27) % (unsigned)count), variant);
}

// Patches of tall grass the hero can stand in, on prairie, grassland, swamp and forest ground.
int TallGrassHere(int c, int r) {
    int b = current_biome;
    if (snow_cover > FX(0.5) || !(b == BIOME_PRAIRIE || b == BIOME_GRASSLANDS || b == BIOME_SWAMP || b == BIOME_FOREST)) return 0;
    if (ValueNoise2(FxI(c) / 3, FxI(r) / 3, 0x2B7Du + (uint32_t)current_screen_index) < TALL_GRASS_PATCH) return 0;
    if ((unsigned)RainHash((r * MAP_SIZE + c) * 41 + 7) % 4u == 0) return 0; // ragged patch edges
    return PlainGroundAt(c, r);
}
// 11-14 blades, each a thin outlined triangle (one VDP1 polygon), that sway with the wind,
// bend away from the hero and part round him as he walks through. part: 0 every blade,
// 1 the blades behind the hero's feet, 2 those in front (drawn after him, so he stands in it).
void DrawTallGrass(HDC hdc, int sx, int sy, int seed, int part) {
    COLORREF lo = RGB(112, 160, 66), hi = RGB(150, 206, 90); // the short tufts' greens
    if (current_season == SEASON_FALL) { lo = RGB(146, 136, 64); hi = RGB(186, 172, 90); }
    else if (current_biome == BIOME_SWAMP) { lo = RGB(78, 112, 52); hi = RGB(112, 146, 70); }
    else if (current_season == SEASON_WINTER) { lo = RGB(150, 136, 92); hi = RGB(178, 164, 116); }
    static HBRUSH blo, bhi; static HPEN ink, plo, phi; static COLORREF had_lo = 1, had_hi = 1; static int had_look = -1;
    if (lo != had_lo || hi != had_hi || look_natural != had_look) {
        if (blo) { DeleteObject(blo); DeleteObject(bhi); DeleteObject(ink); DeleteObject(plo); DeleteObject(phi); }
        blo = CreateSolidBrush(lo); bhi = CreateSolidBrush(hi); ink = CreatePen(PS_SOLID, 1, RGB(GetRValue(lo) / 2, GetGValue(lo) / 2, GetBValue(lo) / 2)); // a faint darker edge, not black
        plo = CreatePen(PS_SOLID, 1, lo); phi = CreatePen(PS_SOLID, 1, hi);
        had_lo = lo; had_hi = hi; had_look = look_natural;
    }
    int wind = FxTrunc(FxMul(FxSinTurn(FxTurn64((((int64_t)FxBits(world_tick) * FX(1.2)) >> 16) + sx * FX(0.08))), FX(2)));
    int hx, hy; GetIsoCoords(player_x, player_y, &hx, &hy);
    hy += 18; // the hero's feet sit below his map point (DrawHeroAssetEx)
    HGDIOBJ op = SelectObject(hdc, ink), ob = SelectObject(hdc, blo);
    int n = 11 + (int)((unsigned)RainHash(seed * 13 + 5) % 4u);
    for (int k = 0; k < n; k++) {
        unsigned q = (unsigned)RainHash(seed * 31 + k * 7 + 1);
        int dy = (int)(q >> 5 & 15) - 7, span = 16 - 2 * abs(dy);
        int bx = sx + (int)(q % (unsigned)(2 * span + 1)) - span, by = sy + 16 + dy;
        if ((part == 1 && by > hy) || (part == 2 && by <= hy)) continue;
        int ht = 8 + (int)(q >> 9 & 7), tip = wind + (int)(q >> 12 & 7) - 3, dx = bx - hx;
        if (abs(dx) < 13 && abs(by - hy) < 9) { // parted: pushed out sideways and pressed lower
            int push = 13 - abs(dx);
            tip += dx >= 0 ? push / 2 : -push / 2;
            ht -= push / 3 + (9 - abs(by - hy)) / 3;
            if (ht < 4) ht = 4;
        }
        POINT bl[] = { { bx - 1, by }, { bx + tip / 2, by - ht }, { bx + 1, by } }; // slender: 2 px at the root
        SelectObject(hdc, k & 1 ? blo : bhi); SelectObject(hdc, k % 4 == 1 ? ink : k & 1 ? plo : phi); // thin blades: only 1 in 4 keeps a dark edge
        Polygon(hdc, bl, 3);
    }
    SelectObject(hdc, ob); SelectObject(hdc, op);
}

void DrawGroundSceneryDecals(HDC hdc, int sx, int sy, int type, int seed) {
    if (type == 2) { // a little clump of 2-3 wildflowers on stems, as in meadows of the reference video
        static const COLORREF bloom[4] = { RGB(236, 104, 128), RGB(236, 214, 82), RGB(240, 236, 224), RGB(168, 128, 214) };
        static const signed char at[3][2] = { { -4, 1 }, { 3, -1 }, { 0, 4 } };
        HBRUSH petal = CreateSolidBrush(bloom[(unsigned)seed % 4u]), eye = CreateSolidBrush(RGB(250, 206, 70));
        HPEN stem = CreatePen(PS_SOLID, 1, RGB(70, 118, 52)); HGDIOBJ op = SelectObject(hdc, stem);
        int n = 2 + (int)((unsigned)RainHash(seed * 5 + 1) % 2u);
        for (int k = 0; k < n; k++) {
            int fx0 = sx + at[k][0], fy0 = sy + at[k][1];
            MoveToEx(hdc, fx0, fy0 + 7, NULL); LineTo(hdc, fx0, fy0 + 2);
            RECT h = { fx0 - 2, fy0, fx0 + 3, fy0 + 3 }, v = { fx0 - 1, fy0 - 1, fx0 + 2, fy0 + 4 }, c = { fx0, fy0 + 1, fx0 + 1, fy0 + 2 };
            FillRect(hdc, &h, petal); FillRect(hdc, &v, petal); FillRect(hdc, &c, eye);
        }
        SelectObject(hdc, op); DeleteObject(stem); DeleteObject(petal); DeleteObject(eye);
    } else if (type == 3) { 
        HBRUSH stone = CreateSolidBrush(RGB(100, 105, 115)); HGDIOBJ old = SelectObject(hdc, stone);
        POINT poly[] = {{sx - 6, sy + 2}, {sx + 8, sy}, {sx + 4, sy + 8}, {sx - 4, sy + 6}};
        Polygon(hdc, poly, 4); SelectObject(hdc, old); DeleteObject(stone);
        HBRUSH facet = CreateSolidBrush(RGB(145, 150, 160)); HGDIOBJ of = SelectObject(hdc, facet); // sunlit top facet
        POINT lit[] = {{sx - 6, sy + 2}, {sx + 8, sy}, {sx + 1, sy + 4}}; Polygon(hdc, lit, 3); SelectObject(hdc, of); DeleteObject(facet);
        unsigned int v = (unsigned int)RainHash(seed * 13 + 5) % 3u;
        if (v == 0) { // mossy stone
            HBRUSH moss = CreateSolidBrush(RGB(85, 125, 60)); HGDIOBJ om = SelectObject(hdc, moss);
            POINT m[] = {{sx - 5, sy + 2}, {sx + 3, sy + 1}, {sx, sy + 4}, {sx - 3, sy + 4}};
            Polygon(hdc, m, 4); SelectObject(hdc, om); DeleteObject(moss);
        } else if (v == 1) { // cracked stone
            HPEN crack = CreatePen(PS_SOLID, 1, RGB(50, 52, 60)); HGDIOBJ oc = SelectObject(hdc, crack);
            MoveToEx(hdc, sx + 2, sy + 1, NULL); LineTo(hdc, sx, sy + 4); LineTo(hdc, sx + 3, sy + 7);
            SelectObject(hdc, oc); DeleteObject(crack);
        }
    } else if (type == 4) { // sand: dark specks and wind lines over the dunes
        unsigned int h = (unsigned int)RainHash(seed * 7 + 3);
        for (int k = 0; k < 3; k++)
            SetPixel(hdc, sx - 12 + (int)((h >> (k * 4)) % 24u), sy + 2 + (int)((h >> (k * 3 + 8)) % 12u), RGB(95, 80, 40));
        if (h % 3 == 0) {
            HPEN p = CreatePen(PS_SOLID, 1, RGB(170, 140, 60)); HGDIOBJ op = SelectObject(hdc, p);
            MoveToEx(hdc, sx - 10, sy + 6, NULL); LineTo(hdc, sx - 2, sy + 4); LineTo(hdc, sx + 9, sy + 7);
            SelectObject(hdc, op); DeleteObject(p);
        }
    } else if (type == 5) { // tundra: faint wind ripples lying flat in the snow
        unsigned int h = (unsigned int)RainHash(seed * 13 + 5);
        if (h % 4u == 0) {
            HPEN p = CreatePen(PS_SOLID, 1, RGB(218, 226, 240)); HGDIOBJ op = SelectObject(hdc, p);
            int ox = (int)((h >> 3) % 9u) - 4;
            MoveToEx(hdc, sx - 11 + ox, sy + 6, NULL); LineTo(hdc, sx - 3 + ox, sy + 4); LineTo(hdc, sx + 5 + ox, sy + 7); LineTo(hdc, sx + 11 + ox, sy + 5);
            MoveToEx(hdc, sx - 5 + ox, sy + 10, NULL); LineTo(hdc, sx + 2 + ox, sy + 9); LineTo(hdc, sx + 7 + ox, sy + 11);
            SelectObject(hdc, op); DeleteObject(p);
        }
    } else if (type == 6) { // Grasslands tall grass tuft: single blades that lean a little in the wind
        if ((unsigned int)RainHash(seed * 17 + 9) % 5u == 0) { // wild weeds: broad leaves and a seed head
            HBRUSH leaf = CreateSolidBrush(RGB(90, 135, 50)); HGDIOBJ ol = SelectObject(hdc, leaf);
            POINT l1[] = {{sx, sy + 9}, {sx - 7, sy + 3}, {sx - 2, sy + 6}}, l2[] = {{sx, sy + 9}, {sx + 7, sy + 2}, {sx + 2, sy + 6}};
            POINT l3[] = {{sx, sy + 9}, {sx - 1, sy - 2}, {sx + 2, sy + 5}};
            Polygon(hdc, l1, 3); Polygon(hdc, l2, 3); Polygon(hdc, l3, 3);
            SelectObject(hdc, ol); DeleteObject(leaf);
            SetPixel(hdc, sx - 1, sy - 3, RGB(205, 190, 120)); SetPixel(hdc, sx, sy - 4, RGB(205, 190, 120));
            return;
        }
        DrawGrassTuft(hdc, sx, sy, seed);
    } else if (type == 7) { // Desert/Oasis saguaro cactus
        if (IsPeyoteSeed(seed)) { // small round peyote button; split in two after two arrows
            HBRUSH g = CreateSolidBrush(RGB(110, 150, 120)); HGDIOBJ og = SelectObject(hdc, g);
            if (PeyoteBroken(seed)) { Ellipse(hdc, sx - 9, sy + 3, sx - 1, sy + 9); Ellipse(hdc, sx + 1, sy + 3, sx + 9, sy + 9); }
            else Ellipse(hdc, sx - 7, sy + 1, sx + 7, sy + 9);
            SelectObject(hdc, og); DeleteObject(g);
            if (!PeyoteBroken(seed)) { HBRUSH f = CreateSolidBrush(RGB(245, 120, 190)); RECT fr = { sx - 2, sy - 1, sx + 2, sy + 3 }; FillRect(hdc, &fr, f); DeleteObject(f); }
            return;
        }
        HBRUSH cactus = CreateSolidBrush(RGB(60, 140, 90)); HGDIOBJ old = SelectObject(hdc, cactus);
        HPEN edge = InkPen(RGB(35, 95, 60)); HGDIOBJ old_p = SelectObject(hdc, edge);
        RoundRect(hdc, sx - 4, sy - 26, sx + 4, sy + 9, 8, 8);
        RoundRect(hdc, sx - 12, sy - 6, sx - 3, sy - 1, 4, 4); RoundRect(hdc, sx - 12, sy - 18, sx - 7, sy - 3, 5, 5);
        RoundRect(hdc, sx + 3, sy - 11, sx + 11, sy - 6, 4, 4); RoundRect(hdc, sx + 7, sy - 22, sx + 12, sy - 8, 5, 5);
        SelectObject(hdc, old_p); DeleteObject(edge); SelectObject(hdc, old); DeleteObject(cactus);
    } else if (type == 8) { // Swamp/Forest reed
        HBRUSH reed = CreateSolidBrush(RGB(120, 130, 60)); HGDIOBJ old = SelectObject(hdc, reed);
        POINT poly[] = {{sx - 1, sy - 8}, {sx + 1, sy - 8}, {sx + 2, sy + 9}, {sx - 2, sy + 9}};
        Polygon(hdc, poly, 4); SelectObject(hdc, old); DeleteObject(reed);
    }
}

void DrawEnvironmentalCritters(HDC hdc) {
    for (int i = 0; i < MAX_CRITTERS; i++) {
        if (!critters[i].active) continue;
        if (current_biome == BIOME_CAVE && critters[i].type != 3) continue;
        if (critters[i].hidden) {
            if (CritterAsleep(&critters[i])) continue; // sleeping animals stay out of sight
            int tree_x, tree_y; GetIsoCoords(critters[i].x, critters[i].y, &tree_x, &tree_y);
            if (world_frame % 30 == 0) {
                HBRUSH eye = CreateSolidBrush(RGB(245, 235, 190));
                RECT el = { tree_x - 3, tree_y - 4, tree_x - 1, tree_y - 2 }, er = { tree_x + 1, tree_y - 4, tree_x + 3, tree_y - 2 };
                FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
            }
            continue;
        }
        int sx, sy; GetIsoCoords(critters[i].x, critters[i].y, &sx, &sy);
        int jump_bob = (critters[i].state == 1) ? FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * (6 + 2 * (i % 3)) + i * FX(1.9))) * 4) : 0; // three hop timings
        if (critters[i].type == 0) { // bluebird: hops on the ground, flaps when flying
            int t = critters[i].timer, flying = critters[i].state == 2;
            int lift = flying ? 22 : (t <= 8 ? FxTrunc(FxSin(t * FX_PI / 8) * 6) : 0);
            int by = sy - 4 - lift;
            int dir = flying ? ((critters[i].base_x - critters[i].x) - (critters[i].base_y - critters[i].y) >= FxI(0) ? 1 : -1) : ((i & 1) ? 1 : -1);
            HGDIOBJ old_p = SelectObject(hdc, GetStockObject(NULL_PEN));
            HBRUSH shadow = CreateSolidBrush(RGB(35, 35, 35)), body = CreateSolidBrush(RGB(55, 115, 215));
            HBRUSH belly = CreateSolidBrush(RGB(235, 140, 70)), beak = CreateSolidBrush(RGB(245, 200, 60));
            HGDIOBJ old = SelectObject(hdc, shadow);
            Ellipse(hdc, sx - 4, sy - 1, sx + 5, sy + 2);
            SelectObject(hdc, body);
            Ellipse(hdc, sx - 5, by - 4, sx + 5, by + 3);
            Ellipse(hdc, sx + dir * 3 - 3, by - 8, sx + dir * 3 + 4, by - 2);
            POINT tail[3] = { { sx - dir * 4, by - 1 }, { sx - dir * 9, by - 4 }, { sx - dir * 9, by + 1 } };
            Polygon(hdc, tail, 3);
            SelectObject(hdc, belly);
            Ellipse(hdc, sx - 2 + dir, by - 1, sx + 3 + dir, by + 3);
            SelectObject(hdc, beak);
            POINT bk[3] = { { sx + dir * 6, by - 6 }, { sx + dir * 9, by - 5 }, { sx + dir * 6, by - 4 } };
            Polygon(hdc, bk, 3);
            SelectObject(hdc, old); SelectObject(hdc, old_p);
            DeleteObject(shadow); DeleteObject(body); DeleteObject(belly); DeleteObject(beak);
            SetPixel(hdc, sx + dir * 4, by - 6, RGB(10, 10, 10));
            HPEN lp = CreatePen(PS_SOLID, flying ? 2 : 1, flying ? RGB(40, 90, 190) : RGB(90, 70, 50));
            old_p = SelectObject(hdc, lp);
            if (flying) {
                int flap = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 12 + FxI(i))) * 6);
                MoveToEx(hdc, sx - 9, by - 2 - flap, NULL); LineTo(hdc, sx, by - 2); LineTo(hdc, sx + 9, by - 2 - flap);
            } else {
                MoveToEx(hdc, sx - 1, by + 3, NULL); LineTo(hdc, sx - 1, by + 6);
                MoveToEx(hdc, sx + 2, by + 3, NULL); LineTo(hdc, sx + 2, by + 6);
            }
            SelectObject(hdc, old_p); DeleteObject(lp);
        } else if (critters[i].type == 2) { // owl: perched up in a canopy, wings out while flying between trees
            if (current_biome != BIOME_CAVE) sy -= 38;
            if (critters[i].state) {
                int flap = (world_frame / 6) % 2 ? -6 : 3;
                HPEN wing = CreatePen(PS_SOLID, 3, RGB(110, 85, 55)); HGDIOBJ ow = SelectObject(hdc, wing);
                MoveToEx(hdc, sx - 4, sy - 5, NULL); LineTo(hdc, sx - 15, sy - 5 + flap);
                MoveToEx(hdc, sx + 4, sy - 5, NULL); LineTo(hdc, sx + 15, sy - 5 + flap);
                SelectObject(hdc, ow); DeleteObject(wing);
            }
            HBRUSH owl_b = CreateSolidBrush(RGB(120, 90, 60)); HGDIOBJ old = SelectObject(hdc, owl_b);
            HPEN owl_p = CreatePen(PS_SOLID, 1, RGB(80, 60, 40)); HGDIOBJ old_p = SelectObject(hdc, owl_p);
            Ellipse(hdc, sx - 5, sy - 10, sx + 5, sy + 3);
            SelectObject(hdc, old); SelectObject(hdc, old_p); DeleteObject(owl_b); DeleteObject(owl_p);
            HBRUSH eye = CreateSolidBrush(RGB(250, 210, 60));
            RECT el = { sx - 4, sy - 7, sx - 1, sy - 4 }, er = { sx + 1, sy - 7, sx + 4, sy - 4 };
            FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
        } else if (critters[i].type == 4) { // tiny desert scorpion: body, pincers and a curled tail
            HBRUSH sc = CreateSolidBrush(RGB(70, 45, 25)); HGDIOBJ os = SelectObject(hdc, sc);
            HPEN sp = CreatePen(PS_SOLID, 1, RGB(50, 30, 15)); HGDIOBJ osp = SelectObject(hdc, sp);
            int step = (world_frame / 5) % 2;
            Ellipse(hdc, sx - 4, sy - 2, sx + 4, sy + 3);
            MoveToEx(hdc, sx - 3, sy, NULL); LineTo(hdc, sx - 7, sy - 2 + step); MoveToEx(hdc, sx + 3, sy, NULL); LineTo(hdc, sx + 7, sy - 2 + step);
            MoveToEx(hdc, sx, sy + 2, NULL); LineTo(hdc, sx + 1, sy + 6); LineTo(hdc, sx + 4, sy + 4); LineTo(hdc, sx + 4, sy + 1);
            SelectObject(hdc, osp); SelectObject(hdc, os); DeleteObject(sp); DeleteObject(sc);
        } else if (critters[i].type == 3) { // bat
            int flap = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 18 + FxI(i))) * 4), by = sy - 14 + FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 3 + FxI(i))) * 3);
            HBRUSH bat_b = CreateSolidBrush(RGB(45, 35, 50)); HGDIOBJ old = SelectObject(hdc, bat_b);
            HPEN bat_p = CreatePen(PS_SOLID, 1, RGB(30, 22, 34)); HGDIOBJ old_p = SelectObject(hdc, bat_p);
            POINT wing[] = {{sx - 9, by - 2 - flap}, {sx - 5, by + 1}, {sx - 2, by - 1}, {sx, by + 2}, {sx + 2, by - 1}, {sx + 5, by + 1}, {sx + 9, by - 2 - flap}, {sx, by - 3}};
            Polygon(hdc, wing, 8); Ellipse(hdc, sx - 2, by - 4, sx + 3, by + 3);
            SelectObject(hdc, old); SelectObject(hdc, old_p); DeleteObject(bat_b); DeleteObject(bat_p);
            HBRUSH eye = CreateSolidBrush(RGB(230, 60, 60)); RECT e = { sx - 1, by - 2, sx + 2, by - 1 }; FillRect(hdc, &e, eye); DeleteObject(eye);
        } else { // squirrel: round body, head with an eye, little hands, bushy tail
            int y0 = sy - jump_bob;
            HBRUSH sq_b = CreateSolidBrush(RGB(210, 105, 30)); HGDIOBJ old = SelectObject(hdc, sq_b);
            HPEN sq_p = CreatePen(PS_SOLID, 1, RGB(150, 70, 20)); HGDIOBJ old_p = SelectObject(hdc, sq_p);
            POINT tail[] = {{sx - 3, y0}, {sx - 9, y0 - 4}, {sx - 10, y0 - 10}, {sx - 6, y0 - 12}, {sx - 5, y0 - 5}};
            Polygon(hdc, tail, 5);
            Ellipse(hdc, sx - 4, y0 - 5, sx + 4, y0 + 2);
            Ellipse(hdc, sx + 1, y0 - 9, sx + 7, y0 - 3);
            MoveToEx(hdc, sx + 3, y0 - 2, NULL); LineTo(hdc, sx + 6, y0 - 1);
            SelectObject(hdc, old); SelectObject(hdc, old_p); DeleteObject(sq_b); DeleteObject(sq_p);
            HBRUSH eye = CreateSolidBrush(RGB(20, 15, 10));
            RECT e = { sx + 4, y0 - 7, sx + 6, y0 - 5 }; FillRect(hdc, &e, eye); DeleteObject(eye);
        }
    }
}

// Night eyes peering out of the tree line once the hero reaches level 5: at
// most a couple of yellow pairs. Red pairs foreshadow what comes after level
// 25 and are rare before it. Pairs stare from one spot for ~14 seconds, blink
// slowly now and then, and never sit right next to the hero.
void DrawNightEyes(HDC hdc) {
    if (player_level < 5 || current_biome == BIOME_CAVE || current_biome == BIOME_CASTLE) return;
    if (FxAbs(FxSin(day_night_cycle_accumulator)) >= FX(0.35)) return;
    int trees[256], n = 0;
    for (int r = 0; r < MAP_SIZE && n < 256; r++) for (int c = 0; c < MAP_SIZE && n < 256; c++) {
        if (VISUAL_MAP[r][c] != 11) continue;
        if (FxAbs(FxI(c) - player_x) + FxAbs(FxI(r) - player_y) < FxI(5)) continue;
        trees[n++] = r * MAP_SIZE + c;
    }
    if (n == 0) return;
    DWORD now = GetTickCount();
    unsigned int h0 = (unsigned int)RainHash(current_screen_index * 977 + (int)(now / 14000));
    int yellow = (int)(h0 % 3);
    int red_chance = (player_level >= 25) ? 30 : 3;
    int red = (int)((h0 >> 8) % 100) < red_chance;
    for (int k = 0; k < yellow + red; k++) {
        unsigned int h = (unsigned int)RainHash((int)h0 + k * 131);
        int ph = (int)((now + h * 37u) % 5200u), open = 3; // slow blink: lids close and reopen over ~0.9 s
        if (ph < 900) open = ph < 450 ? 3 - ph * 3 / 450 : (ph - 450) * 3 / 450;
        if (open <= 0) continue;
        int t = trees[h % (unsigned int)n];
        int sx, sy; GetIsoCoords(FxI(t % MAP_SIZE), FxI(t / MAP_SIZE), &sx, &sy);
        int ex = sx - 6 + (int)(h % 13), ey = sy - 4 - (int)((h >> 5) % 6);
        HBRUSH b = CreateSolidBrush((red && k == yellow) ? RGB(235, 30, 25) : RGB(240, 215, 60));
        RECT left = { ex - 4, ey + 1 - (open + 1) / 2, ex - 1, ey + 1 + open / 2 }, right = { ex + 1, ey + 1 - (open + 1) / 2, ex + 4, ey + 1 + open / 2 };
        FillRect(hdc, &left, b); FillRect(hdc, &right, b); DeleteObject(b);
    }
}

// Tints just the inside of a region at a fixed alpha, blitting only its bounding box.
static void AlphaRegion(HDC hdc, HRGN rg, COLORREF col, int alpha) {
    if (alpha <= 0) return;
    RECT b; GetRgnBox(rg, &b);
    if (b.left < 0) b.left = 0;
    if (b.top < 0) b.top = 0;
    if (b.right > WINDOW_WIDTH) b.right = WINDOW_WIDTH;
    if (b.bottom > WINDOW_HEIGHT) b.bottom = WINDOW_HEIGHT;
    int w = b.right - b.left, h = b.bottom - b.top;
    if (w <= 0 || h <= 0) return;
    HRGN old = CreateRectRgn(0, 0, 0, 0); int had = GetClipRgn(hdc, old);
    SelectClipRgn(hdc, rg);
    HDC m = CreateCompatibleDC(hdc); HBITMAP bm = CreateCompatibleBitmap(hdc, w, h); HGDIOBJ ob = SelectObject(m, bm);
    HBRUSH br = CreateSolidBrush(col); RECT f = { 0, 0, w, h }; FillRect(m, &f, br); DeleteObject(br);
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, (BYTE)(alpha > 255 ? 255 : alpha), 0 };
    AlphaBlend(hdc, b.left, b.top, w, h, m, 0, 0, w, h, bf);
    SelectObject(m, ob); DeleteObject(bm); DeleteDC(m);
    SelectClipRgn(hdc, had == 1 ? old : NULL); DeleteObject(old);
}

// A soft lens orb: a faint rim with a slightly denser core.
static void OrbAt(HDC hdc, int x, int y, int r, COLORREF col, int alpha) {
    for (int ring = 0; ring < 2; ring++) {
        int rr = ring ? r * 2 / 3 : r;
        HRGN rg = CreateEllipticRgn(x - rr, y - rr, x + rr + 1, y + rr + 1);
        AlphaRegion(hdc, rg, col, alpha / 2 + ring * alpha / 2);
        DeleteObject(rg);
    }
}

void DrawSolitaireSunMoonBeam(HDC hdc) {
    if (current_biome == BIOME_CAVE) return;
    if (current_weather != WEATHER_CLEAR) return; // clouds, rain and snow hide the sun and moon

    fx ambient_intensity = FxAbs(FxSin(day_night_cycle_accumulator));
    int is_night = (ambient_intensity < FX(0.35));
    if (ambient_intensity > FX(0.25) && ambient_intensity < FX(0.45)) return; // dawn and dusk: no beam

    // Rare: only about one screen in five can get a beam, and there only now and
    // then, fading in and out over a few seconds.
    unsigned h = (unsigned)current_screen_index * 2654435761u;
    if ((h >> 13) % 5) return;
    DWORD now = GetTickCount(), cyc = now / 30000, t = now % 30000;
    if (((h >> 7) + cyc * 40503u) % 3 || t > 18000) return;
    fx k = t < 3000 ? FxI(t) / 3000 : t > 15000 ? FxI(18000 - t) / 3000 : FxI(1);

    // Warm sunlight by day, cool moonlight by night.
    COLORREF beam_color = is_night ? RGB(210, 230, 255) : RGB(255, 235, 175);

    // The shaft comes from where the sun or moon is: from the right as it rises,
    // straight down at its highest, from the left as it sets.
    fx s = FxMod(day_night_cycle_accumulator, FX_PI);
    if (s < 0) s += FX_PI;
    s = FxDiv(s, FX_PI);
    fx p = is_night ? FxFrac(s + FX(0.5)) : s, dir = (p - FX(0.5)) * 2;
    if (dir < -FxI(1)) dir = -FxI(1);
    if (dir > FxI(1)) dir = FxI(1);
    fx beam_world_x = FxI(5) + FxI((h >> 3) % (MAP_SIZE - 10)), beam_world_y = FxI(5) + FxI((h >> 9) % (MAP_SIZE - 10));
    fx dist_dx = player_x - beam_world_x, dist_dy = player_y - beam_world_y;
    if (FxMul(dist_dx, dist_dx) + FxMul(dist_dy, dist_dy) < FxI(16)) return;

    int ground_x, ground_y;
    GetIsoCoords(beam_world_x, beam_world_y, &ground_x, &ground_y);
    int top_x = ground_x - FxTrunc(FxMul(dir, FX(0.8)) * ground_y);
    POINT solitaire_poly[] = {
        {top_x - 25, 0},
        {top_x + 25, 0},
        {ground_x + 75, ground_y + 20},
        {ground_x - 75, ground_y + 20}
    };

    // A soft, see-through shaft: three nested trapezoids, each only faintly lit,
    // so the edges fade out instead of ending in a hard "tractor beam" wall.
    for (int layer = 0; layer < 3; layer++) {
        fx w = FxI(1) - layer * FX(0.3);
        POINT q[4] = { { top_x - FxTrunc(22 * w), 0 }, { top_x + FxTrunc(22 * w), 0 },
                       { ground_x + FxTrunc(70 * w), ground_y + 20 }, { ground_x - FxTrunc(70 * w), ground_y + 20 } };
        HRGN rg = CreatePolygonRgn(q, 4, WINDING);
        AlphaRegion(hdc, rg, beam_color, FxTrunc(16 * k));
        DeleteObject(rg);
    }
    (void)solitaire_poly;
    // Lens flare: little orbs strung along the line from the light through the
    // screen centre, each with a red and a green fringe like light split by a lens.
    int cxs = WINDOW_WIDTH / 2, cys = WINDOW_HEIGHT / 2;
    static const fx at[3] = { FX(0.4), FX(0.9), FX(1.3) };
    static const int rad[3] = { 8, 5, 14 };
    k /= 3; // faint: the flare is a hint, not a light show
    for (int i = 0; i < 3; i++) {
        int ox = top_x + FxTrunc((cxs - top_x) * at[i]), oy = FxTrunc(cys * at[i]), r = rad[i];
        OrbAt(hdc, ox - 2, oy, r + 2, RGB(255, 90, 80), FxTrunc(12 * k));
        OrbAt(hdc, ox + 2, oy, r + 2, RGB(90, 255, 140), FxTrunc(12 * k));
        OrbAt(hdc, ox, oy, r, is_night ? RGB(200, 220, 255) : RGB(255, 240, 200), FxTrunc(20 * k));
        OrbAt(hdc, ox, oy, r / 2, RGB(255, 255, 255), FxTrunc(10 * k));
    }
}

// Loot reads as a treasure pile: three stacks of gold coins with a few
// jewels scattered at the base and an occasional glint.
static void DrawTreasurePile(HDC hdc, int sx, int sy, int seed) {
    HGDIOBJ old_p = SelectObject(hdc, GetStockObject(NULL_PEN));
    HBRUSH shadow = CreateSolidBrush(RGB(25, 30, 25));
    HGDIOBJ old_b = SelectObject(hdc, shadow);
    Ellipse(hdc, sx - 22, sy - 3, sx + 22, sy + 10);
    HBRUSH rim = CreateSolidBrush(RGB(165, 115, 20)), face = CreateSolidBrush(RGB(250, 205, 60));
    static const int stack_x[3] = { -11, 2, 13 }, stack_h[3] = { 5, 8, 3 };
    for (int s = 0; s < 3; s++) for (int k = 0; k < stack_h[s]; k++) {
        int cx = sx + stack_x[s], cy = sy + 3 - k * 3;
        SelectObject(hdc, rim);  Ellipse(hdc, cx - 7, cy - 2, cx + 7, cy + 5);
        SelectObject(hdc, face); Ellipse(hdc, cx - 7, cy - 4, cx + 7, cy + 3);
    }
    static const COLORREF jewel_colors[3] = { RGB(225, 40, 65), RGB(60, 125, 245), RGB(50, 205, 115) };
    static const int jewel_x[3] = { -4, 10, -17 }, jewel_y[3] = { 6, 5, 4 };
    for (int j = 0; j < 3; j++) {
        HBRUSH gem_b = CreateSolidBrush(jewel_colors[j]);
        SelectObject(hdc, gem_b);
        int x = sx + jewel_x[j], y = sy + jewel_y[j];
        POINT gem[] = { {x, y - 5}, {x + 4, y}, {x, y + 4}, {x - 4, y} };
        Polygon(hdc, gem, 4);
        SelectObject(hdc, rim); DeleteObject(gem_b);
    }
    SelectObject(hdc, old_b); SelectObject(hdc, old_p);
    DeleteObject(shadow); DeleteObject(rim); DeleteObject(face);
    if (((world_frame / 10) + seed) % 6 == 0) {
        HPEN glint = CreatePen(PS_SOLID, 1, RGB(255, 255, 225));
        HGDIOBJ old_g = SelectObject(hdc, glint);
        int gx = sx + 4, gy = sy - 22;
        MoveToEx(hdc, gx - 4, gy, NULL); LineTo(hdc, gx + 5, gy);
        MoveToEx(hdc, gx, gy - 4, NULL); LineTo(hdc, gx, gy + 5);
        SelectObject(hdc, old_g); DeleteObject(glint);
    }
}

void DrawGroundLoot(HDC hdc) {
    for (int i = 0; i < MAX_GROUND_LOOT; i++) {
        GroundLoot *loot = &ground_loot[i];
        if (!loot->active || loot->screen_id != current_screen_index) continue;
        int sx, sy; GetIsoCoords(loot->x, loot->y, &sx, &sy);
        if (loot->item_id != LOOT_APPLE && loot->item_id != LOOT_FISH) { DrawTreasurePile(hdc, sx, sy, i); continue; }
        HBRUSH b = CreateSolidBrush(loot->item_id == LOOT_APPLE ? RGB(210, 45, 35) : RGB(80, 175, 220));
        HGDIOBJ old = SelectObject(hdc, b);
        Ellipse(hdc, sx - 6, sy - 10, sx + 6, sy + 2);
        SelectObject(hdc, old); DeleteObject(b);
    }
}

void DrawBedroll(HDC hdc) {
    if (bedroll_screen_id != current_screen_index) return;
    int sx, sy; GetIsoCoords(bedroll_x, bedroll_y, &sx, &sy);
    HBRUSH roll = CreateSolidBrush(RGB(135, 90, 65)); HGDIOBJ old = SelectObject(hdc, roll);
    // Enlarged ~1.5x over the original 12x10 diamond so multiple characters
    // can visibly share the same bedroll (future-proofing for multiplayer).
    POINT mattress[] = { {sx - 18, sy}, {sx, sy - 8}, {sx + 18, sy}, {sx, sy + 8} };
    Polygon(hdc, mattress, 4); SelectObject(hdc, old); DeleteObject(roll);
    HBRUSH pillow = CreateSolidBrush(RGB(235, 230, 215)); old = SelectObject(hdc, pillow); // pillow at the head (top) end
    Ellipse(hdc, sx - 7, sy - 8, sx + 7, sy - 2); SelectObject(hdc, old); DeleteObject(pillow);
    if (sleep_fade_frame > 0 && sleep_fade_frame < 30) {
        SetTextColor(hdc, RGB(255, 255, 255)); SetBkMode(hdc, TRANSPARENT);
        TextOut(hdc, sx - 6, sy - 28, "Zzz", 3);
    }
}

// Very slight zoom-in of the gameplay view (HUD is drawn afterwards, unscaled).
static const fx zoom_levels[3] = { FX(1.08), FX(1.25), FX(1.42) }; // far (default), closer, closest
static int zoom_index = 0;
#define CAMERA_ZOOM zoom_levels[zoom_index]
static fx afk_amount; // 0..1 while the AFK camera has eased in
static DWORD afk_idle_ms;
int AfkViewMs(void) { return afk_amount > FxI(0) ? (int)afk_idle_ms : -1; }

// V / right-stick click steps through four views, like Virtua Racing's: Far,
// Middle and Close, then 1st person through the hero's eyes. 1st person is
// playable: walk and fight in it, and the gaze only wanders on its own after a
// minute with the controls untouched.
static int afk_forced, afk_moving;
static DWORD afk_forced_at, afk_last_input;
int AfkPlayable(void) { return afk_forced && GetTickCount() - afk_last_input < 60000; }
int AfkMoving(void) { return afk_forced && afk_moving; }
void CycleCameraZoom(void) {
    static const char *names[3] = { "Far", "Middle", "Close" };
    if (afk_forced || afk_amount > FxI(0)) { afk_forced = 0; zoom_index = 0; } // from either AFK view, back to Far
    else if (zoom_index == 2) {
        afk_forced = 1; afk_forced_at = GetTickCount() - 2500; // starts part-way into the ease, so it doesn't feel slow
        strcpy(arpg_action_log, "VIEW: 1st person. Walk and fight as usual; V goes back to Far.");
        return;
    } else zoom_index++;
    sprintf(arpg_action_log, "VIEW: %s zoom.", names[zoom_index]);
}
void ApplyCameraZoom(HDC hdc, fx zoom) {
    static HDC copy_dc; // one frame-sized copy, made once
    if (!copy_dc) { copy_dc = CreateCompatibleDC(hdc); SelectObject(copy_dc, CreateCompatibleBitmap(hdc, WINDOW_WIDTH, WINDOW_HEIGHT)); }
    BitBlt(copy_dc, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, hdc, 0, 0, SRCCOPY);
    int src_w = FxTrunc(FxDiv(FxI(WINDOW_WIDTH), zoom)), src_h = FxTrunc(FxDiv(FxI(WINDOW_HEIGHT), zoom));
    SetStretchBltMode(hdc, COLORONCOLOR);
    StretchBlt(hdc, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, copy_dc,
               (WINDOW_WIDTH - src_w) / 2, (WINDOW_HEIGHT - src_h) / 2, src_w, src_h, SRCCOPY);
}

// AFK camera: after AFK_DELAY_MS with no input the view eases into a closer
// zoom into the hero's head, then DrawAfkView (afkview.c) shows the world
// through their eyes; any input snaps it straight back.
// Shifts cam_x/cam_y for this frame and returns the zoom to draw with.
#define AFK_DELAY_MS 60000
#define AFK_EASE_MS 4000
fx UpdateAfkCamera(int input_active, int moving) {
    static DWORD last_input = 0;
    DWORD now = GetTickCount();
    if (input_active || last_input == 0) last_input = now;
    afk_last_input = last_input; afk_moving = moving; // 1st person stays on while you walk
    DWORD idle = afk_forced ? AFK_DELAY_MS + (now - afk_forced_at) : now - last_input;
    if (idle < AFK_DELAY_MS) { afk_amount = FxI(0); return CAMERA_ZOOM; }
    fx t = idle - AFK_DELAY_MS >= AFK_EASE_MS ? FxI(1) : FxI(idle - AFK_DELAY_MS) / AFK_EASE_MS;
    if (t > FxI(1)) t = FxI(1);
    t = FxMul(FxMul(t, t), FxI(3) - 2 * t);
    afk_amount = t > FX(0.001) ? t : FX(0.001);
    afk_idle_ms = idle - AFK_DELAY_MS;
    cam_y -= FxTrunc(24 * t); // close in on the hero's head; DrawAfkView takes over from there
    return CAMERA_ZOOM + FxMul(FX(1.6), t);
}

void FillRectAlpha(HDC hdc, int x, int y, int w, int h, COLORREF color, int alpha) {
    if (alpha <= 0 || w <= 0 || h <= 0) return;
    HDC src = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, 1, 1);
    HGDIOBJ old = SelectObject(src, bmp);
    SetPixel(src, 0, 0, color);
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, (BYTE)(alpha > 255 ? 255 : alpha), 0 };
    AlphaBlend(hdc, x, y, w, h, src, 0, 0, 1, 1, bf);
    SelectObject(src, old); DeleteObject(bmp); DeleteDC(src);
}

int RainHash(int value) {
    uint32_t hash = (uint32_t)value;
    hash = (hash ^ (hash >> 13)) * 1274126177u;
    return (int)((hash ^ (hash >> 16)) & 0x7fffffffu);
}

// Blends a solid colour over the entire window (alpha 0..255).
void FillWindowAlpha(HDC hdc, COLORREF color, int alpha) {
    if (alpha <= 0) return;
    RECT all = { 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT };
    HBRUSH b = CreateSolidBrush(color);
    if (alpha >= 255) { FillRect(hdc, &all, b); DeleteObject(b); return; }
    DeleteObject(b);
    // A kept window-sized sheet of the colour, refilled only when the colour changes:
    // a 1:1 blend of it is far quicker than stretching a single pixel.
    static HDC tint_dc; static uint32_t *tint_px; static COLORREF tint_c = 0xffffffff;
    if (!tint_dc) {
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), WINDOW_WIDTH, -WINDOW_HEIGHT, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
        HBITMAP bm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, (void **)&tint_px, NULL, 0);
        if (!bm || !tint_px) { if (bm) DeleteObject(bm); return; }
        tint_dc = CreateCompatibleDC(hdc); SelectObject(tint_dc, bm);
    }
    COLORREF c = PalColor(color);
    if (c != tint_c) {
        uint32_t v = 0xff000000u | ((uint32_t)GetRValue(c) << 16) | ((uint32_t)GetGValue(c) << 8) | GetBValue(c);
        for (int i = 0; i < WINDOW_WIDTH * WINDOW_HEIGHT; i++) tint_px[i] = v;
        tint_c = c;
    }
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, (BYTE)alpha, AC_SRC_ALPHA };
    AlphaBlend(hdc, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, tint_dc, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, blend);
}

void DrawRainZones(HDC hdc) {
    if (current_weather != WEATHER_RAIN || weather_intensity < FX(0.02)) return;
    HPEN rain = CreatePen(PS_SOLID, 1, RGB(155, 190, 220)); HGDIOBJ old = SelectObject(hdc, rain);
    int fall = FxMulI(world_tick, FxI(160)); // drops fall ~8 px every frame
    const int PERIOD_X = 200, PERIOD_Y = 150;
    // Rain cells are keyed off absolute world-space pixel coordinates (offset
    // by the camera, same as GetIsoCoords) instead of raw screen pixels, so
    // the storm stays fixed over the ground and scrolls past as the camera
    // moves, rather than following the character around like a filter glued
    // to the screen.
    FillWindowAlpha(hdc, RGB(70, 85, 105), FxTrunc(45 * weather_intensity));
    // Start one cell past the window's top-left corner (cam_x/cam_y is the
    // window centre) so the drops cover the whole view.
    int base_cell_x = FloorDiv(cam_x - WINDOW_WIDTH / 2, PERIOD_X) - 1;
    int base_cell_y = FloorDiv(cam_y - WINDOW_HEIGHT / 2, PERIOD_Y) - 1;
    int cols = WINDOW_WIDTH / PERIOD_X + 3;
    int rows = WINDOW_HEIGHT / PERIOD_Y + 3;
    // Weather is world-wide: rain covers the whole view, its density set by
    // the global weather_intensity rather than by which screen you are on.
    int drops = 3 + FxTrunc(11 * weather_intensity);
    for (int zy = 0; zy < rows; zy++) for (int zx = 0; zx < cols; zx++) {
        int cell_x = base_cell_x + zx, cell_y = base_cell_y + zy;
        int seed = cell_x * 31 + cell_y * 67;
        int screen_ox = cell_x * PERIOD_X - cam_x + (WINDOW_WIDTH / 2) + wind_dir * 12;
        int screen_oy = cell_y * PERIOD_Y - cam_y + (WINDOW_HEIGHT / 2);
        for (int n = 0; n < drops; n++) {
            int h = RainHash(seed + n * 17);
            int dy = ((h / 191) + fall + n * 37) % 140;
            int x = screen_ox + h % 190 - dy * wind_dir / 6, y = screen_oy + dy;
            MoveToEx(hdc, x, y, NULL); LineTo(hdc, x - wind_dir * 2, y + 10);
        }
    }
    SelectObject(hdc, old); DeleteObject(rain);
}

void DrawSleepFade(HDC hdc) {
    if (sleep_fade_frame <= 0) return;
    int coverage = sleep_fade_frame <= 30 ? sleep_fade_frame * 100 / 30 : (60 - sleep_fade_frame) * 100 / 30;
    FillWindowAlpha(hdc, RGB(0, 0, 0), coverage * 255 / 100);
}

static void DrawFlame(HDC hdc, int cx, int cy, int rx, int ry, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c); HGDIOBJ ob = SelectObject(hdc, b), op = SelectObject(hdc, GetStockObject(NULL_PEN));
    Ellipse(hdc, cx - rx, cy - ry, cx + rx, cy + ry);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(b);
}

void DrawVillageLights(HDC hdc) {
    for (int v = 0; v < village_light_count; v++) {
        int sx, sy; GetIsoCoords(village_lights[v].x, village_lights[v].y, &sx, &sy);
        int flick = (FxMulI(world_tick, FxI(10)) + v * 3) % 3;
        if (village_lights[v].torch) {
            HPEN pole = CreatePen(PS_SOLID, 3, RGB(90, 60, 30)); HGDIOBJ op = SelectObject(hdc, pole);
            MoveToEx(hdc, sx, sy + 10, NULL); LineTo(hdc, sx, sy - 28);
            SelectObject(hdc, op); DeleteObject(pole);
            DrawFlame(hdc, sx, sy - 33 - flick, 5, 8, RGB(255, 140, 40));
            DrawFlame(hdc, sx, sy - 32 - flick, 3, 5, RGB(255, 225, 110));
        } else {
            HPEN log = CreatePen(PS_SOLID, 4, RGB(95, 60, 30)); HGDIOBJ op = SelectObject(hdc, log);
            MoveToEx(hdc, sx - 12, sy + 10, NULL); LineTo(hdc, sx + 12, sy + 4);
            MoveToEx(hdc, sx - 12, sy + 4, NULL); LineTo(hdc, sx + 12, sy + 10);
            SelectObject(hdc, op); DeleteObject(log);
            for (int k = 0; k < 6; k++) DrawFlame(hdc, sx - 15 + k * 6, sy + 12 - (k % 2) * 10, 3, 2, RGB(120, 120, 125));
            DrawFlame(hdc, sx, sy - 2 - flick, 9, 13, RGB(255, 120, 30));
            DrawFlame(hdc, sx - 3, sy + flick, 5, 8, RGB(255, 200, 70));
            DrawFlame(hdc, sx + 4, sy + 1 - flick, 4, 6, RGB(255, 230, 120));
        }
    }
}

// How far the hero sees in the dark, in tiles: elves see further, and
// dwarves and gnomes (born underground) further still.
fx RaceVisionTiles(void) {
    if (NightVisionActive()) return FxI(10);
    switch (selected_race) {
    case RACE_ELF: return FX(7.5);
    case RACE_DWARF: case RACE_GNOME: return FX(8.5);
    case RACE_HALFLING: return FxI(6);
    default: return FX(5.5);
    }
}

// Night closes in round the hero: a low-res light map (one texel per 8x8 px)
// darkens everything beyond the hero's sight and warms everything near a
// fire, so trees, the hero, villagers and monsters all catch the firelight.
extern int village_light_count;
// Blend two premultiplied ARGB texels, f/8 of the way from p to q (two channels per multiply).
static uint32_t LightLerp(uint32_t p, uint32_t q, int f) {
    if (!f || p == q) return p;
    uint32_t rb = (((p & 0x00FF00FFu) * (uint32_t)(8 - f) + (q & 0x00FF00FFu) * (uint32_t)f) >> 3) & 0x00FF00FFu;
    uint32_t ag = ((((p >> 8) & 0x00FF00FFu) * (uint32_t)(8 - f) + ((q >> 8) & 0x00FF00FFu) * (uint32_t)f) >> 3) & 0x00FF00FFu;
    return rb | (ag << 8);
}
void DrawNightDarkness(HDC hdc) {
    fx light = FxAbs(FxSin(day_night_cycle_accumulator));
    fx night = current_biome == BIOME_CAVE ? FxI(1) : FxDiv(FX(0.55) - light, FX(0.35));
    if (night <= FxI(0)) return;
    if (night > FxI(1)) night = FxI(1);
    enum { LW = (WINDOW_WIDTH + 7) / 8, LH = (WINDOW_HEIGHT + 7) / 8, NL = 1 + MAX_CAMPFIRES + MAX_VILLAGE_LIGHTS };
    static HDC ldc; static HBITMAP lbmp; static uint32_t *px, low[LW * LH];
    if (!ldc) {
        BITMAPINFO bi = { 0 };
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = WINDOW_WIDTH; bi.bmiHeader.biHeight = -WINDOW_HEIGHT;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        lbmp = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
        if (!lbmp) return;
        ldc = CreateCompatibleDC(hdc); SelectObject(ldc, lbmp);
    }
    fx lx[NL], ly[NL], lr[NL]; int fire[NL], n = 0, sx, sy;
    fx flick = FxI(1) + FxMul(FX(0.04), SlowFirePulse(0));
    GetIsoCoords(player_x, player_y, &sx, &sy);
    lx[n] = FxI(sx); ly[n] = FxI(sy + TILE_HEIGHT / 2); lr[n] = RaceVisionTiles(); fire[n++] = 0;
    for (int i = 0; i < MAX_CAMPFIRES; i++) {
        if (!campfires[i].active || campfires[i].screen_id != current_screen_index) continue;
        GetIsoCoords(campfires[i].x, campfires[i].y, &sx, &sy);
        lx[n] = FxI(sx); ly[n] = FxI(sy + TILE_HEIGHT / 2); lr[n] = FxMul(FX(5.5), flick); fire[n++] = 1;
    }
    for (int i = 0; i < village_light_count && i < MAX_VILLAGE_LIGHTS; i++) {
        GetIsoCoords(village_lights[i].x, village_lights[i].y, &sx, &sy);
        lx[n] = FxI(sx); ly[n] = FxI(sy + TILE_HEIGHT / 2); lr[n] = 4 * flick; fire[n++] = 1;
    }
    const fx tile_px = TILE_WIDTH * FX(0.75);
    fx inv[NL]; // 1 / light radius in pixels, so the per-texel loop only multiplies
    for (int i = 0; i < n; i++) inv[i] = FxDiv(FxI(1), FxMul(lr[i], tile_px));
    for (int y = 0; y < LH; y++) for (int x = 0; x < LW; x++) {
        fx wx = x * FxI(8) + FxI(4), wy = y * FxI(8) + FxI(4), dark = FxI(1), warm = FxI(0);
        for (int i = 0; i < n; i++) {
            fx dx = FxMul(wx - lx[i], inv[i]), dy = FxMul((wy - ly[i]) * 2, inv[i]), d2 = FxMul(dx, dx) + FxMul(dy, dy);
            if (d2 >= FxI(1)) continue;
            fx d = FxSqrt(d2), v = d < FX(0.4) ? FxI(1) : FxI(1) - FxDiv(d - FX(0.4), FX(0.6));
            dark = FxMul(dark, FxI(1) - FxMul(FxMul(v, v), FxI(3) - 2 * v));
            if (fire[i]) warm += FxMul(FxI(1) - d, FxI(1) - d);
        }
        int ad = FxTrunc(FxMul(dark, night) * 165), aw = FxTrunc(FxMul(warm > FxI(1) ? FxI(1) : warm, night) * 80), a = ad + aw;
        if (a > 255) a = 255;
        low[y * LW + x] = ((uint32_t)a << 24) | ((uint32_t)(255 * aw / 255) << 16) | ((uint32_t)(150 * aw / 255) << 8) | (uint32_t)(60 * aw / 255);
    }
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    // Texels are blended smoothly between their centres, so no 8x8 blocks show at the edge of the light.
    static uint32_t mid[LW];
    for (int y = 0; y < WINDOW_HEIGHT; y++) {
        uint32_t *row = px + y * WINDOW_WIDTH;
        int yy = y < 4 ? 0 : y - 4, ty = yy >> 3, fy = yy & 7;
        if (ty >= LH - 1) { ty = LH - 1; fy = 0; }
        const uint32_t *a = low + ty * LW, *b = a + (ty < LH - 1 ? LW : 0);
        for (int x = 0; x < LW; x++) mid[x] = LightLerp(a[x], b[x], fy);
        for (int x = 0; x < WINDOW_WIDTH; x++) {
            int xx = x < 4 ? 0 : x - 4, tx = xx >> 3, f = xx & 7;
            if (tx >= LW - 1) { tx = LW - 1; f = 0; }
            row[x] = LightLerp(mid[tx], mid[tx + (tx < LW - 1)], f);
        }
    }
    AlphaBlend(hdc, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, ldc, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, bf);
}

// Direction shadows fall, from the sun by day and the moon by night: each light
// rises on the right and sets on the left, so shadows swing right-to-left and
// stretch long when it's low. ox is -1..1 (sideways), oy 0..1 (lengthening).
void SunShadowOffset(fx *ox, fx *oy) {
    fx a = day_night_cycle_accumulator, elev = FxAbs(FxSin(a)), side = FxSin(a) >= 0 ? FxCos(a) : -FxCos(a);
    *ox = -FxMul(side, FxI(1) - FxMul(elev, FX(0.6)));
    *oy = FxI(1) - elev;
}

// Cast tree shadows: every tree throws a long shadow in its own shape (a pointed
// one for pines, a trunk and a canopy for leafy trees) away from the sun or moon,
// short at noon and long at dawn and dusk. All of it goes on one layer (a mask of the
// shadows) blended in at a fixed alpha, so the cost is a single blit whatever
// the tree count - a Saturn would do the same with one half-transparent pass.
void DrawCanopyShadows(HDC hdc) {
    if (current_biome == BIOME_CAVE || in_cave) return;
    fx ox, oy; SunShadowOffset(&ox, &oy);
    fx lit = FxAbs(FxSin(day_night_cycle_accumulator));
    int alpha = lit < FX(0.35) ? 45 : current_weather == WEATHER_CLEAR ? 95 : 55;
    HDC layer = NULL; HGDIOBJ old_br = NULL, old_pen = NULL;
    static HDC keep; static uint32_t *kpx; // one frame-sized layer, made once
    HBRUSH shade = NULL;
    for (int r = 0; r < MAP_SIZE; r++) for (int c = 0; c < MAP_SIZE; c++) {
        if (VISUAL_MAP[r][c] != 11) continue;
        int sx, sy; GetIsoCoords(FxI(c), FxI(r), &sx, &sy);
        if (sx < -TILE_WIDTH * 2 || sx > WINDOW_WIDTH + TILE_WIDTH * 2 || sy < -TILE_HEIGHT * 4 || sy > WINDOW_HEIGHT + TILE_HEIGHT * 2) continue;
        if (!layer) {
            if (!keep) {
                BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), WINDOW_WIDTH, -WINDOW_HEIGHT, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
                HBITMAP bm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, (void **)&kpx, NULL, 0);
                if (!bm || !kpx) { if (bm) DeleteObject(bm); return; }
                keep = CreateCompatibleDC(hdc); SelectObject(keep, bm);
            }
            layer = keep; memset(kpx, 0, (size_t)WINDOW_WIDTH * WINDOW_HEIGHT * 4);
            shade = CreateSolidBrush(snow_cover > FX(0.5) || current_biome == BIOME_TUNDRA ? RGB(40, 60, 110) : RGB(16, 28, 22)); old_br = SelectObject(layer, shade); old_pen = SelectObject(layer, GetStockObject(NULL_PEN));
        }
        // Each tree's outline as (height above the trunk's foot, half-width) pairs, matching how it is drawn.
        static const signed char pine[] = { 0,3, 6,3, 7,20, 16,14, 18,17, 28,10, 30,13, 48,0 }; // the pine sprite's outline at PINE_SCALE
        static const signed char pine_big[] = { 0,4, 9,4, 10,30, 24,21, 27,25, 42,15, 45,19, 73,0 }; // and at PINE_GIANT_SCALE
        static const signed char leafy[] = { 0,3, 14,3, 17,14, 24,20, 32,18, 40,12, 46,6, 48,0 };
        static const signed char leafy_big[] = { 0,3, 14,3, 17,14, 24,20, 32,18, 40,12, 44,22, 56,26, 66,22, 74,15, 80,8, 82,0 };
        static const signed char bare[] = { 0,2, 14,2, 22,7, 30,9, 36,5, 41,0 };
        static const signed char bare_big[] = { 0,2, 14,2, 22,7, 30,9, 52,10, 64,12, 70,6, 74,0 };
        static const signed char willow[] = { 0,4, 6,14, 10,18, 20,19, 30,15, 36,8, 38,0 };
        static const signed char sapling[] = { 0,2, 4,2, 10,18, 34,0 };
        int seed = r * MAP_SIZE + c, kind = TreeKind(seed), big = IsBigTree(seed), tall = TreeTallPx(seed);
        const signed char *o; int n;
#define OUTLINE(a) (o = a, n = (int)sizeof(a) / 2)
        if (kind == TREE_PINE) big ? OUTLINE(pine_big) : OUTLINE(pine);
        else if (kind == TREE_LEAFY) big ? OUTLINE(leafy_big) : OUTLINE(leafy);
        else if (kind == TREE_BARE) big ? OUTLINE(bare_big) : OUTLINE(bare);
        else if (kind == TREE_WILLOW) OUTLINE(willow);
        else OUTLINE(sapling);
#undef OUTLINE
        fx grow = kind == TREE_SAPLING ? SaplingGrowth(seed) : FxI(1);
        int hs[16], ws[16];
        for (int i = 0; i < n; i++) {
            int h = o[i * 2], w = o[i * 2 + 1];
            if (kind == TREE_SAPLING && h > 4) { h = 4 + FxTrunc((h - 4) * grow); w = FxTrunc(w * grow); }
            if (h > 0) h += tall;
            if ((kind == TREE_LEAFY || kind == TREE_WILLOW) && i >= 2) w = w * (90 + (int)((unsigned)RainHash(seed * 7 + i) % 21u)) / 100; // uneven leafy edge
            hs[i] = h; ws[i] = i < 2 && kind != TREE_SAPLING ? w : w * 9 / 10; // the canopy's shadow is about as wide as the canopy
        }
        int height = hs[n - 1], bx = sx, by = sy + 22; // the trunk's foot
        fx len = FxMul(FX(1.6) + 2 * oy, FxI(height)); // long even at noon, like a low northern sun
        if (lit < FX(0.35)) len = FxMul(len, FX(0.45)); // moonlight: short, faint pools under the trees, not long pillars
        int dx = FxTrunc(FxMul(FxMul(ox, FX(0.5)) - FX(0.55), len)), dy = FxTrunc(FxMul(FX(0.45) + FxMul(oy, FX(0.35)), len));
        int dl = FxTrunc(FxLen(FxI(dx), FxI(dy))); if (dl < 1) dl = 1;
        int pux = -dy * 100 / dl, puy = dx * 50 / dl; // sideways along the ground, flattened by the view
        POINT p[32]; int np = 0;
        for (int i = 0; i < n; i++) p[np++] = (POINT){ bx + dx * hs[i] / height + pux * ws[i] / 100, by + dy * hs[i] / height + puy * ws[i] / 100 };
        for (int i = n - 2; i >= 0; i--) p[np++] = (POINT){ bx + dx * hs[i] / height - pux * ws[i] / 100, by + dy * hs[i] / height - puy * ws[i] / 100 };
        Polygon(layer, p, np);
    }
    if (!layer) return;
    SelectObject(layer, old_pen); SelectObject(layer, old_br); DeleteObject(shade);
    GdiFlush();
    COLORREF sc = PalColor(snow_cover > FX(0.5) || current_biome == BIOME_TUNDRA ? RGB(40, 60, 110) : RGB(16, 28, 22));
    uint32_t v = ((uint32_t)alpha << 24) | ((uint32_t)(GetRValue(sc) * alpha / 255) << 16) | ((uint32_t)(GetGValue(sc) * alpha / 255) << 8) | (uint32_t)(GetBValue(sc) * alpha / 255);
    // Shadow pixels become see-through shade; a pixel on the shadow's rim gets half, so edges look soft, not stair-stepped.
    uint32_t rim = ((v >> 1) & 0x7F7F7F7Fu);
    for (int y = 0; y < WINDOW_HEIGHT; y++) {
        uint32_t *row = kpx + y * WINDOW_WIDTH;
        const uint32_t *up = y > 0 ? row - WINDOW_WIDTH : row, *dn = y < WINDOW_HEIGHT - 1 ? row + WINDOW_WIDTH : row;
        for (int x = 0; x < WINDOW_WIDTH; x++) {
            if (!row[x]) continue;
            int inside = up[x] && dn[x] && (x == 0 || row[x - 1]) && (x == WINDOW_WIDTH - 1 || row[x + 1]);
            row[x] = inside ? v : rim;
        }
    }
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    AlphaBlend(hdc, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, layer, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, bf);
}

// Passing under something overhead (a village gate in its wall or a stone arch
// bridge) the camera eases in and swings round to just behind the hero, as if
// walking in their party, then snaps back once they're through. The AFK and
// 1st-person views are left alone. House doors and cave mouths leave the
// camera alone. Shifts cam_x/cam_y; returns extra zoom.
fx DoorwayCamera(void) {
    static fx amt = FxI(0);
    static fx last_x, last_y; static DWORD still_since;
    fx target = FxI(0), hover = FxI(0), side = FxI(0);
    DWORD now = GetTickCount();
    if (player_x != last_x || player_y != last_y) { still_since = now; last_x = player_x; last_y = player_y; }
    // A camera the player picked (Middle, Close or 1st person) overrides every zone camera.
    if (zoom_index == 0 && !afk_forced && !AfkViewActive() && !is_menu_open && inside_home < 0 && !in_cave) {
        int hc = FxTrunc(player_x), hr = FxTrunc(player_y), ac = FxTrunc(player_x + facing_x), ar = FxTrunc(player_y + facing_y);
        if (BridgeAt(hc, hr) || BridgeAt(ac, ar)) { // crossing a bridge: in close behind the party
            target = FX(0.8);
            if (BridgeAt(hc, hr) && now - still_since > 1500) hover = FxI(1); // stopped on it: a fairy's view over the shoulder
        }
        if (swing_frame > 0 || (ToolEquipped("Climbing Gear") && (IsCliffTile(ac, ar) || IsCliffTile(hc, hr)))) { // cliff work: side-on to the rock face
            side = FxI(1); if (target < FX(0.5)) target = FX(0.5);
        }
        if (current_biome == BIOME_FOREST) { // walking in under a big canopy: a dense stand all round, closing in overhead
            int trees = 0, close = 0;
            for (int r = hr - 2; r <= hr + 2; r++) for (int c = hc - 2; c <= hc + 2; c++) {
                int t = r >= 0 && c >= 0 && r < MAP_SIZE && c < MAP_SIZE && VISUAL_MAP[r][c] == 11;
                trees += t; close += t && abs(r - hr) <= 1 && abs(c - hc) <= 1;
            }
            if (trees >= 12 && close >= 5 && target < FX(0.5)) target = FX(0.5); // not just passing a few trees by a clearing
        }
        fx d = OverheadDistance(player_x, player_y);
        if (torch_gate_x >= 0) { // a cave mouth looms the same way
            fx dc = FxLen(player_x - (FxI(torch_gate_x) + FX(0.5)), player_y - (FxI(torch_gate_y) + FX(0.5)));
            if (dc < d) d = dc;
        }
        if (d < FX(2.6) && FxI(1) - FxDiv(d, FX(2.6)) > target) target = FxI(1) - FxDiv(d, FX(2.6));
    }
    static fx hov = FxI(0), sid = FxI(0);
    hov += FxMul(hover - hov, FX(0.03));
    sid += FxMul(side - sid, FX(0.05));
    amt += FxMul(target - amt, target > amt ? FX(0.06) : FX(0.2)); // a slow sweep in, a quicker ease back out
    if (amt < FX(0.002) && hov < FX(0.01) && sid < FX(0.01)) { amt = FxI(0); return FxI(0); }
    if (sid > FX(0.01)) { // quasi-platforming: pan sideways so the view runs along the sheer cliff face
        cam_x -= FxTrunc(FxMul(FxMul((facing_x + facing_y) * (TILE_WIDTH / 2), FX(1.4)), sid));
        cam_y -= FxTrunc(FxMul(FxMul((facing_y - facing_x) * (TILE_HEIGHT / 2), FX(1.4)), sid));
    }
    fx s = FxMul(FxMul(amt, amt), FxI(3) - 2 * amt);
    // the view comes right round behind the hero, so the gate towers over them as they walk under it
    cam_x -= FxTrunc(FxMul(FxMul((facing_x - facing_y) * (TILE_WIDTH / 2), FX(1.7)), s));
    cam_y -= FxTrunc(FxMul(FxMul((facing_x + facing_y) * (TILE_HEIGHT / 2), FX(1.7)), s));
    if (hov > FX(0.01)) { // drifting just over one shoulder, bobbing gently like a fairy
        cam_x += FxTrunc(FxMul(FxMul((facing_x + facing_y) * (TILE_WIDTH / 4), FX(0.8)), hov));
        cam_y -= FxTrunc(FxMul(FxI(10) + FxSinTurn((uint32_t)now << 20) * 3, hov));
    }
    return FxMul(FX(0.38), s) + FxMul(FX(0.12), hov);
}

// A soft see-through shadow pool: dark in the middle, fading out to the edge.
// One small cached 64x32 sprite, stretched and drawn half-transparent like a
// Saturn VDP1 shadow sprite.
void DrawSoftShadow(HDC hdc, int cx, int cy, int rx, int ry, int alpha) {
    enum { SW = 64, SH = 32 };
    static HDC sdc; static HBITMAP sbm;
    if (rx < 2 || ry < 1 || alpha <= 0) return;
    if (!sdc) {
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), SW, -SH, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
        void *bits = NULL; sbm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!sbm || !bits) return;
        unsigned char *px = (unsigned char *)bits;
        for (int j = 0; j < SH; j++) for (int i = 0; i < SW; i++, px += 4) {
            fx dx = FxI(2 * i - SW + 1) / SW, dy = FxI(2 * j - SH + 1) / SH, d2 = FxMul(dx, dx) + FxMul(dy, dy);
            fx a = d2 < FX(1.0) ? FX(1.0) - d2 : FX(0.0);
            px[0] = px[1] = px[2] = 0; px[3] = (unsigned char)FxTrunc(FxMul(a, FX(255.0)));
        }
        sdc = CreateCompatibleDC(hdc); SelectObject(sdc, sbm);
    }
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, (BYTE)(alpha > 255 ? 255 : alpha), AC_SRC_ALPHA };
    AlphaBlend(hdc, cx - rx, cy - ry, 2 * rx, 2 * ry, sdc, 0, 0, SW, SH, bf);
}
