// Inland seas. Open-sea screens are all water and need a Boat. Islands are
// a disc of sand and palms with a sand spit toward any land or island beside
// them, so a chain of islands is a land bridge you can walk. Each lone island
// hides one treasure chest (8 at most, one claimed bit each in the save).
#include "game.h"

int isle_treasure_bits = 0;

static int OpenSeaCell(void) {
    return current_biome == BIOME_OCEAN && screen_grid_x > 0 && screen_grid_y > 0 &&
           screen_grid_x < META_GRID_SIZE - 1 && screen_grid_y < META_GRID_SIZE - 1;
}
int AtSea(void) { return !in_cave && inside_home < 0 && (OpenSeaCell() || current_biome == BIOME_ISLAND); }

// Shapes one tile of an open-sea or island screen; returns 0 for any other screen.
int ShapeSeaTile(int r, int c, int noise) {
    static const int ox[4] = { 0, 1, 0, -1 }, oy[4] = { -1, 0, 1, 0 };
    if (in_cave) return 0;
    if (OpenSeaCell()) { VISUAL_MAP[r][c] = 12; return 1; }
    if (current_biome != BIOME_ISLAND) return 0;
    fx dx = FxI(c - MAP_MID) - FX(15.5), dy = FxI(r - MAP_MID) - FX(15.5);
    int land = FxMul(dx, dx) + FxMul(dy, dy) < FxI(36);
    for (int s = 0; s < 4 && !land; s++) {
        int nx = screen_grid_x + ox[s], ny = screen_grid_y + oy[s];
        if (nx < 0 || ny < 0 || nx >= META_GRID_SIZE || ny >= META_GRID_SIZE || WorldBiomeAt(nx, ny) == BIOME_OCEAN) continue;
        int along = (ox[s] ? c : r) - MAP_MID, across = (ox[s] ? r : c) - MAP_MID; // a land bridge out to each shore
        if (across >= 13 && across <= 18 && (ox[s] + oy[s] > 0 ? along >= 16 : along <= 15)) land = 1;
    }
    VISUAL_MAP[r][c] = land ? (noise < 12 ? 11 : 4) : 12;
    return 1;
}

// Coast screens put their water on every side that faces an open-sea cell.
int SeaSideDistance(int r, int c, int d) {
    int gx = screen_grid_x, gy = screen_grid_y, last = META_GRID_SIZE - 1;
    if (gx > 0 && WorldBiomeAt(gx - 1, gy) == BIOME_OCEAN && c < d) d = c;
    if (gx < last && WorldBiomeAt(gx + 1, gy) == BIOME_OCEAN && MAP_SIZE - 1 - c < d) d = MAP_SIZE - 1 - c;
    if (gy > 0 && WorldBiomeAt(gx, gy - 1) == BIOME_OCEAN && r < d) d = r;
    if (gy < last && WorldBiomeAt(gx, gy + 1) == BIOME_OCEAN && MAP_SIZE - 1 - r < d) d = MAP_SIZE - 1 - r;
    return d;
}

// A small wooden hull drawn over the hero's legs while on water.
// The hero's craft, drawn before the hero so they sit in it. Its long axis follows the way they face
// (world x runs down-right on screen, world y down-left); a Boat is chosen over a Canoe over a Raft.
static POINT BoatPt(int sx, int sy, fx ux, fx uy, fx vx, fx vy, int a, int b) {
    POINT p = { sx + FxTrunc(ux * a + vx * b), sy + FxTrunc(uy * a + vy * b) };
    return p;
}

