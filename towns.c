// Growing villages and travelling settlers. Every village has a stage:
// 0 Camp (a market stall), 1 Hamlet (homes), 2 Farmstead (crop fields and a
// windmill), 3 Walled (a palisade and two guards), 4 Market town (stone walls),
// 5 Castle (stone walls and corner towers). Villages grow a little each day and
// a lot when a settler party arrives, up to Walled. Past that, only goods build:
// the foreman (the village's first villager) takes Wood, Stone, Fish and Apples.
// Bandits raid unwalled villages, and a raid nobody answers by the next day
// knocks the village back a stage. Walled villages and up are never raided.
// Fixed-size state only: 48 x 8 bytes of villages + 4 x 4 bytes of settlers.
#include "game.h"

#define MAX_GROW_VILLAGES 48
#define MAX_SETTLERS 4
typedef struct { uint8_t gx, gy, stage, growth, raid, arrivals, pad[2]; } VillageGrowth;
typedef struct { uint8_t gx, gy, target, active; } SettlerParty;
static VillageGrowth vg[MAX_GROW_VILLAGES];
static SettlerParty parties[MAX_SETTLERS];
static int vg_n = 0, vg_loaded = 0, here_screen = -1, here_idx = -1;
#define TOP_STAGE 5
static const char *stage_names[TOP_STAGE + 1] = { "Camp", "Hamlet", "Farmstead", "Walled village", "Market town", "Castle" };
static const char *goods[4] = { "Wood", "Stone", "Fish", "Apple" };
static const uint8_t goods_need[2][4] = { { 20, 20, 10, 10 }, { 30, 30, 15, 15 } }; // Walled -> Market town, Market town -> Castle
char town_banner_sub[64];

static unsigned Hash(unsigned v) { v ^= v >> 16; v *= 0x7feb352dU; v ^= v >> 15; v *= 0x846ca68bU; v ^= v >> 16; return v; }

void VillageNameAt(int gx, int gy, char *out, size_t n) {
    static const char *a[8] = { "Oak", "Ash", "Mill", "Brook", "Stone", "Fern", "Thorn", "Elder" };
    static const char *b[6] = { "ford", "by", "wick", "stead", "ton", "dale" };
    unsigned h = Hash((unsigned)(gy * META_GRID_SIZE + gx) ^ world_seed);
    snprintf(out, n, "%s%s", a[h % 8], b[(h >> 8) % 6]);
}

static int HereIndex(void) {
    if (in_cave || current_screen_index >= 20000) return -1;
    if (here_screen != current_screen_index) {
        here_screen = current_screen_index; here_idx = -1;
        for (int i = 0; i < vg_n; i++) if (vg[i].gx == screen_grid_x && vg[i].gy == screen_grid_y) here_idx = i;
    }
    return here_idx;
}
int VillageStageHere(void) { int i = HereIndex(); return i < 0 ? -1 : vg[i].stage; }

// The palisade (stage 3, gates in the middle of each side) and the windmill (stage 2+).
int VillageBlocksAt(int x, int y) {
    int st = VillageStageHere();
    if (st < 2) return 0;
    x -= MAP_MID; y -= MAP_MID; // the layout is drawn for a 32-tile screen
    if (x == 23 && y == 8) return 1;
    if (st < 3 || abs(x - 15) <= 1 || abs(y - 15) <= 1) return 0;
    return ((y == 6 || y == 24) && x >= 5 && x <= 25) || ((x == 5 || x == 25) && y >= 6 && y <= 24);
}

