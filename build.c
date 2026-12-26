// Build mode (B on the keyboard, or hold Back and press A on the pad). The
// equipped tool works on the spot in front of the hero, shown by a ghost
// outline: green when it will work, red when something is missing.
//   Hammer: feed Wood and Stone into a ruined cabin until it stands again, or
//           with House Supplies mark out your own house.
//   Shovel: rebuild an old well with Stone and Wood, dig a dirt path or fill one in.
//   Hoe:    till a farm plot.
// The axe and pickaxe work as usual. Repairs live in a fixed table of 24 sites
// (12 bytes each) that is saved with the game.
#include "game.h"
#include "inventory.h"
#include "farming.h"
#include "physics.h"
#include "worldlife.h"
#include "afkview.h"
#include "combat.h"
#include "render_world.h"

#define MAX_REPAIRS 24
#define REPAIR_MAGIC 0x52504552 // "REPR"
typedef struct { int32_t screen; uint8_t x, y, kind, wood, stone, pad[3]; } RepairSite; // kind is the prop kind + 1, 0 = free
typedef struct { uint8_t wood, stone, wood_step, stone_step; } RepairNeed;
static const RepairNeed cabin_need = { 40, 20, 5, 3 }, well_need = { 5, 15, 1, 4 };
static RepairSite repairs[MAX_REPAIRS];
int build_mode = 0;

enum { BA_NONE, BA_CABIN, BA_WELL, BA_HOUSE, BA_DIG, BA_FILL, BA_TILL };
typedef struct { int action, ok, ghost, c, r, prop; fx x0, y0, x1, y1; char text[112]; } BuildAim;

static const RepairNeed *NeedFor(int kind) { return kind == PROP_SHACK ? &cabin_need : &well_need; }
static int Min(int a, int b) { return a < b ? a : b; }

static RepairSite *FindRepair(int screen, int x, int y, int kind) {
    for (int i = 0; i < MAX_REPAIRS; i++) {
        RepairSite *r = &repairs[i];
        if (r->kind == kind + 1 && r->screen == screen && r->x == x && r->y == y) return r;
    }
    return NULL;
}

static int Pct(const RepairSite *r, int kind) {
    if (!r) return 0;
    const RepairNeed *n = NeedFor(kind);
    return Min(r->wood, n->wood) * 50 / n->wood + Min(r->stone, n->stone) * 50 / n->stone;
}

int BuildRepairPct(int x, int y, int kind) { return in_cave ? 0 : Pct(FindRepair(current_screen_index, x, y, kind), kind); }

// A free slot, else the least-finished repair; finished buildings are never dropped.
static int PickRepairSlot(void) {
    int best = -1, best_pct = 100;
    for (int i = 0; i < MAX_REPAIRS && best_pct >= 0; i++) {
        int p = repairs[i].kind ? Pct(&repairs[i], repairs[i].kind - 1) : -1;
        if (p < best_pct) { best = i; best_pct = p; }
    }
    return best;
}
static RepairSite *NewRepair(int x, int y, int kind) {
    int best = PickRepairSlot();
    if (best < 0) return NULL;
    RepairSite *r = &repairs[best];
    memset(r, 0, sizeof(*r));
    r->screen = current_screen_index; r->x = (uint8_t)x; r->y = (uint8_t)y; r->kind = (uint8_t)(kind + 1);
    return r;
}

static int BuildActive(void) {
    return build_mode && !in_cave && inside_home < 0 && !HeroAfloat() && !HeroMounted() && !is_character_creation;
}

static const char *HeldTool(void) {
    static const char *const tools[4] = { "Hammer", "Shovel", "Hoe", "Pickaxe" };
    for (int i = 0; i < 4; i++) if (ToolEquipped(tools[i])) return tools[i];
    return NULL;
}

static void AimTile(BuildAim *a, int c, int r) { a->ghost = 1; a->x0 = FxI(c); a->y0 = FxI(r); a->x1 = FxI(c + 1); a->y1 = FxI(r + 1); }

