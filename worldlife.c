#include "game.h"
#include "render_world.h"
#include "worldgen.h"
#include "farming.h"
#include "worldlife.h"

// Everything is rebuilt per screen from the screen's own hash, so the
// screen's rand() sequence and the save file are untouched.
#define MAX_PROPS 4
#define MAX_BRIDGES 2
#define MAX_BEASTS 8
#define MAX_ARCHES 2

typedef struct { int x, y, kind; } WorldProp;
typedef struct { fx x, y, tx, ty; int kind, timer, active, face, flee; } Beast;

static WorldProp props[MAX_PROPS];
static int prop_n;
static int bridge_row[MAX_BRIDGES], bridge_c0[MAX_BRIDGES], bridge_c1[MAX_BRIDGES], bridge_n;
static Beast beasts[MAX_BEASTS];
static int arch_row[MAX_ARCHES], arch_c0[MAX_ARCHES], arch_c1[MAX_ARCHES], arch_elven[MAX_ARCHES], arch_n;
static unsigned life_seed;
static int howled;

static unsigned LifeRand(void) { life_seed = life_seed * 1103515245u + 12345u; return (life_seed >> 16) & 0x7FFF; }

static int OpenTile(int c, int r) {
    if (c < 3 || r < 3 || c >= MAP_SIZE - 3 || r >= MAP_SIZE - 3) return 0;
    int t = VISUAL_MAP[r][c];
    return (t != 1 || LooseRockAt(c, r)) && t != 12 && !VillageBlocksAt(c, r) && !HighwayAt(c, r); // worn paths come and go, so they never move a ruin
}

// Nearest spot to (cx, cy) whose 3x3 block is open ground; trees there are cleared.
static int FindClearing(int cx, int cy, int *ox, int *oy) {
    for (int d = 0; d < 12; d++)
        for (int r = cy - d; r <= cy + d; r++)
            for (int c = cx - d; c <= cx + d; c++) {
                if (abs(r - cy) != d && abs(c - cx) != d) continue;
                int ok = 1;
                for (int j = -1; j <= 1 && ok; j++)
                    for (int i = -1; i <= 1 && ok; i++) ok = OpenTile(c + i, r + j);
                for (int k = 0; k < prop_n && ok; k++) ok = abs(props[k].x - c) > 4 || abs(props[k].y - r) > 4;
                if (!ok) continue;
                for (int j = -1; j <= 1; j++)
                    for (int i = -1; i <= 1; i++)
                        if (VISUAL_MAP[r + j][c + i] == 11 || (VISUAL_MAP[r + j][c + i] == 1 && LooseRockAt(c + i, r + j))) VISUAL_MAP[r + j][c + i] = 0;
                *ox = c; *oy = r;
                return 1;
            }
    return 0;
}

static void AddProp(int kind, int cx, int cy) {
    int x, y;
    if (prop_n < MAX_PROPS && FindClearing(cx, cy, &x, &y)) { props[prop_n].x = x; props[prop_n].y = y; props[prop_n].kind = kind; prop_n++; }
    else return;
    if (kind == PROP_SHACK) // a yard round the ruin, so no tree grows through its walls
        for (int r = y - 2; r <= y + 3; r++)
            for (int c = x - 2; c <= x + 3; c++)
                if (r >= 0 && r < MAP_SIZE && c >= 0 && c < MAP_SIZE && VISUAL_MAP[r][c] == 11) VISUAL_MAP[r][c] = 0;
}

static void AddBridge(int row) {
    int c0 = -1, c1 = -1;
    for (int c = 0; c < MAP_SIZE; c++) if (VISUAL_MAP[row][c] == 12) { if (c0 < 0) c0 = c; c1 = c; }
    if (c0 <= 0 || c1 >= MAP_SIZE - 1 || c1 - c0 > 12 || bridge_n >= MAX_BRIDGES) return;
    for (int c = c0 - 2; c <= c1 + 2; c++) // clear the approaches
        if (c >= 0 && c < MAP_SIZE && VISUAL_MAP[row][c] == 11) VISUAL_MAP[row][c] = 0;
    bridge_row[bridge_n] = row; bridge_c0[bridge_n] = c0; bridge_c1[bridge_n] = c1; bridge_n++;
}

// A stone arch along a row: pillars at cc - 3 and cc + 3 and a 5-tile way under
// it, with the ground round it cleared of rocks and trees.
static void AddArch(int row, int cc, int elven) {
    int c0 = cc - 3, c1 = cc + 3;
    if (arch_n >= MAX_ARCHES || row < 6 || row > MAP_SIZE - 8 || c0 < 4 || c1 > MAP_SIZE - 5) return;
    for (int r = row - 3; r <= row + 4; r++) for (int c = c0 - 1; c <= c1 + 1; c++) if (VISUAL_MAP[r][c] == 12) return;
    for (int r = row - 3; r <= row + 4; r++) for (int c = c0 - 1; c <= c1 + 1; c++) if (VISUAL_MAP[r][c] == 1 || VISUAL_MAP[r][c] == 11 || VISUAL_MAP[r][c] == 3) VISUAL_MAP[r][c] = 0;
    arch_row[arch_n] = row; arch_c0[arch_n] = c0; arch_c1[arch_n] = c1; arch_elven[arch_n] = elven; arch_n++;
}

