#include "game.h"

#define DAYS_PER_YEAR (DAYS_PER_SEASON * 4)
#define RIPE_STAGE 4

FarmPlot farm_plots[MAX_FARM_PLOTS];

int GameDayOfYear(void) { return (int)current_season * DAYS_PER_SEASON + SeasonDay(); }

// Every crop and fruit tree that grows in the world, with its own seeds. Trees
// take longer and keep fruiting: after a harvest they ripen again in a third
// of the time. A plot's pad[0] holds its crop + 1; 0 is an old plot from before
// seed types, which grows turnips or carrots from plain Seeds.
typedef struct { const char *seed, *crop; int heal, days, tree; COLORREF fruit; } Crop;
static const Crop crops[] = {
    { "Turnip Seeds", "Turnip", 12, 3, 0, RGB(220, 200, 230) }, { "Carrot Seeds", "Carrot", 12, 3, 0, RGB(235, 130, 40) },
    { "Potato Seeds", "Potato", 14, 4, 0, RGB(190, 160, 110) }, { "Cabbage Seeds", "Cabbage", 10, 4, 0, RGB(150, 200, 120) },
    { "Wheat Seeds", "Wheat", 6, 5, 0, RGB(225, 195, 110) }, { "Apple Seeds", "Apple", 15, 8, 1, RGB(200, 40, 35) },
    { "Pear Seeds", "Pear", 15, 8, 1, RGB(200, 200, 80) }, { "Peach Seeds", "Peach", 15, 9, 1, RGB(240, 160, 110) },
    { "Orange Seeds", "Orange", 16, 10, 1, RGB(240, 140, 30) }, { "Lemon Seeds", "Lemon", 10, 10, 1, RGB(245, 225, 60) },
    { "Pecan Seeds", "Pecan", 8, 12, 1, RGB(130, 90, 50) },
};
#define CROP_N (int)(sizeof crops / sizeof crops[0])

int farm_seed_pick = -1; // crop the Hoe's Plant mode chose, -1 = the first seeds you carry
// k-th seed type you carry (0-based), or NULL; its crop index goes in *crop.
const char *FarmCarriedSeed(int k, int *crop) {
    for (int i = 0; i < CROP_N; i++) if (GetMaterialCount(crops[i].seed) > 0 && k-- == 0) { if (crop) *crop = i; return crops[i].seed; }
    return NULL;
}

int CropHeal(const char *name) {
    for (int i = 0; i < CROP_N; i++) if (!strcmp(name, crops[i].crop)) return crops[i].heal;
    return 0;
}
static const Crop *PlotCrop(const FarmPlot *p) { return p->pad[0] > 0 && p->pad[0] <= CROP_N ? &crops[p->pad[0] - 1] : NULL; }

// 0 tilled, then 1-3 growing, 4 ripe, spread over the crop's days.
static int PlotStage(const FarmPlot *p) {
    if (!p->planted) return 0;
    const Crop *c = PlotCrop(p);
    int need = c ? c->days : RIPE_STAGE - 1;
    int days = (GameDayOfYear() - p->planted_day + DAYS_PER_YEAR) % DAYS_PER_YEAR;
    return days >= need ? RIPE_STAGE : 1 + days * (RIPE_STAGE - 1) / need;
}

static FarmPlot *FindPlot(int x, int y) {
    for (int i = 0; i < MAX_FARM_PLOTS; i++)
        if (farm_plots[i].active && farm_plots[i].screen_id == current_screen_index && farm_plots[i].x == x && farm_plots[i].y == y)
            return &farm_plots[i];
    return NULL;
}

static int FarmableBiome(void) {
    switch (current_biome) {
        case BIOME_PRAIRIE: case BIOME_GRASSLANDS: case BIOME_FOREST: case BIOME_SWAMP:
        case BIOME_ISLAND: case BIOME_LAKE: case BIOME_RIVER: return !in_cave;
        default: return 0;
    }
}