static void AimHouse(BuildAim *a, fx hx, fx hy) {
    a->action = BA_HOUSE; a->ghost = 1;
    a->x0 = hx - HOME_HALF_X - HOME_FEET_OFFSET; a->x1 = hx + HOME_HALF_X - HOME_FEET_OFFSET;
    a->y0 = hy - HOME_HALF_Y - HOME_FEET_OFFSET; a->y1 = hy + HOME_HALF_Y - HOME_FEET_OFFSET;
}

// What X would do right now, for the ghost, the banner and the action itself.
static void Aim(BuildAim *a) {
    memset(a, 0, sizeof(*a));
    a->c = FxTrunc(player_x + facing_x); a->r = FxTrunc(player_y + facing_y); a->prop = -1;
    const char *tool = HeldTool();
    if (!tool) { strcpy(a->text, "equip a Hammer, Shovel or Hoe in the inventory"); return; }
    int hammer = !strcmp(tool, "Hammer"), shovel = !strcmp(tool, "Shovel");
    if (hammer || shovel) {
        int px, py, kind, want = hammer ? PROP_SHACK : PROP_WELL;
        for (int i = 0; WorldPropTile(i, &px, &py, &kind); i++) {
            if (kind != want) continue;
            fx half = kind == PROP_SHACK ? FxI(1) : FX(0.5), reach = kind == PROP_SHACK ? FX(2.4) : FX(1.8);
            fx dx = FxI(px) + half - player_x, dy = FxI(py) + half - player_y;
            if (FxMul(dx, dx) + FxMul(dy, dy) > FxMul(reach, reach)) continue;
            const RepairNeed *n = NeedFor(kind);
            RepairSite *s = FindRepair(current_screen_index, px, py, kind);
            int pct = Pct(s, kind), w = s ? Min(s->wood, n->wood) : 0, st = s ? Min(s->stone, n->stone) : 0;
            const char *what = kind == PROP_SHACK ? "cabin" : "well";
            a->action = kind == PROP_SHACK ? BA_CABIN : BA_WELL; a->c = px; a->r = py; a->prop = kind; a->ghost = 1;
            a->x0 = FxI(px); a->y0 = FxI(py); a->x1 = FxI(px) + half * 2; a->y1 = FxI(py) + half * 2;
            if (pct >= 100) { snprintf(a->text, sizeof(a->text), "this %s is rebuilt", what); return; }
            a->ok = (w < n->wood && GetMaterialCount("Wood") > 0) || (st < n->stone && GetMaterialCount("Stone") > 0);
            snprintf(a->text, sizeof(a->text), "repair the %s, %d%%  (Wood %d/%d, Stone %d/%d)", what, pct, w, n->wood, st, n->stone);
            return;
        }
    }
    if (hammer) {
        fx hx, hy;
        if (player_home[0] == 1 && PlayerHomeCentre(&hx, &hy)) {
            AimHouse(a, hx, hy); a->ok = 1;
            strcpy(a->text, "try another front for your house");
        } else if (!player_home[0] && HasInventoryItem("House Supplies")) {
            AimHouse(a, player_x + HOME_FEET_OFFSET, player_y + HOME_FEET_OFFSET - HOME_HALF_Y - FX(0.9));
            a->ok = village_npc_count == 0 && current_biome != BIOME_CASTLE;
            strcpy(a->text, a->ok ? "mark out your house here" : "no house plots inside a village");
        } else strcpy(a->text, "face a ruined cabin, or carry House Supplies to place a house");
        return;
    }
    int open = a->c >= 1 && a->r >= 1 && a->c < MAP_SIZE - 1 && a->r < MAP_SIZE - 1 &&
               VISUAL_MAP[a->r][a->c] == 0 && !BridgeAt(a->c, a->r);
    if (shovel) {
        if (!open) { strcpy(a->text, "dig on open ground"); return; }
        AimTile(a, a->c, a->r);
        a->action = tool_mode ? BA_FILL : BA_DIG;
        a->ok = (a->action == BA_FILL) == (FootpathAt(a->c, a->r) != 0);
        strcpy(a->text, a->action == BA_FILL ? (a->ok ? "fill in the path" : "no path here to fill (G: Dig mode)") : (a->ok ? "dig a dirt path" : "already a path (G: Fill mode)"));
        return;
    }
    if (!strcmp(tool, "Hoe")) {
        if (!open) { strcpy(a->text, "till open ground near a home"); return; }
        AimTile(a, a->c, a->r); a->ok = 1; a->action = BA_TILL;
        if (tool_mode > 0) snprintf(a->text, sizeof(a->text), "plant %s on a tilled plot (G: next seeds)", FarmCarriedSeed(tool_mode - 1, NULL));
        else strcpy(a->text, "till a farm plot near a home (G: pick seeds)");
        return;
    }
    snprintf(a->text, sizeof(a->text), "the %s works as usual", tool);
}