static void AddHerd(int kind, int n) {
    int cx, cy, start = 0;
    while (start < MAX_BEASTS && beasts[start].active) start++;
    if (start >= MAX_BEASTS || !FindClearing(8 + (int)(LifeRand() % (MAP_SIZE - 16)), 8 + (int)(LifeRand() % (MAP_SIZE - 16)), &cx, &cy)) return;
    for (int i = start; i < start + n && i < MAX_BEASTS; i++) {
        Beast *b = &beasts[i];
        b->kind = kind; b->active = 1; b->flee = 0;
        b->x = FxI(cx) + FX(0.5) + FxI((int)(LifeRand() % 3) - 1); b->y = FxI(cy) + FX(0.5) + FxI((int)(LifeRand() % 3) - 1); // inside the open 3x3
        b->tx = b->x; b->ty = b->y; b->timer = (int)(LifeRand() % 120); b->face = LifeRand() & 1 ? 1 : -1;
    }
}

void SpawnWorldLife(void) {
    prop_n = 0; bridge_n = 0; arch_n = 0; howled = 0;
    for (int i = 0; i < MAX_BEASTS; i++) beasts[i].active = 0;
    life_seed = (unsigned)current_screen_index * 2654435761u + 4099u;
    if (in_cave || current_biome == BIOME_CAVE || current_biome == BIOME_CASTLE || current_screen_index >= 20000) return;
    int h, m; GetGameClock(&h, &m);
    int night = h >= 21 || h < 6;
    int site = WorldSiteAt(screen_grid_x, screen_grid_y), road = WorldRoadBits(screen_grid_x, screen_grid_y);
    if (current_biome == BIOME_RIVER) { AddBridge(MAP_SIZE / 3 + (int)(LifeRand() % 6)); AddBridge(2 * MAP_SIZE / 3 + (int)(LifeRand() % 6)); }
    if (site == SITE_ELF || site == SITE_DWARF_TOWN) AddArch(27 + MAP_MID, 15 + MAP_MID, site == SITE_ELF); // over the way into the village
    else if (current_biome == BIOME_MOUNTAIN && site == SITE_NONE && !MountainIsPeak(current_screen_index) && LifeRand() % 2)
        AddArch(22 + (int)(LifeRand() % 20), 20 + (int)(LifeRand() % 24), 0); // a stone bridge over the pass
    if (current_biome == BIOME_OCEAN || (current_biome == BIOME_LAKE && LifeRand() % 2)) return;
    if (site == SITE_NONE) {
        if (LifeRand() % 4 == 0) AddProp(LifeRand() % 2 ? PROP_WELL : PROP_SHACK, 10 + (int)(LifeRand() % (MAP_SIZE - 20)), 10 + (int)(LifeRand() % (MAP_SIZE - 20)));
        if (road && LifeRand() % 3 == 0) AddProp(PROP_CART, MAP_SIZE / 2 + 3, MAP_SIZE / 2 + 3 + (int)(LifeRand() % 10)); // bandits struck on the road
    } else if (site == SITE_VILLAGE) {
        AddProp(PROP_WELL, MAP_SIZE / 2 - 14, MAP_SIZE / 2 + 12);
        if (LifeRand() % 3 == 0) AddProp(PROP_CART, MAP_SIZE / 2 + 14, MAP_SIZE / 2 - 12); // a raid's leftovers
    }
    switch (current_biome) {
    case BIOME_PRAIRIE: case BIOME_GRASSLANDS:
        if (LifeRand() % 2) AddHerd(BEAST_COW, 3 + (int)(LifeRand() % 2));
        if (LifeRand() % 3 == 0) AddHerd(BEAST_HORSE, 2 + (int)(LifeRand() % 2));
        if (night && LifeRand() % 3 == 0) AddHerd(BEAST_WOLF, 2);
        if (LifeRand() % 4 == 0) AddHerd(BEAST_FOX, 1);
        if (LifeRand() % (night ? 2 : 4) == 0) AddHerd(BEAST_COYOTE, 2);
        break;
    case BIOME_DESERT:
        if (LifeRand() % (night ? 2 : 4) == 0) AddHerd(BEAST_COYOTE, 2);
        break;
    case BIOME_FOREST: case BIOME_TUNDRA: case BIOME_MOUNTAIN:
        if (LifeRand() % (night ? 2 : 3) == 0) AddHerd(BEAST_WOLF, 2 + (int)(LifeRand() % 2));
        if (current_biome == BIOME_FOREST && LifeRand() % 3 == 0) AddHerd(BEAST_FOX, 1);
        break;
    case BIOME_OASIS: case BIOME_BEACH:
        if (LifeRand() % 3 == 0) AddHerd(BEAST_HORSE, 2);
        break;
    default: break;
    }
    if (site == SITE_VILLAGE && !night) AddHerd(BEAST_COW, 2);
}

int BridgeAt(int x, int y) {
    for (int i = 0; i < bridge_n; i++)
        if (y == bridge_row[i] && x >= bridge_c0[i] - 1 && x <= bridge_c1[i] + 1) return 1;
    return 0;
}

int LandmarkBlocksAt(int x, int y) {
    for (int i = 0; i < arch_n; i++) if (y == arch_row[i] && (x == arch_c0[i] || x == arch_c1[i])) return 1; // arch pillars
    for (int i = 0; i < prop_n; i++) {
        int w = props[i].kind == PROP_SHACK ? 1 : 0; // shacks fill 2x2 tiles
        if (x >= props[i].x && x <= props[i].x + w && y >= props[i].y && y <= props[i].y + w) return 1;
    }
    return 0;
}