// The next stage's building site: a 2x2 patch of open ground clear of homes,
// walls and paths, picked from a few fixed spots and cached per screen.
static int site_screen = -1, site_stage = -1, site_c = -1, site_r = -1;
int VillageBuildSite(fx *x, fx *y, int *pct) {
    int i = HereIndex();
    if (i < 0 || vg[i].stage >= TOP_STAGE || vg[i].raid) return 0;
    if (site_screen != current_screen_index || site_stage != vg[i].stage) { // homes appear as a camp grows: pick again
        static const int8_t cand[6][2] = { { 19, 12 }, { 10, 12 }, { 19, 19 }, { 10, 19 }, { 15, 10 }, { 15, 20 } };
        site_screen = current_screen_index; site_stage = vg[i].stage; site_c = -1;
        for (int k = 0; k < 6 && site_c < 0; k++) {
            int c = cand[k][0] + MAP_MID, r = cand[k][1] + MAP_MID, ok = 1;
            for (int h = 0; h < 5 && ok; h++) { fx hx, hy; if (VillageHomeCentre(h, &hx, &hy) && abs(FxTrunc(hx) - c - 1) < 4 && abs(FxTrunc(hy) - r - 1) < 4) ok = 0; }
            for (int dy = 0; dy < 2 && ok; dy++) for (int dx = 0; dx < 2; dx++)
                if (VISUAL_MAP[r + dy][c + dx] != 0 || VillageBlocksAt(c + dx, r + dy) || FootpathAt(c + dx, r + dy) || HighwayAt(c + dx, r + dy)) ok = 0;
            if (ok) { site_c = c; site_r = r; }
        }
    }
    if (site_c < 0) return 0;
    *x = FxI(site_c + 1); *y = FxI(site_r + 1);
    *pct = vg[i].stage < 3 ? vg[i].growth : 35; // walled and up: the footings wait for the foreman's goods
    return 1;
}

// Builders tell the hero how far the next stage has got when they walk up to the site.
static void BuildSiteNews(int i) {
    static int was_near = 0;
    fx bx, by; int pct, close = 0;
    if (VillageBuildSite(&bx, &by, &pct)) close = IsNearPoint(bx, by, FX(2.5));
    if (close && !was_near) {
        const char *next = stage_names[vg[i].stage + 1];
        if (vg[i].stage < 3) snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILDERS: The %s is %d%% framed. Every day the village stands safe, it rises.", next, pct);
        else snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILDERS: The footings for the %s are laid. The foreman needs goods to raise it.", next);
    }
    was_near = close;
}

static void NewParty(SettlerParty *p) {
    int gx, gy;
    p->active = 0;
    if (!vg_n || (!WorldTownCell(rand() % 12, &gx, &gy) && !WorldTownCell(0, &gx, &gy))) return;
    p->gx = (uint8_t)gx; p->gy = (uint8_t)gy; p->target = (uint8_t)(rand() % vg_n); p->active = 1;
}

void TownGrowthInit(void) {
    here_screen = -1;
    if (vg_loaded && vg_n > 0) return;
    vg_n = 0;
    for (int y = 0; y < META_GRID_SIZE; y++) for (int x = 0; x < META_GRID_SIZE; x++) {
        if (WorldSiteAt(x, y) != SITE_VILLAGE || vg_n >= MAX_GROW_VILLAGES) continue;
        VillageGrowth *v = &vg[vg_n++];
        memset(v, 0, sizeof(*v));
        v->gx = (uint8_t)x; v->gy = (uint8_t)y;
        unsigned h = Hash((unsigned)(y * META_GRID_SIZE + x) ^ world_seed);
        v->stage = (uint8_t)(h % 10 < 2 ? 0 : h % 10 < 8 ? 1 : 2);
        v->growth = (uint8_t)((h >> 8) % 60);
    }
    for (int i = 0; i < MAX_SETTLERS; i++) NewParty(&parties[i]);
}

int TownGrowthSave(FILE *f) {
    int32_t n = vg_n;
    return fwrite(&n, sizeof(n), 1, f) == 1 && fwrite(vg, sizeof(vg), 1, f) == 1 && fwrite(parties, sizeof(parties), 1, f) == 1;
}

int TownGrowthLoad(FILE *f) {
    int32_t n;
    static VillageGrowth v[MAX_GROW_VILLAGES];
    static SettlerParty p[MAX_SETTLERS];
    if (fread(&n, sizeof(n), 1, f) != 1 || n <= 0 || n > MAX_GROW_VILLAGES ||
        fread(v, sizeof(v), 1, f) != 1 || fread(p, sizeof(p), 1, f) != 1) return 0;
    memcpy(vg, v, sizeof(v)); memcpy(parties, p, sizeof(p));
    vg_n = n; vg_loaded = 1; here_screen = -1;
    for (int i = 0; i < vg_n; i++) { if (vg[i].stage > TOP_STAGE) vg[i].stage = TOP_STAGE; if (vg[i].growth > 100) vg[i].growth = 100; }
    for (int i = 0; i < MAX_SETTLERS; i++) if (parties[i].target >= vg_n) parties[i].active = 0;
    return 1;
}