static int FeedRepair(const BuildAim *a) {
    const RepairNeed *n = NeedFor(a->prop);
    const char *what = a->prop == PROP_SHACK ? "cabin" : "well";
    RepairSite *s = FindRepair(current_screen_index, a->c, a->r, a->prop);
    if (Pct(s, a->prop) >= 100) { snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILD: This %s is already rebuilt.", what); return 1; }
    int w_left = n->wood - (s ? Min(s->wood, n->wood) : 0), s_left = n->stone - (s ? Min(s->stone, n->stone) : 0);
    int w = Min(Min(GetMaterialCount("Wood"), n->wood_step), w_left);
    int st = Min(Min(GetMaterialCount("Stone"), n->stone_step), s_left);
    if (w <= 0 && st <= 0) {
        snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILD: The %s still needs %d Wood and %d Stone. Gather some and come back.", what, w_left, s_left);
        return 1;
    }
    if (!s && PickRepairSlot() < 0) { strcpy(arpg_action_log, "BUILD: Too many buildings on the go. Finish one first."); return 1; }
    if (!ToolTire(TOOL_BUILD_STAMINA)) return 1;
    if (!s) s = NewRepair(a->c, a->r, a->prop);
    if (w > 0) { ConsumeMaterialFromInventory("Wood", w); s->wood = (uint8_t)(s->wood + w); } else w = 0;
    if (st > 0) { ConsumeMaterialFromInventory("Stone", st); s->stone = (uint8_t)(s->stone + st); } else st = 0;
    RecalculateCarriedWeight();
    fx half = a->prop == PROP_SHACK ? FxI(1) : FX(0.5);
    SpawnTreeDebris(FxI(a->c) + half, FxI(a->r) + half);
    int pct = Pct(s, a->prop);
    if (pct >= 100) {
        strcpy(arpg_action_log, a->prop == PROP_SHACK ? "BUILD: The cabin stands again! Roof on, door hung, smoke from the chimney."
                                                      : "BUILD: The well is rebuilt, with a roof and a bucket. Clean water here again.");
        AddLegend(a->prop == PROP_SHACK ? "rebuilt a ruined cabin" : "rebuilt an old well");
    } else snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILD: %d Wood and %d Stone into the %s - %d%% rebuilt.", w, st, what, pct);
    return 1;
}

void ToggleBuildMode(void) {
    if (!build_mode && (in_cave || inside_home >= 0 || HeroAfloat() || HeroMounted())) {
        strcpy(arpg_action_log, "BUILD: Not here. Build mode works on dry ground outside.");
        return;
    }
    build_mode = !build_mode;
    if (!build_mode) { strcpy(arpg_action_log, "BUILD MODE: Off."); return; }
    const char *t = HeldTool();
    snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILD MODE: %s%s. Hammer repairs cabins or places your house, Shovel fixes wells and digs paths, Hoe tills.",
             t ? t : "No tool equipped", t ? " in hand" : "");
}