static int BeastCanWalk(fx x, fx y) {
    int c = FxTrunc(x), r = FxTrunc(y);
    if (c < 2 || r < 2 || c >= MAP_SIZE - 2 || r >= MAP_SIZE - 2) return 0;
    int t = VISUAL_MAP[r][c];
    return t != 1 && t != 11 && (t != 12 || BridgeAt(c, r)) && !LandmarkBlocksAt(c, r) && !VillageBlocksAt(c, r);
}

// Cattle graze and shuffle off, wild horses gallop away when you get close,
// wolves trot as a pack after their leader and keep their distance.
void UpdateWildlife(void) {
    int leader = -1, h, m; GetGameClock(&h, &m);
    for (int i = 0; i < MAX_BEASTS; i++) {
        Beast *b = &beasts[i];
        if (!b->active) continue;
        if (b->kind == BEAST_WOLF && leader < 0) leader = i;
        fx dx = b->x - player_x, dy = b->y - player_y, d = FxAbs(dx) + FxAbs(dy);
        fx scare = b->kind == BEAST_COW ? FX(1.5) : b->kind == BEAST_HORSE ? FX(3.5) : FX(4.5);
        if (inside_home < 0 && d < scare && !b->flee) { // run directly away
            b->flee = b->kind == BEAST_COW ? 30 : 70;
            b->tx = b->x + (dx > 0 ? FX(4.0) : -FX(4.0)); b->ty = b->y + (dy > 0 ? FX(4.0) : -FX(4.0));
        }
        if (--b->timer <= 0 && !b->flee) {
            b->timer = 90 + (int)(LifeRand() % 150);
            fx ax = b->x, ay = b->y;
            if (b->kind == BEAST_WOLF && leader >= 0 && leader != i) { ax = beasts[leader].x; ay = beasts[leader].y; }
            fx range = b->kind == BEAST_COW ? FX(2.0) : FX(4.0);
            b->tx = ax + FxMul(range, FxI((int)(LifeRand() % 9) - 4)) / 4;
            b->ty = ay + FxMul(range, FxI((int)(LifeRand() % 9) - 4)) / 4;
        }
        fx speed = b->flee ? (b->kind == BEAST_COW ? FX(0.03) : FX(0.09)) : b->kind == BEAST_COW ? FX(0.008) : b->kind == BEAST_HORSE ? FX(0.014) : FX(0.025);
        if (b->flee) b->flee--;
        fx mx = b->tx - b->x, my = b->ty - b->y;
        if (FxAbs(mx) + FxAbs(my) < FX(0.1)) continue;
        fx sx = mx > speed ? speed : mx < -speed ? -speed : mx, sy = my > speed ? speed : my < -speed ? -speed : my;
        if (BeastCanWalk(b->x + sx, b->y)) b->x += sx; else b->tx = b->x;
        if (BeastCanWalk(b->x, b->y + sy)) b->y += sy; else b->ty = b->y;
        if (sx - sy > FX(0.002)) b->face = 1; else if (sy - sx > FX(0.002)) b->face = -1; // screen direction
    }
    if (leader >= 0 && !howled && (h >= 21 || h < 6) && LifeRand() % 600 == 0) {
        strcpy(arpg_action_log, "NATURE: A wolf howls somewhere nearby.");
        howled = 1;
    }
}

int WorldPropInfo(int i, fx *x, fx *y, int *kind) {
    if (i < 0 || i >= prop_n) return 0;
    fx half = props[i].kind == PROP_SHACK ? FX(1.0) : FX(0.5);
    *x = FxI(props[i].x) + half; *y = FxI(props[i].y) + half; *kind = props[i].kind;
    return 1;
}

int WorldPropTile(int i, int *x, int *y, int *kind) {
    if (i < 0 || i >= prop_n) return 0;
    *x = props[i].x; *y = props[i].y; *kind = props[i].kind;
    return 1;
}

// 0 ruin, 1 a third rebuilt, 2 two thirds, 3 finished (see build.c).
int WorldPropStage(int i) {
    if (i < 0 || i >= prop_n || props[i].kind == PROP_CART) return 0;
    int pct = BuildRepairPct(props[i].x, props[i].y, props[i].kind);
    return pct >= 100 ? 3 : pct >= 67 ? 2 : pct >= 34 ? 1 : 0;
}

int WorldBeastInfo(int i, fx *x, fx *y, int *kind, int *face) {
    for (int k = 0; k < MAX_BEASTS; k++)
        if (beasts[k].active && i-- == 0) { *x = beasts[k].x; *y = beasts[k].y; *kind = beasts[k].kind; *face = beasts[k].face; return 1; }
    return 0;
}

int WorldBridgeInfo(int i, int *row, int *c0, int *c1) {
    if (i < 0 || i >= bridge_n) return 0;
    *row = bridge_row[i]; *c0 = bridge_c0[i]; *c1 = bridge_c1[i];
    return 1;
}