static int Grow(VillageGrowth *v, int amount) {
    int g = v->growth + amount, up = 0;
    if (g >= 100 && v->stage < 3) { v->stage++; g = 0; up = 1; }
    v->growth = (uint8_t)(g > 100 ? 100 : g);
    return up;
}

// What the foreman still wants for the next stage; 1 when the hero carries all of it.
static int ForemanNeeds(int stage, char *out, size_t n) {
    const uint8_t *q = goods_need[stage - 3];
    int have[4], ok = 1;
    for (int k = 0; k < 4; k++) { have[k] = GetMaterialCount(goods[k]); if (have[k] < q[k]) ok = 0; }
    snprintf(out, n, "%d/%d Wood, %d/%d Stone, %d/%d Fish, %d/%d Apples",
             have[0] < q[0] ? have[0] : q[0], q[0], have[1] < q[1] ? have[1] : q[1], q[1],
             have[2] < q[2] ? have[2] : q[2], q[2], have[3] < q[3] ? have[3] : q[3], q[3]);
    return ok;
}

// Walk up to the foreman: he takes the goods if you carry them all, or tells you what's missing.
static void ForemanTurnIn(int i) {
    static int was_near = 0;
    VillageGrowth *v = &vg[i];
    if (v->stage < 3 || v->stage >= TOP_STAGE || v->raid || village_npc_count == 0) { was_near = 0; return; }
    int by_him = IsNearPoint(village_npcs[0].x, village_npcs[0].y, FxI(2));
    if (by_him && !was_near) {
        char need[80], nm[24];
        VillageNameAt(v->gx, v->gy, nm, sizeof(nm));
        if (ForemanNeeds(v->stage, need, sizeof(need))) {
            for (int k = 0; k < 4; k++) ConsumeMaterialFromInventory(goods[k], goods_need[v->stage - 3][k]);
            v->stage++; v->growth = 0;
            KarmaAdjust(2, 0, 0, 5);
            AddLegend("built %s into a %s", nm, stage_names[v->stage]);
            snprintf(arpg_action_log, sizeof(arpg_action_log), "FOREMAN: The goods are in! %s grows into a %s.", nm, stage_names[v->stage]);
        } else snprintf(arpg_action_log, sizeof(arpg_action_log), "FOREMAN: To build a %s I need %s.", stage_names[v->stage + 1], need);
    }
    was_near = by_him;
}

static void MoveSettlers(void) {
    for (int k = 0; k < MAX_SETTLERS; k++) {
        SettlerParty *p = &parties[k];
        if (!p->active) { NewParty(p); continue; }
        VillageGrowth *v = &vg[p->target];
        if (p->gx != v->gx) p->gx += v->gx > p->gx ? 1 : -1;
        else if (p->gy != v->gy) p->gy += v->gy > p->gy ? 1 : -1;
        else {
            int up = Grow(v, 35);
            if (v->arrivals < 255) v->arrivals++;
            if (p->target == HereIndex()) {
                char nm[24]; VillageNameAt(v->gx, v->gy, nm, sizeof(nm));
                snprintf(arpg_action_log, sizeof(arpg_action_log), up ? "SETTLERS: New folk arrive and %s grows into a %s!" : "SETTLERS: A party of settlers arrives in %s and starts building.", nm, stage_names[v->stage]);
            }
            NewParty(p);
        }
    }
}