int BuildModeInteract(void) {
    if (!BuildActive()) return 0;
    BuildAim a; Aim(&a);
    switch (a.action) {
    case BA_CABIN: case BA_WELL: return FeedRepair(&a);
    case BA_HOUSE:
        if (!HomeBuildInteract()) strcpy(arpg_action_log, "BUILD: No room for a house here. Try open ground away from villages and castles.");
        return 1;
    case BA_DIG: case BA_FILL:
        if (!a.ok) { snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILD: %s.", a.text); return 1; }
        if (!ToolTire(TOOL_DIG_STAMINA)) return 1;
        SetFootpath(a.c, a.r, a.action == BA_DIG);
        strcpy(arpg_action_log, a.action == BA_DIG ? "BUILD: Dug a stretch of dirt path. Walk it or the grass takes it back." : "BUILD: Filled the path back in with turf.");
        return 1;
    case BA_TILL:
        SyncToolMode();
        if (TryFarmPlot(a.c, a.r)) return 1;
        if (tool_mode > 0) strcpy(arpg_action_log, "FARM: Plant mode only sows tilled plots. Press G until Till to till new ground.");
        else if (!TryTillGround(a.c, a.r)) strcpy(arpg_action_log, "FARM: Only ground near your house or a village home can be tilled.");
        return 1;
    }
    const char *t = HeldTool();
    if (t ? !strcmp(t, "Pickaxe") : ToolEquipped("Axe")) return 0; // mining and chopping work as usual
    if (FindNearbyCampfire(FX(1.6)) >= 0 || IsNearBedroll()) return 0; // tend the fire or rest as usual
    snprintf(arpg_action_log, sizeof(arpg_action_log), "BUILD: %c%s.", toupper((unsigned char)a.text[0]), a.text + 1);
    return 1;
}

// The ghost outline on the ground, drawn in world space before the zoom.
void DrawBuildGhost(HDC hdc) {
    if (!BuildActive() || AfkViewActive()) return;
    BuildAim a; Aim(&a);
    if (!a.ghost) return;
    POINT q[4];
    fx gx[4] = { a.x0, a.x1, a.x1, a.x0 }, gy[4] = { a.y0, a.y0, a.y1, a.y1 };
    for (int k = 0; k < 4; k++) { int sx, sy; GetIsoCoords(gx[k], gy[k], &sx, &sy); q[k].x = sx; q[k].y = sy; }
    COLORREF col = a.ok ? RGB(120, 235, 140) : RGB(235, 110, 90);
    HPEN pen = CreatePen(PS_SOLID, 2 + (int)(GetTickCount() / 300 % 2), col);
    HGDIOBJ op = SelectObject(hdc, pen), ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Polygon(hdc, q, 4);
    SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(pen);
}

// The banner near the top: the tool in hand and what X will do.
void DrawBuildBanner(HDC hdc) {
    if (!BuildActive()) return;
    BuildAim a; Aim(&a);
    const char *t = HeldTool();
    char line[200];
    char m[64]; ToolModeText(m, sizeof(m));
    snprintf(line, sizeof(line), "BUILD MODE  |  %s: %s  |  G mode, B to leave", t ? m : "No tool", a.text);
    int w = 720, x = WINDOW_WIDTH / 2 - w / 2, y = 112;
    FillRectAlpha(hdc, x, y, w, 26, RGB(18, 22, 30), 200);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, a.ok ? RGB(150, 240, 160) : RGB(240, 220, 150));
    RECT r = { x, y + 4, x + w, y + 24 };
    DrawText(hdc, line, -1, &r, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

// --- Save block -------------------------------------------------------------------------
int BuildSave(FILE *f) {
    int32_t m = REPAIR_MAGIC;
    return fwrite(&m, sizeof(m), 1, f) == 1 && fwrite(repairs, sizeof(repairs), 1, f) == 1;
}

void BuildReset(void) { memset(repairs, 0, sizeof(repairs)); build_mode = 0; }

int BuildLoad(FILE *f) {
    static RepairSite in[MAX_REPAIRS];
    int32_t m;
    if (fread(&m, sizeof(m), 1, f) != 1 || m != REPAIR_MAGIC || fread(in, sizeof(in), 1, f) != 1) return 0;
    for (int i = 0; i < MAX_REPAIRS; i++)
        if (in[i].kind > PROP_SHACK + 1 || in[i].x >= MAP_SIZE || in[i].y >= MAP_SIZE) memset(&in[i], 0, sizeof(in[i]));
    memcpy(repairs, in, sizeof(repairs));
    return 1;
}