// ---- top-down drawing ----
static void Poly(HDC hdc, POINT *p, int n, COLORREF fill) {
    HBRUSH b = CreateSolidBrush(fill); HPEN pen = InkPen(RGB(30, 22, 15));
    HGDIOBJ ob = SelectObject(hdc, b), op = SelectObject(hdc, pen);
    Polygon(hdc, p, n);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(b); DeleteObject(pen);
}
static void Ell(HDC hdc, int x0, int y0, int x1, int y1, COLORREF fill) {
    HBRUSH b = CreateSolidBrush(fill); HPEN pen = InkPen(RGB(30, 22, 15));
    HGDIOBJ ob = SelectObject(hdc, b), op = SelectObject(hdc, pen);
    Ellipse(hdc, x0, y0, x1, y1);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(b); DeleteObject(pen);
}
static void Line(HDC hdc, int x0, int y0, int x1, int y1, COLORREF col, int w) {
    HPEN pen = CreatePen(PS_SOLID, w, col); HGDIOBJ op = SelectObject(hdc, pen);
    MoveToEx(hdc, x0, y0, NULL); LineTo(hdc, x1, y1);
    SelectObject(hdc, op); DeleteObject(pen);
}
static POINT Lerp(POINT a, POINT b, int num, int den) { POINT p = { a.x + (b.x - a.x) * num / den, a.y + (b.y - a.y) * num / den }; return p; }

// A plank deck across the middle of the tile, with a rail on each side.
void DrawBridgeTile(HDC hdc, int c, int r) {
    POINT q[4]; TileCorners(c, r, q);
    POINT a = Lerp(q[0], q[3], 1, 5), b = Lerp(q[1], q[2], 1, 5), cc = Lerp(q[1], q[2], 4, 5), d = Lerp(q[0], q[3], 4, 5);
    POINT deck[4] = { a, b, cc, d };
    Poly(hdc, deck, 4, RGB(150, 108, 66));
    for (int k = 1; k < 4; k++) { POINT u = Lerp(a, b, k, 4), v = Lerp(d, cc, k, 4); Line(hdc, u.x, u.y, v.x, v.y, RGB(95, 65, 40), 1); }
    int lift = 7;
    Line(hdc, a.x, a.y, a.x, a.y - lift, RGB(80, 55, 35), 2); Line(hdc, d.x, d.y, d.x, d.y - lift, RGB(80, 55, 35), 2);
    Line(hdc, a.x, a.y - lift, b.x, b.y - lift, RGB(110, 75, 45), 2);
    Line(hdc, d.x, d.y - lift, cc.x, cc.y - lift, RGB(110, 75, 45), 2);
}

// A tumbledown stone well, its roof long gone. Half rebuilt: both posts, crossbar and
// bucket; finished: a little roof and clear water.
static void DrawWell(HDC hdc, int x, int y, int pct) {
    COLORREF wood = RGB(100, 70, 42);
    Ell(hdc, x - 16, y - 8, x + 16, y + 10, RGB(125, 125, 120));
    Ell(hdc, x - 11, y - 5, x + 11, y + 6, pct >= 100 ? RGB(40, 70, 95) : RGB(25, 35, 45));
    for (int k = 0; k < 5; k++) { int sx = x - 14 + k * 7; Ell(hdc, sx - 3, y + 4 - (k & 1) * 2, sx + 4, y + 9 - (k & 1) * 2, RGB(150, 148, 140)); }
    if (pct > 0 && pct < 100) for (int k = 0; k < 3; k++) Ell(hdc, x + 18 + k * 5, y + 8 - (k & 1) * 3, x + 24 + k * 5, y + 13 - (k & 1) * 3, RGB(176, 172, 160)); // fresh stones
    if (pct >= 50) {
        Line(hdc, x - 14, y, x - 14, y - 28, wood, 3); Line(hdc, x + 14, y + 2, x + 14, y - 26, wood, 3);
        Line(hdc, x - 16, y - 26, x + 16, y - 24, wood, 2);
        Line(hdc, x, y - 25, x, y - 9, RGB(170, 150, 110), 1);
        POINT bucket[4] = { { x - 4, y - 10 }, { x + 4, y - 10 }, { x + 3, y - 3 }, { x - 3, y - 3 } };
        Poly(hdc, bucket, 4, RGB(120, 84, 50));
        if (pct >= 100) {
            POINT ra[4] = { { x - 20, y - 26 }, { x, y - 40 }, { x + 4, y - 37 }, { x - 15, y - 22 } };
            POINT rb[4] = { { x, y - 40 }, { x + 20, y - 24 }, { x + 23, y - 21 }, { x + 4, y - 37 } };
            Poly(hdc, ra, 4, RGB(128, 98, 72)); Poly(hdc, rb, 4, RGB(104, 80, 60));
        }
        return;
    }
    Line(hdc, x - 14, y, x - 15, y - 26, RGB(100, 70, 42), 3);  // one post still stands
    Line(hdc, x + 13, y + 2, x + 22, y - 10, RGB(100, 70, 42), 3); // the other leans
    Line(hdc, x - 15, y - 26, x - 2, y - 18, RGB(100, 70, 42), 2);  // a snapped crossbar
    Ell(hdc, x + 18, y + 8, x + 26, y + 13, RGB(130, 130, 125));     // a fallen stone
}