// X on an existing plot: plant the first seeds you carry, check growth or harvest.
int TryFarmPlot(int x, int y) {
    FarmPlot *p = FindPlot(x, y);
    if (!p) return 0;
    int stage = PlotStage(p);
    if (stage == 0) {
        int pick = farm_seed_pick >= 0 && farm_seed_pick < CROP_N && GetMaterialCount(crops[farm_seed_pick].seed) > 0 ? farm_seed_pick : -1;
        for (int i = 0; i < CROP_N && pick < 0; i++) if (GetMaterialCount(crops[i].seed) > 0) pick = i;
        if (pick >= 0) ConsumeMaterialFromInventory(crops[pick].seed, 1);
        else if (!ConsumeMaterialFromInventory("Seeds", 1)) { strcpy(arpg_action_log, "FARM: Tilled soil. Buy seeds at the merchant (turnip, carrot, potato, cabbage, wheat, or apple, pear, peach, orange, lemon and pecan trees)."); return 1; }
        else pick = (p->x + p->y) & 1; // plain Seeds: turnips or carrots
        p->planted = 1; p->planted_day = GameDayOfYear(); p->pad[0] = (int8_t)(pick + 1);
        RecalculateCarriedWeight();
        NoteQuestPlanted();
        sprintf(arpg_action_log, crops[pick].tree ? "FARM: Planted a %s tree. It bears fruit in %d days, then again and again." : "FARM: Planted %s. Ready in %d days.", crops[pick].crop, crops[pick].days);
        return 1;
    }
    const Crop *c = PlotCrop(p);
    const char *name = c ? c->crop : ((p->x + p->y) & 1) ? "Carrot" : "Turnip";
    if (stage < RIPE_STAGE) { sprintf(arpg_action_log, "FARM: The %s is growing (stage %d of %d).", name, stage, RIPE_STAGE); return 1; }
    int tree = c && c->tree, n = tree ? 3 + rand() % 3 : 2 + rand() % 2, seeds = tree ? rand() % 2 : n + rand() % 2;
    AddStackableItem(name, "Food", n);
    if (seeds) AddStackableItem(c ? c->seed : "Seeds", "Material", seeds);
    RecalculateCarriedWeight();
    if (tree) p->planted_day = (GameDayOfYear() - c->days * 2 / 3 + DAYS_PER_YEAR) % DAYS_PER_YEAR; // fruits again before long
    else p->planted = 0;
    sprintf(arpg_action_log, "FARM: Picked %d %s%s and kept %d seeds.", n, name, n > 1 ? "s" : "", seeds);
    return 1;
}

// X with a Hoe on bare ground tills a new plot.
int TryTillGround(int x, int y) {
    if (!ToolEquipped("Hoe") || !FarmableBiome() || FindPlot(x, y)) return 0;
    if (x < 1 || y < 1 || x >= MAP_SIZE - 1 || y >= MAP_SIZE - 1 || VISUAL_MAP[y][x] != 0) return 0;
    int near_home = 0; // only your homestead or villagers' farmland can be tilled
    for (int i = 0; i < 5 && !near_home; i++) {
        fx hx, hy;
        if (VillageHomeCentre(i, &hx, &hy) && FxMul(hx - FxI(x), hx - FxI(x)) + FxMul(hy - FxI(y), hy - FxI(y)) < FxI(49)) near_home = 1;
    }
    if (!near_home) return 0;
    for (int i = 0; i < MAX_FARM_PLOTS; i++) if (!farm_plots[i].active) {
        if (!ToolTire(TOOL_TILL_STAMINA)) return 1;
        farm_plots[i] = (FarmPlot){ 1, current_screen_index, 0, 0, (int8_t)x, (int8_t)y, { 0, 0 } };
        strcpy(arpg_action_log, "FARM: Tilled the soil. Press X with Seeds to plant.");
        return 1;
    }
    sprintf(arpg_action_log, "FARM: You can't tend more than %d plots.", MAX_FARM_PLOTS);
    return 1;
}

static COLORREF Dim(int r, int g, int b, fx a) { return RGB(FxTrunc(r * a), FxTrunc(g * a), FxTrunc(b * a)); }

static void Fill(HDC hdc, COLORREF c, POINT *pts, int n) {
    HBRUSH br = CreateSolidBrush(c); HGDIOBJ old = SelectObject(hdc, br);
    Polygon(hdc, pts, n);
    SelectObject(hdc, old); DeleteObject(br);
}