static void DailyGrowth(void) {
    int here = HereIndex(), sacked = -1;
    for (int i = 0; i < vg_n; i++) {
        VillageGrowth *v = &vg[i];
        if (i == here) { if (!v->raid) Grow(v, 6); continue; } // the hero is here: no new raid, an old one is still being fought
        if (v->raid) {
            v->raid = 0; v->growth = 0;
            if (v->stage > 0) v->stage--;
            if (sacked < 0 && (map_poi[v->gy][v->gx] & POI_VILLAGE)) sacked = i; // only news of villages you have found
            continue;
        }
        Grow(v, 6);
        if (v->stage < 3 && (map_poi[v->gy][v->gx] & POI_VILLAGE) && Hash((unsigned)(i * 977 + GameDayOfYear()) ^ world_seed) % 12 == 0) v->raid = 1;
    }
    if (sacked >= 0) {
        char nm[24]; VillageNameAt(vg[sacked].gx, vg[sacked].gy, nm, sizeof(nm));
        snprintf(arpg_action_log, sizeof(arpg_action_log), "GRAPEVINE: Bandits sacked %s while no one came to help. It's a %s again.", nm, stage_names[vg[sacked].stage]);
    }
}

static int AliveEnemies(void) {
    int n = 0;
    StoreEnemy();
    for (int i = 0; i < MAX_ENEMIES; i++) n += enemies[i].hearts > FxI(0);
    return n;
}

void UpdateTownGrowth(void) {
    static int last_hour = -1, last_day = -1;
    int h, m; GetGameClock(&h, &m);
    int day = GameDayOfYear();
    if (last_hour < 0) { last_hour = h; last_day = day; }
    if (h != last_hour) { last_hour = h; MoveSettlers(); }
    if (day != last_day) { last_day = day; DailyGrowth(); }
    int i = HereIndex();
    if (i >= 0) { ForemanTurnIn(i); BuildSiteNews(i); }
    if (i < 0 || vg[i].raid != 2 || AliveEnemies() > 0) return;
    char nm[24]; VillageNameAt(vg[i].gx, vg[i].gy, nm, sizeof(nm));
    vg[i].raid = 0;
    int up = Grow(&vg[i], 20);
    KarmaAdjust(2, 0, 0, 5);
    AddLegend("drove the bandits from %s", nm);
    snprintf(arpg_action_log, sizeof(arpg_action_log), up ? "RAID OVER: %s is saved, and grows into a %s!" : "RAID OVER: The bandits flee %s. The folk will remember this.", nm, stage_names[vg[i].stage]);
}

static void AddSettlersHere(void) {
    static char lines[MAX_SETTLERS][72];
    if (in_cave || current_screen_index >= 20000 || current_biome == BIOME_CASTLE) return;
    for (int k = 0; k < MAX_SETTLERS; k++) {
        SettlerParty *p = &parties[k];
        if (!p->active || p->gx != screen_grid_x || p->gy != screen_grid_y || p->target == HereIndex()) continue;
        char nm[24]; VillageNameAt(vg[p->target].gx, vg[p->target].gy, nm, sizeof(nm));
        snprintf(lines[k], sizeof(lines[k]), "Settler: We're bound for %s to build a new life.", nm);
        for (int j = 0; j < 3 && village_npc_count < MAX_NPCS; j++) {
            fx x = FxI(13 + MAP_MID) + j * FX(1.5), y = FxI(16 + MAP_MID + (j & 1));
            village_npcs[village_npc_count++] = (NPCEntity){ x, y, x, y, 0, j * 11, FACE_DOWN, lines[k], 60 };
        }
        snprintf(arpg_action_log, sizeof(arpg_action_log), "SETTLERS: A party of settlers rests here on the road to %s.", nm);
    }
}