static POINT Up(POINT p, int h) { p.y -= h; return p; }
// A log cabin gone to ruin: gable end still standing with its chimney, the far half
// of the roof caved in to bare rafters, the side wall broken down, roofing in the grass.
// Rebuilding: a third in, the near wall is whole; two thirds, the roof is closed and the
// debris cleared; finished, the door is hung, the window lit and the chimney smokes.
static void DrawShack(HDC hdc, int x, int y, int pct) {
    int walls = pct >= 34, roofed = pct >= 67, done = pct >= 100;
    const int h = 26, rise = 20;
    COLORREF logl = RGB(134, 100, 64), logd = RGB(96, 70, 45), seam = RGB(68, 48, 30), plank = RGB(100, 82, 66);
    COLORREF roofl = RGB(122, 102, 84), roofd = RGB(88, 72, 60), dark = RGB(46, 34, 24), stone = RGB(132, 128, 120), stoned = RGB(98, 94, 88);
    POINT W = { x - 44, y }, S = { x, y + 22 }, E = { x + 44, y }, N = { x, y - 22 };
    POINT A = Lerp(W, S, 1, 2), B = Lerp(N, E, 1, 2), M = Lerp(A, B, 9, 20), SM = Lerp(S, E, 9, 20);
    POINT floor[4] = { W, S, E, N }; Poly(hdc, floor, 4, RGB(70, 54, 38));
    POINT ch = Lerp(W, N, 1, 2); // stone chimney on the back gable
    POINT chl[4] = { { ch.x - 7, ch.y + 3 }, { ch.x, ch.y + 6 }, { ch.x, ch.y - h - rise - 8 }, { ch.x - 7, ch.y - h - rise - 11 } };
    POINT chr[4] = { { ch.x, ch.y + 6 }, { ch.x + 7, ch.y + 3 }, { ch.x + 7, ch.y - h - rise - 13 }, { ch.x, ch.y - h - rise - 8 } };
    Poly(hdc, chl, 4, stone); Poly(hdc, chr, 4, stoned);
    for (int k = 1; k < 5; k++) Line(hdc, ch.x - 6, ch.y - k * 11 + 3, ch.x + 6, ch.y - k * 11 + 2, RGB(80, 76, 70), 1);
    POINT back[4] = { Up(A, h + rise), Up(B, h + rise), Up(N, h - 2), Up(W, h - 2) }; // far slope, whole
    Poly(hdc, back, 4, roofd);
    for (int k = 1; k < 6; k++) { POINT p = Lerp(back[0], back[1], k, 6), q = Lerp(back[3], back[2], k, 6); Line(hdc, p.x, p.y, q.x, q.y, RGB(72, 58, 48), 1); }
    POINT inner[4] = { Up(M, h + rise), Up(B, h + rise), Up(E, h), Up(SM, h) }; // through the hole: the shadowed far wall
    if (!roofed) Poly(hdc, inner, 4, dark);
    if (walls) {
        POINT side[4] = { S, E, Up(E, h), Up(S, h) };
        Poly(hdc, side, 4, logd);
        for (int k = 0; k < 4; k++) { POINT p = Up(S, 6 + k * 5), q = Up(E, 6 + k * 5); Line(hdc, p.x, p.y, q.x, q.y, seam, 1); }
    } else {
    POINT side[6] = { S, E, Up(E, 6), Up(Lerp(S, E, 2, 3), 11), Up(Lerp(S, E, 1, 3), 21), Up(S, h) }; // near wall, broken down
    Poly(hdc, side, 6, logd);
    static const int course_end[4] = { 6, 5, 3, 2 }; // sixths of the wall each log course still spans
    for (int k = 0; k < 4; k++) { POINT p = Up(S, 6 + k * 5), q = Up(Lerp(S, E, course_end[k], 6), 6 + k * 5); Line(hdc, p.x, p.y, q.x, q.y, seam, 1); }
    }
    POINT door[4] = { Lerp(S, E, 1, 8), Lerp(S, E, 2, 7), Up(Lerp(S, E, 2, 7), 19), Up(Lerp(S, E, 1, 8), 19) };
    Poly(hdc, door, 4, done ? RGB(118, 82, 48) : RGB(28, 22, 16));
    POINT gable[5] = { W, S, Up(S, h), Up(A, h + rise), Up(W, h) }; // the gable end, still whole
    Poly(hdc, gable, 5, logl);
    for (int z = 5; z < h; z += 5) { POINT p = Up(W, z), q = Up(S, z); Line(hdc, p.x, p.y, q.x, q.y, seam, 1); }
    POINT win[4] = { Up(Lerp(W, S, 3, 8), 10), Up(Lerp(W, S, 5, 8), 10), Up(Lerp(W, S, 5, 8), 20), Up(Lerp(W, S, 3, 8), 20) };
    Poly(hdc, win, 4, done ? RGB(240, 196, 110) : RGB(28, 22, 16));
    if (!done) Line(hdc, win[1].x, win[1].y, win[1].x + 6, win[1].y + 8, logd, 2); // a shutter hanging off one hinge
    POINT eS = { S.x + 3, S.y - h + 4 }, eSM = { SM.x + 3, SM.y - h + 4 };
    if (roofed) { // the near slope closed over, ridge whole
        POINT eE = { E.x + 3, E.y - h + 4 }, full[4] = { Up(A, h + rise + 1), Up(B, h + rise + 1), eE, eS };
        Poly(hdc, full, 4, roofl);
        for (int k = 1; k < 6; k++) { POINT p = Lerp(full[0], full[1], k, 6), q = Lerp(eS, eE, k, 6); Line(hdc, p.x, p.y, q.x, q.y, plank, 1); }
        Line(hdc, full[0].x, full[0].y, full[1].x, full[1].y, seam, 2);
        if (!done) { for (int k = 0; k < 3; k++) Line(hdc, E.x + 6, E.y + 8 + k * 4, E.x + 26, E.y + 2 + k * 4, k & 1 ? RGB(150, 110, 70) : RGB(176, 134, 86), 3); } // fresh logs
        else for (int k = 0; k < 3; k++) Ell(hdc, ch.x - 5 + k * 4, ch.y - h - rise - 22 - k * 9, ch.x + 3 + k * 5, ch.y - h - rise - 15 - k * 9, RGB(170, 170, 175)); // smoke
        return;
    }
    if (walls) for (int k = 0; k < 3; k++) Line(hdc, E.x + 6, E.y + 8 + k * 4, E.x + 26, E.y + 2 + k * 4, k & 1 ? RGB(150, 110, 70) : RGB(176, 134, 86), 3);
    POINT front[5] = { Up(A, h + rise + 1), Up(M, h + rise + 1), { eSM.x - 4, eSM.y - 3 }, eSM, eS }; // near slope: the gable half
    Poly(hdc, front, 5, roofl);
    for (int k = 1; k < 5; k++) { POINT p = Lerp(front[0], front[1], k, 5), q = Lerp(eS, eSM, k, 5); Line(hdc, p.x, p.y, q.x, q.y, plank, 1); }
    for (int k = 1; k < 3; k++) { POINT p = Up(Lerp(M, B, k, 3), h + rise), q = Up(Lerp(SM, E, k, 3), h + (k == 2 ? 6 : 0)); Line(hdc, p.x, p.y, q.x, q.y, logd, 2); } // bare rafters
    POINT r0 = Up(A, h + rise + 1), r1 = Up(Lerp(A, B, 3, 4), h + rise);
    Line(hdc, r0.x, r0.y, r1.x, r1.y, seam, 2); // ridge beam, snapped
    POINT fall[4] = { { E.x - 4, E.y + 10 }, { E.x + 20, E.y }, { E.x + 30, E.y + 12 }, { E.x + 6, E.y + 23 } }; // the fallen roof
    Poly(hdc, fall, 4, roofl);
    for (int k = 1; k < 4; k++) { POINT p = Lerp(fall[0], fall[1], k, 4), q = Lerp(fall[3], fall[2], k, 4); Line(hdc, p.x, p.y, q.x, q.y, plank, 1); }
    Line(hdc, W.x - 8, W.y + 10, W.x + 10, W.y + 19, logl, 3); Line(hdc, S.x + 6, S.y + 6, S.x + 22, S.y + 4, logd, 3); // loose logs
}