void DrawHeroBoat(HDC hdc, int sx, int sy) {
    fx ux = facing_x - facing_y, uy = (facing_x + facing_y) / 2, ul = FxLen(ux, uy);
    if (ul < FX(0.1)) { ux = FxI(1); uy = FxI(0); ul = FxI(1); }
    ux = FxDiv(ux, ul); uy = FxDiv(uy, ul);
    fx vx = -uy, vy = ux / 2; // across the hull, flattened like the ground
    int kind = HasInventoryItem("Boat") ? 2 : HasInventoryItem("Canoe") ? 1 : 0;
    HPEN wake = CreatePen(PS_SOLID, 1, RGB(200, 225, 240)), edge = CreatePen(PS_SOLID, 1, RGB(50, 32, 18));
    HGDIOBJ op = SelectObject(hdc, wake), ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Ellipse(hdc, sx - 26, sy - 8, sx + 26, sy + 8); // ripple ring where the hull meets the water
    SelectObject(hdc, edge);
    if (kind == 0) { // raft: four lashed logs and two cross ties
        HBRUSH log = CreateSolidBrush(RGB(150, 108, 64)); SelectObject(hdc, log);
        for (int k = -3; k <= 3; k += 2) {
            POINT p[4] = { BoatPt(sx, sy, ux, uy, vx, vy, -17, k * 3 - 3), BoatPt(sx, sy, ux, uy, vx, vy, 17, k * 3 - 3),
                           BoatPt(sx, sy, ux, uy, vx, vy, 17, k * 3 + 3), BoatPt(sx, sy, ux, uy, vx, vy, -17, k * 3 + 3) };
            Polygon(hdc, p, 4);
        }
        HPEN tie = CreatePen(PS_SOLID, 2, RGB(90, 62, 34)); SelectObject(hdc, tie);
        for (int a = -10; a <= 10; a += 20) {
            POINT p0 = BoatPt(sx, sy, ux, uy, vx, vy, a, -13), p1 = BoatPt(sx, sy, ux, uy, vx, vy, a, 13);
            MoveToEx(hdc, p0.x, p0.y, NULL); LineTo(hdc, p1.x, p1.y);
        }
        SelectObject(hdc, edge); DeleteObject(tie); SelectObject(hdc, GetStockObject(NULL_BRUSH)); DeleteObject(log);
    } else { // canoe: slim and pointed at both ends; boat: wider, blunt stern, a thwart seat
        int L = kind == 2 ? 26 : 23, W = kind == 2 ? 11 : 7;
        HBRUSH hull = CreateSolidBrush(kind == 2 ? RGB(120, 78, 44) : RGB(165, 105, 60)), inside = CreateSolidBrush(RGB(80, 52, 30));
        SelectObject(hdc, hull);
        POINT h[6] = { BoatPt(sx, sy, ux, uy, vx, vy, -L + (kind == 2 ? 4 : 0), 0), BoatPt(sx, sy, ux, uy, vx, vy, -L + 7, -W),
                       BoatPt(sx, sy, ux, uy, vx, vy, L - 8, -W), BoatPt(sx, sy, ux, uy, vx, vy, L, 0),
                       BoatPt(sx, sy, ux, uy, vx, vy, L - 8, W), BoatPt(sx, sy, ux, uy, vx, vy, -L + 7, W) };
        if (kind == 2) { h[1] = BoatPt(sx, sy, ux, uy, vx, vy, -L + 2, -W); h[5] = BoatPt(sx, sy, ux, uy, vx, vy, -L + 2, W); }
        Polygon(hdc, h, 6);
        SelectObject(hdc, inside);
        POINT in[6] = { BoatPt(sx, sy, ux, uy, vx, vy, -L + 8, 0), BoatPt(sx, sy, ux, uy, vx, vy, -L + 11, -W + 3),
                        BoatPt(sx, sy, ux, uy, vx, vy, L - 11, -W + 3), BoatPt(sx, sy, ux, uy, vx, vy, L - 6, 0),
                        BoatPt(sx, sy, ux, uy, vx, vy, L - 11, W - 3), BoatPt(sx, sy, ux, uy, vx, vy, -L + 11, W - 3) };
        Polygon(hdc, in, 6);
        if (kind == 2) {
            HPEN seat = CreatePen(PS_SOLID, 3, RGB(150, 105, 62)); SelectObject(hdc, seat);
            POINT p0 = BoatPt(sx, sy, ux, uy, vx, vy, -12, -W + 3), p1 = BoatPt(sx, sy, ux, uy, vx, vy, -12, W - 3);
            MoveToEx(hdc, p0.x, p0.y, NULL); LineTo(hdc, p1.x, p1.y);
            SelectObject(hdc, edge); DeleteObject(seat);
        }
        SelectObject(hdc, GetStockObject(NULL_BRUSH)); DeleteObject(hull); DeleteObject(inside);
    }
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(wake); DeleteObject(edge);
}


int TreasureIsleHere(void) {
    if (in_cave || current_biome != BIOME_ISLAND) return -1;
    return TreasureIsleIndex(screen_grid_x, screen_grid_y);
}

void DrawIsleTreasure(HDC hdc, int c, int r, int sx, int sy) {
    int i = TreasureIsleHere();
    if (i < 0 || c != 15 + MAP_MID || r != 15 + MAP_MID) return;
    int claimed = (isle_treasure_bits >> i) & 1;
    HBRUSH b = CreateSolidBrush(claimed ? RGB(90, 70, 40) : RGB(230, 190, 40));
    RECT chest = { sx - 8, sy - 6, sx + 8, sy + 6 };
    FillRect(hdc, &chest, b); DeleteObject(b);
    if (!claimed && IsNearPoint(FxI(15 + MAP_MID), FxI(15 + MAP_MID), FxI(3))) {
        SetTextColor(hdc, RGB(255, 255, 255)); SetBkMode(hdc, TRANSPARENT);
        TextOut(hdc, sx - 26, sy - 24, "TREASURE", 8);
    }
}

int TryIsleTreasure(void) {
    int i = TreasureIsleHere();
    if (i < 0 || !IsNearPoint(FxI(15 + MAP_MID), FxI(15 + MAP_MID), FX(1.3))) return 0;
    if ((isle_treasure_bits >> i) & 1) { strcpy(arpg_action_log, "TREASURE ISLE: The chest is empty. Someone got here first... you."); return 1; }
    int gold = 500 + 100 * (i % 4);
    isle_treasure_bits |= 1 << i;
    gold_count += gold;
    AddLegend("found the treasure of a lonely isle");
    snprintf(arpg_action_log, sizeof(arpg_action_log), "TREASURE ISLE: You haul up the chest: %d gold!", gold);
    return 1;
}

void OceanOnEnter(void) {
    if (in_cave) return;
    int i = TreasureIsleHere();
    if (i >= 0) {
        snprintf(town_banner, sizeof(town_banner), "Treasure Isle");
        snprintf(town_banner_sub, sizeof(town_banner_sub), "%s", (isle_treasure_bits >> i) & 1 ? "Its chest is already empty" : "A chest waits on the sand");
        town_banner_until = GetTickCount() + 4000;
    } else if (current_biome == BIOME_ISLAND) strcpy(arpg_action_log, "ISLAND: Sand and palms in the middle of the sea.");
    else if (OpenSeaCell()) strcpy(arpg_action_log, "OPEN SEA: Waves in every direction. Islands lie somewhere out here.");
}