// Called once a screen is built: the village banner, raid bandits and any settlers passing through.
void TownGrowthOnEnter(void) {
    int i = HereIndex();
    town_banner_sub[0] = 0; site_screen = -1;
    if (in_cave == 0 && current_screen_index < 20000 && WorldSiteAt(screen_grid_x, screen_grid_y) == SITE_ELF) {
        static const char *a[8] = { "Sil", "Ael", "Lor", "Ith", "Cael", "Mir", "Nyl", "Fae" }, *b[6] = { "vanor", "dell", "thien", "wen", "andor", "ireth" };
        unsigned h = Hash((unsigned)(screen_grid_y * META_GRID_SIZE + screen_grid_x) ^ world_seed);
        snprintf(town_banner, sizeof(town_banner), "%s%s", a[h % 8], b[(h >> 8) % 6]);
        snprintf(town_banner_sub, sizeof(town_banner_sub), "Elven village");
        town_banner_until = GetTickCount() + 4000;
    }
    if (in_cave == 0 && current_screen_index < 20000 && WorldSiteAt(screen_grid_x, screen_grid_y) == SITE_DWARF_TOWN) {
        static const char *a[8] = { "Khaz", "Dun", "Bar", "Thor", "Grim", "Kar", "Mor", "Dur" }, *b[6] = { "dum", "heim", "grad", "rak", "hold", "bek" };
        unsigned h = Hash((unsigned)(screen_grid_y * META_GRID_SIZE + screen_grid_x) ^ world_seed);
        snprintf(town_banner, sizeof(town_banner), "%s%s", a[h % 8], b[(h >> 8) % 6]);
        snprintf(town_banner_sub, sizeof(town_banner_sub), "Dwarf village");
        town_banner_until = GetTickCount() + 4000;
    }
    if (i >= 0) {
        VillageGrowth *v = &vg[i];
        VillageNameAt(v->gx, v->gy, town_banner, sizeof(town_banner));
        if (v->raid && !(map_poi[v->gy][v->gx] & POI_VILLAGE)) v->raid = 0; // only villages you have found on your map get raided
        if (v->raid) {
            SpawnRaidBandits(4);
            v->raid = 2;
            snprintf(town_banner_sub, sizeof(town_banner_sub), "%s  -  RAID! Drive off the bandits", stage_names[v->stage]);
            snprintf(arpg_action_log, sizeof(arpg_action_log), "RAID: Bandits are raiding %s! Drive them off, or by tomorrow it will fall back a stage.", town_banner);
        } else if (v->stage >= TOP_STAGE) snprintf(town_banner_sub, sizeof(town_banner_sub), "%s  -  no army can take it", stage_names[v->stage]);
        else if (v->stage >= 3) snprintf(town_banner_sub, sizeof(town_banner_sub), "%s  -  the foreman wants goods to build", stage_names[v->stage]);
        else snprintf(town_banner_sub, sizeof(town_banner_sub), "%s  -  growing %d%%", stage_names[v->stage], v->growth);
        town_banner_until = GetTickCount() + 4000;
    }
    AddSettlersHere();
}

static void SiteLine(HDC hdc, int w, COLORREF c, int x0, int y0, int x1, int y1) {
    HPEN p = CreatePen(PS_SOLID, w, c); HGDIOBJ o = SelectObject(hdc, p);
    MoveToEx(hdc, x0, y0, NULL); LineTo(hdc, x1, y1);
    SelectObject(hdc, o); DeleteObject(p);
}
// The next stage going up: stone footings, then posts that rise with the
// village's growth, beams at 40%, rafters at 70%, with lumber and stone piled by.
static void DrawVillageBuildSite(HDC hdc) {
    fx bx, by; int pct;
    if (!VillageBuildSite(&bx, &by, &pct)) return;
    COLORREF wood = RGB(118, 88, 58), dark = RGB(84, 62, 42), stone = RGB(132, 128, 118);
    int px[4], py[4], h = 6 + pct * 24 / 100;
    static const int8_t cx[4] = { -1, 1, 1, -1 }, cy[4] = { -1, -1, 1, 1 };
    for (int k = 0; k < 4; k++) { GetIsoCoords(bx + FxI(cx[k]), by + FxI(cy[k]), &px[k], &py[k]); py[k] += TILE_HEIGHT / 2; }
    for (int k = 0; k < 4; k++) SiteLine(hdc, 3, stone, px[k], py[k], px[(k + 1) & 3], py[(k + 1) & 3]); // footings
    static const int order[4] = { 0, 1, 3, 2 }; // back posts first
    for (int n = 0; n < 4; n++) { int k = order[n]; SiteLine(hdc, 3, n < 2 ? dark : wood, px[k], py[k], px[k], py[k] - h); }
    if (pct >= 40) for (int k = 0; k < 4; k++) SiteLine(hdc, 2, wood, px[k], py[k] - h, px[(k + 1) & 3], py[(k + 1) & 3] - h);
    if (pct >= 70) {
        int rx = (px[0] + px[2]) / 2, ry = (py[0] + py[2]) / 2 - h - 14;
        for (int k = 0; k < 4; k++) SiteLine(hdc, 2, dark, px[k], py[k] - h, rx, ry);
    }
    int lx, ly, sx, sy;
    GetIsoCoords(bx + FX(1.8), by - FX(0.6), &lx, &ly); ly += TILE_HEIGHT / 2;
    for (int k = 0; k < 3; k++) SiteLine(hdc, 3, k & 1 ? dark : wood, lx - 10 + k, ly - k * 3, lx + 8 + k, ly - 4 - k * 3); // a stack of planks
    GetIsoCoords(bx - FX(0.6), by + FX(1.8), &sx, &sy); sy += TILE_HEIGHT / 2;
    HBRUSH sb = CreateSolidBrush(stone); HGDIOBJ ob = SelectObject(hdc, sb), op = SelectObject(hdc, GetStockObject(NULL_PEN));
    for (int k = 0; k < 3; k++) Ellipse(hdc, sx - 8 + k * 5, sy - 4 - (k == 1) * 4, sx - 2 + k * 5, sy + 1 - (k == 1) * 4);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(sb);
}