static void DrawWreckedCart(HDC hdc, int x, int y) { // a cart the bandits tipped and stripped
    COLORREF wood = RGB(135, 95, 55), dark = RGB(85, 58, 35);
    POINT bed[4] = { { x - 22, y - 2 }, { x + 10, y - 16 }, { x + 24, y - 6 }, { x - 8, y + 8 } };
    Poly(hdc, bed, 4, wood);
    for (int k = 1; k < 4; k++) { POINT u = Lerp(bed[0], bed[1], k, 4), v = Lerp(bed[3], bed[2], k, 4); Line(hdc, u.x, u.y, v.x, v.y, dark, 1); }
    Line(hdc, x - 22, y - 2, x - 40, y + 6, dark, 3); // the broken shaft
    Ell(hdc, x - 14, y + 2, x - 2, y + 16, dark);      // the wheel still on
    Ell(hdc, x - 11, y + 5, x - 5, y + 13, wood);
    Ell(hdc, x + 18, y + 10, x + 38, y + 18, dark);    // the other lies in the grass
    Line(hdc, x + 28, y + 10, x + 28, y + 18, wood, 1); Line(hdc, x + 18, y + 14, x + 38, y + 14, wood, 1);
    POINT crate[4] = { { x - 32, y + 14 }, { x - 22, y + 12 }, { x - 20, y + 20 }, { x - 30, y + 22 } };
    Poly(hdc, crate, 4, RGB(160, 120, 70));
    Ell(hdc, x + 2, y + 16, x + 14, y + 24, RGB(200, 185, 140)); // a slashed sack
}

void DrawLandmarkAtTile(HDC hdc, int c, int r, int sx, int sy) {
    for (int i = 0; i < prop_n; i++) {
        if (props[i].x != c || props[i].y != r) continue;
        int cx = sx, cy = sy + TILE_HEIGHT / 2;
        if (props[i].kind == PROP_SHACK) cy += TILE_HEIGHT / 2; // centred on its 2x2 block
        int pct = props[i].kind == PROP_CART ? 0 : BuildRepairPct(props[i].x, props[i].y, props[i].kind);
        if (props[i].kind == PROP_WELL) DrawWell(hdc, cx, cy, pct);
        else if (props[i].kind == PROP_SHACK) DrawShack(hdc, cx, cy, pct);
        else DrawWreckedCart(hdc, cx, cy);
    }
}