void DrawFarmPlots(HDC hdc) {
    fx a = FxAbs(FxSin(day_night_cycle_accumulator));
    if (a < FX(0.35)) a = FX(0.35);
    HGDIOBJ old_pen = SelectObject(hdc, GetStockObject(NULL_PEN));
    for (int i = 0; i < MAX_FARM_PLOTS; i++) {
        FarmPlot *p = &farm_plots[i];
        if (!p->active || p->screen_id != current_screen_index) continue;
        int sx, sy; GetIsoCoords(FxI(p->x), FxI(p->y), &sx, &sy);
        int hw = TILE_WIDTH / 2 - 4, hh = TILE_HEIGHT / 2 - 2, cy = sy + TILE_HEIGHT / 2;
        POINT soil[] = { { sx, cy - hh }, { sx + hw, cy }, { sx, cy + hh }, { sx - hw, cy } };
        Fill(hdc, Dim(110, 72, 40, a), soil, 4);
        HPEN furrow = CreatePen(PS_SOLID, 1, Dim(70, 44, 24, a)); SelectObject(hdc, furrow);
        for (int k = -1; k <= 1; k++) { MoveToEx(hdc, sx - hw / 2 + k * 10, cy - hh / 2 + k * 5, NULL); LineTo(hdc, sx + hw / 2 + k * 10, cy + hh / 2 + k * 5); }
        SelectObject(hdc, GetStockObject(NULL_PEN)); DeleteObject(furrow);
        int stage = PlotStage(p);
        if (stage == 0) continue;
        const Crop *cr = PlotCrop(p);
        if (cr && cr->tree) { // a young fruit tree: trunk, round crown, fruit once ripe
            int h = 4 + stage * 5;
            HPEN tp = CreatePen(PS_SOLID, 2, Dim(110, 80, 55, a)); SelectObject(hdc, tp);
            MoveToEx(hdc, sx, cy, NULL); LineTo(hdc, sx, cy - h);
            SelectObject(hdc, GetStockObject(NULL_PEN)); DeleteObject(tp);
            if (stage >= 2) Fill(hdc, Dim(70, 140, 60, a), (POINT[]){ { sx, cy - h - 4 - stage * 2 }, { sx + 3 + stage * 2, cy - h }, { sx, cy - h + 4 }, { sx - 3 - stage * 2, cy - h } }, 4);
            if (stage == RIPE_STAGE) for (int k = 0; k < 4; k++) {
                int fx_ = sx - 6 + k * 4, fy = cy - h - 2 + (k & 1) * 3;
                Fill(hdc, Dim(GetRValue(cr->fruit), GetGValue(cr->fruit), GetBValue(cr->fruit), a), (POINT[]){ { fx_ - 1, fy - 1 }, { fx_ + 2, fy - 1 }, { fx_ + 2, fy + 2 }, { fx_ - 1, fy + 2 } }, 4);
            }
            continue;
        }
        for (int k = -1; k <= 1; k++) {
            int px = sx + k * 12, py = cy + k * 6;
            if (stage == 1) { Fill(hdc, Dim(200, 180, 120, a), (POINT[]){ { px - 1, py - 1 }, { px + 1, py - 1 }, { px + 1, py + 1 }, { px - 1, py + 1 } }, 4); continue; }
            int h = stage == 2 ? 4 : stage == 3 ? 8 : 10;
            if (stage == RIPE_STAGE) {
                HBRUSH root = CreateSolidBrush(Dim(220, 200, 230, a)); HGDIOBJ ob = SelectObject(hdc, root);
                Ellipse(hdc, px - 4, py - 3, px + 4, py + 3);
                SelectObject(hdc, ob); DeleteObject(root);
            }
            Fill(hdc, Dim(60, 160, 60, a), (POINT[]){ { px, py }, { px - 4, py - h }, { px - 1, py - h + 2 } }, 3);
            Fill(hdc, Dim(80, 185, 70, a), (POINT[]){ { px, py }, { px + 4, py - h }, { px + 1, py - h + 2 } }, 3);
        }
    }
    SelectObject(hdc, old_pen);
}