// Crop fields and a turning windmill from stage 2, a wooden palisade at stage 3.
void DrawVillageGrowth(HDC hdc) {
    int st = VillageStageHere();
    DrawVillageBuildSite(hdc);
    if (st < 2) return;
    HPEN no_pen = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ old_pen = SelectObject(hdc, no_pen);
    HBRUSH soil = CreateSolidBrush(RGB(112, 82, 48)), crop = CreateSolidBrush(RGB(120, 170, 60));
    HGDIOBJ old_br = SelectObject(hdc, soil);
    static const int fxs[2] = { 6, 22 };
    for (int f = 0; f < 2; f++) for (int y = 16; y <= 17; y++) for (int x = fxs[f]; x < fxs[f] + 3; x++) {
        int sx, sy; GetIsoCoords(FxI(x + MAP_MID), FxI(y + MAP_MID), &sx, &sy);
        int cy = sy + TILE_HEIGHT / 2;
        POINT p[4] = { { sx, sy }, { sx + TILE_WIDTH / 2, cy }, { sx, sy + TILE_HEIGHT }, { sx - TILE_WIDTH / 2, cy } };
        SelectObject(hdc, soil); Polygon(hdc, p, 4);
        SelectObject(hdc, crop);
        for (int r = -1; r <= 1; r++) Ellipse(hdc, sx + r * 8 - 3, cy + r * 4 - 6, sx + r * 8 + 3, cy + r * 4);
    }
    SelectObject(hdc, old_br); DeleteObject(soil); DeleteObject(crop);
    int sx, sy; GetIsoCoords(FxI(23 + MAP_MID), FxI(8 + MAP_MID), &sx, &sy);
    int base = sy + TILE_HEIGHT / 2, hub_y = base - 40;
    HBRUSH stone = CreateSolidBrush(RGB(205, 195, 172)), roof = CreateSolidBrush(RGB(150, 70, 50)), sail = CreateSolidBrush(RGB(235, 228, 205));
    POINT tower[4] = { { sx - 10, base }, { sx + 10, base }, { sx + 6, hub_y }, { sx - 6, hub_y } };
    POINT cap[3] = { { sx - 8, hub_y }, { sx + 8, hub_y }, { sx, hub_y - 10 } };
    SelectObject(hdc, stone); Polygon(hdc, tower, 4);
    SelectObject(hdc, roof); Polygon(hdc, cap, 3);
    SelectObject(hdc, sail);
    fx a0 = FxMul(world_tick, FX(1.2));
    for (int b = 0; b < 4; b++) {
        fx a = a0 + b * FX(1.5708), ca = FxCos(a), sa = FxSin(a);
        POINT bl[4] = { { sx, hub_y }, { sx + FxTrunc(ca * 26 - sa * 4), hub_y + FxTrunc(sa * 26 + ca * 4) },
                        { sx + FxTrunc(ca * 26 + sa * 4), hub_y + FxTrunc(sa * 26 - ca * 4) }, { sx, hub_y } };
        Polygon(hdc, bl, 4);
    }
    SelectObject(hdc, old_br); DeleteObject(stone); DeleteObject(roof); DeleteObject(sail);
    if (st >= 3) { // wooden palisade; stone walls from Market town; corner towers on a Castle
        HBRUSH wood = CreateSolidBrush(st >= 4 ? RGB(150, 148, 140) : RGB(120, 84, 50));
        HBRUSH wall_side = CreateSolidBrush(RGB(125, 123, 116)), merlon = CreateSolidBrush(RGB(178, 175, 165));
        SelectObject(hdc, wood);
        for (int y = 6; y <= 24; y++) for (int x = 5; x <= 25; x++) {
            if (!VillageBlocksAt(x, y) || (x == 23 && y == 8)) continue;
            GetIsoCoords(FxI(x), FxI(y), &sx, &sy);
            int by = sy + TILE_HEIGHT / 2;
            if (st >= 5 && (x == 5 || x == 25) && (y == 6 || y == 24)) {
                for (int k = 0; k < 2; k++) { // the walls run on from the tower
                    int nx = x + (k == 0), ny = y + (k == 1), tx, ty;
                    if (!VillageBlocksAt(nx, ny)) continue;
                    GetIsoCoords(FxI(nx), FxI(ny), &tx, &ty);
                    POINT seg[4] = { { sx, by }, { tx, ty + TILE_HEIGHT / 2 }, { tx, ty + TILE_HEIGHT / 2 - 24 }, { sx, by - 24 } };
                    SelectObject(hdc, k ? wall_side : wood); Polygon(hdc, seg, 4);
                }
                POINT tw[8] = { { sx - 13, by }, { sx + 13, by }, { sx + 13, by - 58 }, { sx + 5, by - 58 }, { sx + 5, by - 52 },
                                { sx - 5, by - 52 }, { sx - 5, by - 58 }, { sx - 13, by - 58 } };
                SelectObject(hdc, merlon); Polygon(hdc, tw, 8); SelectObject(hdc, wood);
            } else if (st >= 4) { // a solid run of wall to each walled neighbour, then a merlon on top
                for (int k = 0; k < 2; k++) {
                    int nx = x + (k == 0), ny = y + (k == 1), tx, ty;
                    if (!VillageBlocksAt(nx, ny) || (nx == 23 && ny == 8)) continue;
                    GetIsoCoords(FxI(nx), FxI(ny), &tx, &ty);
                    int tb = ty + TILE_HEIGHT / 2;
                    POINT seg[4] = { { sx, by }, { tx, tb }, { tx, tb - 24 }, { sx, by - 24 } };
                    SelectObject(hdc, k ? wall_side : wood); Polygon(hdc, seg, 4);
                }
                SelectObject(hdc, merlon);
                POINT m[4] = { { sx - 4, by - 22 }, { sx + 4, by - 22 }, { sx + 4, by - 30 }, { sx - 4, by - 30 } };
                Polygon(hdc, m, 4);
                SelectObject(hdc, wood);
            } else {
                POINT post[5] = { { sx - 4, by }, { sx + 4, by }, { sx + 4, by - 20 }, { sx, by - 25 }, { sx - 4, by - 20 } };
                Polygon(hdc, post, 5);
            }
        }
        SelectObject(hdc, old_br); DeleteObject(wood); DeleteObject(wall_side); DeleteObject(merlon);
    }
    SelectObject(hdc, old_pen);
}

// A growing village keeps every good its foreman still needs for the next stage.
int VillageShortOf(const char *item, char *why, size_t n) {
    int i = HereIndex();
    if (i < 0 || vg[i].stage < 3 || vg[i].stage >= TOP_STAGE || vg[i].raid) return 0;
    for (int k = 0; k < 4; k++) if (!strcmp(item, goods[k])) {
        char nm[32];
        VillageNameAt(vg[i].gx, vg[i].gy, nm, sizeof(nm));
        snprintf(why, n, "%s needs every %s to grow into a %s", nm, goods[k], stage_names[vg[i].stage + 1]);
        return 1;
    }
    return 0;
}