void DrawWildlife(HDC hdc) {
    if (inside_home >= 0) return;
    DWORD now = GetTickCount();
    for (int i = 0; i < MAX_BEASTS; i++) {
        Beast *b = &beasts[i];
        if (!b->active) continue;
        int x, y, f = b->face; GetIsoCoords(b->x, b->y, &x, &y);
        if (x < -60 || x > WINDOW_WIDTH + 60 || y < -60 || y > WINDOW_HEIGHT + 60) continue;
        int moving = FxAbs(b->tx - b->x) + FxAbs(b->ty - b->y) > FX(0.1);
        int step = moving ? (int)((now / (b->flee ? 60 : 140) + i) % 2) * 2 - 1 : 0;
        if (b->kind == BEAST_COW) {
            DrawSoftShadow(hdc, x, y, 16, 5, 70);
            COLORREF hide = RGB(238, 234, 226), ink = RGB(30, 28, 26);
            for (int k = 0; k < 4; k++) { int lx = x + (k < 2 ? -9 : 7) + (k & 1) * 3; Line(hdc, lx, y - 8, lx + (k & 1 ? step : -step), y, ink, 2); }
            Ell(hdc, x - 14, y - 20, x + 14, y - 7, hide);
            Ell(hdc, x - 8 * f - 4, y - 18, x - 8 * f + 4, y - 12, ink); Ell(hdc, x + 3 * f - 3, y - 15, x + 3 * f + 3, y - 9, ink);
            Ell(hdc, x + 13 * f - 5, y - 22, x + 13 * f + 5, y - 12, hide);           // head
            Ell(hdc, x + 14 * f - 1, y - 20, x + 14 * f + 2, y - 17, ink);             // eye
            Ell(hdc, x + 16 * f - 3, y - 17, x + 16 * f + 3, y - 12, RGB(220, 160, 150)); // muzzle
            Line(hdc, x + 11 * f, y - 22, x + 9 * f, y - 26, RGB(220, 210, 180), 1); Line(hdc, x + 15 * f, y - 22, x + 17 * f, y - 26, RGB(220, 210, 180), 1);
            Line(hdc, x - 14 * f, y - 16, x - 16 * f, y - 8, ink, 1); // tail
        } else if (b->kind == BEAST_HORSE) {
            static const COLORREF coat[3] = { RGB(120, 76, 42), RGB(165, 95, 50), RGB(150, 145, 140) };
            COLORREF hide = coat[i % 3], mane = RGB(45, 32, 22);
            DrawSoftShadow(hdc, x, y, 18, 5, 70);
            for (int k = 0; k < 4; k++) { int lx = x + (k < 2 ? -11 : 9) + (k & 1) * 3; Line(hdc, lx, y - 12, lx + (k & 1 ? step : -step) * 2, y, mane, 2); }
            Ell(hdc, x - 15, y - 26, x + 15, y - 12, hide);
            POINT neck[4] = { { x + 8 * f, y - 22 }, { x + 14 * f, y - 36 }, { x + 19 * f, y - 33 }, { x + 15 * f, y - 18 } };
            Poly(hdc, neck, 4, hide);
            POINT head[4] = { { x + 13 * f, y - 38 }, { x + 26 * f, y - 30 }, { x + 24 * f, y - 26 }, { x + 15 * f, y - 31 } };
            Poly(hdc, head, 4, hide);
            Ell(hdc, x + 18 * f - 1, y - 34, x + 18 * f + 2, y - 31, mane); // eye
            Line(hdc, x + 9 * f, y - 24, x + 14 * f, y - 37, mane, 2);  // mane
            Line(hdc, x - 15 * f, y - 22, x - 19 * f, y - 10, mane, 3); // tail
        } else { // wolf, fox or coyote: one shape, swapped palettes
            int fox = b->kind == BEAST_FOX, coy = b->kind == BEAST_COYOTE;
            COLORREF fur = fox ? RGB(168, 94, 50) : coy ? RGB(146, 132, 108) : RGB(118, 118, 124), dark = fox ? RGB(64, 40, 30) : coy ? RGB(86, 74, 60) : RGB(60, 60, 66);
            COLORREF eye = fox ? RGB(52, 36, 24) : coy ? RGB(186, 150, 70) : RGB(230, 180, 40);
            DrawSoftShadow(hdc, x, y, 13, 4, 70);
            for (int k = 0; k < 4; k++) { int lx = x + (k < 2 ? -8 : 6) + (k & 1) * 2; Line(hdc, lx, y - 7, lx + (k & 1 ? step : -step) * 2, y, dark, 2); }
            Ell(hdc, x - 11, y - 15, x + 11, y - 6, fur);
            POINT head[3] = { { x + 8 * f, y - 18 }, { x + 20 * f, y - 12 }, { x + 9 * f, y - 9 } };
            Poly(hdc, head, 3, fur);
            Ell(hdc, x + 12 * f, y - 15, x + 12 * f + 2, y - 13, eye); // a small eye
            POINT ear[3] = { { x + 9 * f, y - 17 }, { x + 10 * f, y - 23 }, { x + 13 * f, y - 16 } };
            Poly(hdc, ear, 3, dark);
            if (fox) { // a full brush of a tail with a white tip
                POINT tail[4] = { { x - 10 * f, y - 13 }, { x - 17 * f, y - 15 }, { x - 23 * f, y - 9 }, { x - 12 * f, y - 8 } };
                Poly(hdc, tail, 4, fur); Ell(hdc, x - 25 * f - 2, y - 12, x - 21 * f + 2, y - 7, RGB(232, 226, 214));
            } else Line(hdc, x - 10 * f, y - 12, x - 19 * f, y - 7, fur, coy ? 4 : 3); // tail held low
        }
    }
}

// Stone arch bridges: a deck on two pillars, high enough to walk under. They
// span mountain passes, a dwarf village has one over its way in, and an elven
// village in the forest a pale one.
// The deck is drawn after everything on the ground, so whatever passes under
// it, the hero included, goes into its shade and behind it.
static int Overpass(int i, int *row, int *c0, int *c1, int *elven) {
    if (i < 0 || i >= arch_n) return 0;
    *row = arch_row[i]; *c0 = arch_c0[i]; *c1 = arch_c1[i]; *elven = arch_elven[i];
    return 1;
}

static POINT Flat(fx x, fx y, int h, int ref) { // a point on a level deck, ignoring the rolling ground
    POINT p = { FxTrunc((x - y) * (TILE_WIDTH / 2)) - cam_x + WINDOW_WIDTH / 2, FxTrunc((x + y) * (TILE_HEIGHT / 2)) - cam_y + WINDOW_HEIGHT / 2 - ref - h };
    return p;
}

void DrawOverpasses(HDC hdc) {
    if (in_cave || inside_home >= 0) return;
    int row, c0, c1, elf;
    for (int i = 0; Overpass(i, &row, &c0, &c1, &elf); i++) {
        const int H = 60, T = 12;
        int ref = HillAt(FxI(c0 + c1 + 1) / 2, FxI(row) + FX(0.5));
        COLORREF top = elf ? RGB(214, 216, 204) : RGB(160, 154, 144), front = elf ? RGB(192, 194, 182) : RGB(124, 118, 110);
        COLORREF side = elf ? RGB(160, 164, 152) : RGB(96, 92, 86), trim = elf ? RGB(84, 150, 132) : RGB(176, 170, 160);
        fx R = FxI(row), R1 = FxI(row + 1), X0 = FxI(c0), X1 = FxI(c1 + 1);
        for (int c = c0 + 1; c < c1; c++) { // shade on the ground beneath
            int sx, sy; GetIsoCoords(FxI(c) + FX(0.5), R + FX(0.5), &sx, &sy);
            DrawSoftShadow(hdc, sx, sy, 40, 20, 110);
        }
        for (int k = 0; k < 2; k++) { // the pillars
            fx p = FxI(k ? c1 : c0), q = p + FxI(1);
            POINT f[4] = { Flat(p, R1, -8, ref), Flat(q, R1, -8, ref), Flat(q, R1, H, ref), Flat(p, R1, H, ref) };
            POINT s[4] = { Flat(q, R, -8, ref), Flat(q, R1, -8, ref), Flat(q, R1, H, ref), Flat(q, R, H, ref) };
            Poly(hdc, s, 4, side); Poly(hdc, f, 4, front);
        }
        POINT rs[4] = { Flat(X1, R, H, ref), Flat(X1, R1, H, ref), Flat(X1, R1, H + T, ref), Flat(X1, R, H + T, ref) };
        POINT tp[4] = { Flat(X0, R, H + T, ref), Flat(X1, R, H + T, ref), Flat(X1, R1, H + T, ref), Flat(X0, R1, H + T, ref) };
        POINT bp[4] = { Flat(X0, R, H + T, ref), Flat(X1, R, H + T, ref), Flat(X1, R, H + T + 6, ref), Flat(X0, R, H + T + 6, ref) };
        POINT fs[4] = { Flat(X0, R1, H, ref), Flat(X1, R1, H, ref), Flat(X1, R1, H + T, ref), Flat(X0, R1, H + T, ref) };
        POINT sp[11]; int n = 0; // the face under the deck, cut away in an arch between the pillars
        fx a0 = FxI(c0 + 1), a1 = FxI(c1);
        sp[n++] = Flat(a0, R1, H, ref); sp[n++] = Flat(a1, R1, H, ref);
        for (int k = 8; k >= 0; k--) sp[n++] = Flat(a0 + (a1 - a0) * k / 8, R1, H - 24 + FxTrunc(18 * FxSin(FX(3.14159) * k / 8)), ref);
        POINT fp[4] = { Flat(X0, R1, H + T, ref), Flat(X1, R1, H + T, ref), Flat(X1, R1, H + T + 6, ref), Flat(X0, R1, H + T + 6, ref) };
        Poly(hdc, rs, 4, side); Poly(hdc, tp, 4, top); Poly(hdc, bp, 4, side);
        Poly(hdc, fs, 4, front); Poly(hdc, sp, n, front); Poly(hdc, fp, 4, trim);
    }
}

// How far (x, y) is from the nearest way under something overhead: an arch's
// opening or a village gate in its wall. FX_MAX when there is none.
fx OverheadDistance(fx x, fx y) {
    fx best = FX_MAX;
    int row, c0, c1, elf;
    for (int i = 0; Overpass(i, &row, &c0, &c1, &elf); i++) {
        fx lo = FxI(c0 + 1), hi = FxI(c1), dx = x < lo ? lo - x : x > hi ? x - hi : FxI(0), d = FxLen(dx, y - (FxI(row) + FX(0.5)));
        if (d < best) best = d;
    }
    if (!in_cave && VillageStageHere() >= 3) { // the gates in the middle of each wall
        static const int gx[4] = { 15, 15, 5, 25 }, gy[4] = { 6, 24, 15, 15 };
        for (int k = 0; k < 4; k++) {
            fx d = FxLen(x - (FxI(gx[k] + MAP_MID) + FX(0.5)), y - (FxI(gy[k] + MAP_MID) + FX(0.5)));
            if (d < best) best = d;
        }
    }
    return best;
}
