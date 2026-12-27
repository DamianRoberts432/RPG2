// The named folk of Elysium and its sister town. Each has a job, a safe route
// to work, HP they guard closely, and a place on the world map at every hour.
// Twelve fixed slots and short routes: a few hundred bytes in all.
#include "game.h"

#define FOLK_PER_TOWN 6
#define FOLK_N (FOLK_PER_TOWN * 2)
#define ROUTE_MAX 40
#define REACH_MAX 12
#define WIN (2 * REACH_MAX + 1)
#define FOLK_TRAVELLER 100
#define FOLK_WARDEN 101
#define ROW_H 17
enum { J_FISH, J_WOOD, J_MINE, J_FARM, J_WATER, J_WATCH };
enum { FS_SLEEP, FS_HOME, FS_REST, FS_GO, FS_WORK, FS_BACK };

extern int map_cursor_x, map_cursor_y;

static const char *const folk_name[FOLK_N] = { "Wren", "Garrick", "Mara", "Old Hob", "Tilda", "Dunstan",
                                               "Ivo", "Bess", "Corin", "Nell", "Rufus", "Agna" };
static const char *const job_name[FOLK_PER_TOWN] = { "fisher", "woodcutter", "miner", "farmer", "water carrier", "watchman" };
static const char *const job_line[FOLK_PER_TOWN] = {
    "The fish bite best at the far bank.", "Good timber close by, if you know where to look.", "There's iron in those hills.",
    "The turnips like this weather.", "Water for the whole street, every morning.", "I keep the watch, so you can sleep." };

static int16_t folk_hp[FOLK_N];
static uint8_t folk_rest[FOLK_N], folk_live[FOLK_N];
static DWORD folk_live_at[FOLK_N];
static int32_t folk_stamp = -1;
static int folk_ready = 0, routes_ok = 0, folk_pick = -1;
static uint8_t route_x[FOLK_N][ROUTE_MAX], route_y[FOLK_N][ROUTE_MAX], route_n[FOLK_N];
static char folk_line[FOLK_N][80];

static void FolkInit(void) {
    if (folk_ready) return;
    for (int f = 0; f < FOLK_N; f++) { folk_hp[f] = 100; folk_rest[f] = 0; }
    folk_ready = 1;
}
static int TownCell(int t, int *gx, int *gy) {
    if (t == 0) { *gx = elysium_gx; *gy = elysium_gy; return elysium_gx >= 0; }
    return WorldSisterTown(gx, gy);
}

// --- Routes: the safest way from home to work --------------------------------------
static int Wants(int job, int b) {
    if (job == J_FISH) return b == BIOME_LAKE || b == BIOME_RIVER || b == BIOME_SWAMP || b == BIOME_OASIS;
    if (job == J_WOOD) return b == BIOME_FOREST;
    if (job == J_MINE) return b == BIOME_MOUNTAIN;
    return 0;
}
static int Reach(int job) { return job == J_FISH ? REACH_MAX : job == J_WOOD ? 2 : job == J_MINE ? 3 : 0; } // woodcutters and miners stay close
// Roads and towns are safest, open land next; swamps and mountains are slow and
// dangerous, and nobody walks into the open sea.
static int StepCost(int gx, int gy) {
    int b = WorldBiomeAt(gx, gy);
    if (b < 0 || b == BIOME_OCEAN) return 0;
    if (WorldRoadBits(gx, gy) || WorldIsTown(gx, gy)) return 1;
    if (b == BIOME_MOUNTAIN || b == BIOME_SWAMP) return 6;
    if (b == BIOME_LAKE || b == BIOME_RIVER) return 3;
    return 2;
}
static void BuildRoute(int f) {
    static int16_t dist[WIN * WIN], prev[WIN * WIN], path[WIN * WIN];
    static uint8_t done[WIN * WIN];
    int tx, ty, job = f % FOLK_PER_TOWN, R = Reach(job), S = 2 * R + 1, n = S * S, best = -1, m = 0;
    route_n[f] = 0;
    if (!TownCell(f / FOLK_PER_TOWN, &tx, &ty)) return;
    route_x[f][0] = (uint8_t)tx; route_y[f][0] = (uint8_t)ty; route_n[f] = 1;
    if (!R) return;
    for (int k = 0; k < n; k++) { dist[k] = 32767; prev[k] = -1; done[k] = 0; }
    dist[R * S + R] = 0;
    for (int it = 0; it < n; it++) { // Dijkstra over the small window round the town
        int u = -1;
        for (int k = 0; k < n; k++) if (!done[k] && dist[k] < 32767 && (u < 0 || dist[k] < dist[u])) u = k;
        if (u < 0) break;
        done[u] = 1;
        int ux = tx - R + u % S, uy = ty - R + u / S;
        if (u != R * S + R && Wants(job, WorldBiomeAt(ux, uy)) && WorldSiteAt(ux, uy) == SITE_NONE) { best = u; break; }
        for (int d = 0; d < 4; d++) {
            int vx = ux + (d == 0) - (d == 1), vy = uy + (d == 2) - (d == 3), lx = vx - tx + R, ly = vy - ty + R;
            if (lx < 0 || ly < 0 || lx >= S || ly >= S || vx < 0 || vy < 0 || vx >= META_GRID_SIZE || vy >= META_GRID_SIZE) continue;
            int c = StepCost(vx, vy), v = ly * S + lx;
            if (c && !done[v] && dist[u] + c < dist[v]) { dist[v] = (int16_t)(dist[u] + c); prev[v] = (int16_t)u; }
        }
    }
    if (best < 0) return; // nothing suitable nearby: they work in town
    for (int k = best; k >= 0 && m < WIN * WIN; k = prev[k]) path[m++] = (int16_t)k;
    if (m > ROUTE_MAX) return;
    route_n[f] = 0;
    for (int k = m - 1; k >= 0; k--) { route_x[f][route_n[f]] = (uint8_t)(tx - R + path[k] % S); route_y[f][route_n[f]++] = (uint8_t)(ty - R + path[k] / S); }
}
static void Routes(void) {
    FolkInit();
    if (routes_ok) return;
    for (int f = 0; f < FOLK_N; f++) {
        BuildRoute(f);
        snprintf(folk_line[f], sizeof(folk_line[f]), "%s: %s", folk_name[f], job_line[f % FOLK_PER_TOWN]);
    }
    routes_ok = 1;
}
void FolkWorldChanged(void) { routes_ok = 0; }

// --- The day: sleep, walk out, work, walk home ---------------------------------------
static int Minute(void) { int h, m; GetGameClock(&h, &m); return h * 60 + m; }
static int StateAt(int f, int t, int *step) {
    int n = route_n[f];
    *step = 0;
    if (folk_rest[f]) return FS_REST;
    if (f % FOLK_PER_TOWN == J_WATCH) return t >= 1080 || t < 360 ? FS_WORK : t < 840 ? FS_SLEEP : FS_HOME;
    if (t < 360 || t >= 1260) return FS_SLEEP;
    if (t < 480) { if (n < 2) return FS_WORK; *step = (t - 360) * (n - 1) / 120; return FS_GO; }
    if (t < 1020) { *step = n - 1; return FS_WORK; }
    if (t < 1140) { if (n < 2) return FS_HOME; *step = (n - 1) - (t - 1020) * (n - 1) / 120; return FS_BACK; }
    return FS_HOME;
}
static int State(int f, int *step) { return StateAt(f, Minute(), step); }
static int FolkCell(int f, int *gx, int *gy) {
    int s; if (!route_n[f]) return 0;
    State(f, &s);
    *gx = route_x[f][s]; *gy = route_y[f][s];
    return 1;
}
static int Listed(int f) {
    int gx, gy;
    if (!route_n[f]) return 0;
    if (f < FOLK_PER_TOWN) return 1;
    return TownCell(1, &gx, &gy) && (map_poi[gy][gx] & POI_CASTLE); // the sister town's folk, once you've been there
}

// Healing: resting at home brings back 10 HP a game hour, working 2.
void FolkHurt(int f, int dmg) {
    if (f < 0 || f >= FOLK_N) return;
    int was = folk_hp[f];
    folk_hp[f] = (int16_t)(folk_hp[f] - dmg < 1 ? 1 : folk_hp[f] - dmg);
    if (folk_hp[f] < 50) {
        folk_rest[f] = 1;
        if (was >= 50) snprintf(arpg_action_log, sizeof(arpg_action_log), "TOWNSFOLK: %s is hurt and runs for home to heal!", folk_name[f]);
    }
}
int FolkWeak(int f) { return f >= 0 && f < FOLK_N && folk_hp[f] < 50; }
void FolkLive(int f, int what) { if (f >= 0 && f < FOLK_N) { folk_live[f] = (uint8_t)what; folk_live_at[f] = GetTickCount(); } }

// --- On this screen -----------------------------------------------------------------------
static int8_t npc_folk[MAX_NPCS];
static uint8_t npc_out[MAX_NPCS];
static int folk_screen = -1, trav_a = 0, trav_b = 1, trav_leg = 0;
int VillageNpcsHere(void) { int n = 0; for (int i = 0; i < village_npc_count; i++) n += npc_folk[i] < 0 && village_npcs[i].type != TUTOR_NPC; return n; } // not counting folk passing through, or a lone master
int FolkOfNpc(int i) { return folk_screen == current_screen_index && i >= 0 && i < village_npc_count ? npc_folk[i] : -1; }
static int OpenScreen(void) { return !in_cave && (current_screen_index < 20000 || current_screen_index >= 30000); }
static int ShouldBeHere(int f) {
    int s, st = State(f, &s), gx, gy;
    return OpenScreen() && st != FS_SLEEP && st != FS_REST && FolkCell(f, &gx, &gy) && gx == screen_grid_x && gy == screen_grid_y;
}
static int Facing(fx dx, fx dy) { return FxAbs(dx) > FxAbs(dy) ? (dx < 0 ? FACE_LEFT : FACE_RIGHT) : (dy < 0 ? FACE_UP : FACE_DOWN); }
static int Sign(int v) { return (v > 0) - (v < 0); }
// Nearest spot within 6 tiles of (c, r) where someone can stand.
static int FindOpen(int *c, int *r) {
    for (int rad = 0; rad <= 6; rad++)
        for (int dy = -rad; dy <= rad; dy++) for (int dx = -rad; dx <= rad; dx++) {
            if (abs(dx) != rad && abs(dy) != rad) continue;
            int x = *c + dx, y = *r + dy;
            if (x < 3 || y < 3 || x > MAP_SIZE - 4 || y > MAP_SIZE - 4) continue;
            if (PlayerCanStandAt(FxI(x) + FX(0.5), FxI(y) + FX(0.5))) { *c = x; *r = y; return 1; }
        }
    return 0;
}
// The middle of the screen edge facing the neighbouring cell (dx, dy).
static void EdgeTile(int dx, int dy, int *c, int *r) {
    *c = dx > 0 ? MAP_SIZE - 4 : dx < 0 ? 3 : MAP_SIZE / 2;
    *r = dy > 0 ? MAP_SIZE - 4 : dy < 0 ? 3 : MAP_SIZE / 2;
}
static int WalkTo(NPCEntity *n, fx gx, fx gy, fx speed) {
    fx dx = gx - n->x, dy = gy - n->y, d = FxLen(dx, dy);
    if (d < FX(0.25)) return 1;
    fx nx = n->x + FxMul(FxDiv(dx, d), speed), ny = n->y + FxMul(FxDiv(dy, d), speed);
    if (PlayerCanStandAt(nx, ny)) { n->x = nx; n->y = ny; }
    else if (PlayerCanStandAt(nx, n->y)) n->x = nx;
    else if (PlayerCanStandAt(n->x, ny)) n->y = ny;
    else { n->x = nx; n->y = ny; } // squeeze past rather than stick for ever
    n->direction = Facing(dx, dy);
    return 0;
}
static int AddNpc(int c, int r, int type, int folk, const char *line) {
    if (!FindOpen(&c, &r)) return -1;
    int i = 0;
    while (i < village_npc_count && !(npc_folk[i] >= 0 && village_npcs[i].type == NPC_GONE)) i++; // reuse the slot of someone who has left
    if (i == village_npc_count) { if (village_npc_count >= MAX_NPCS) return -1; village_npc_count++; }
    fx x = FxI(c) + FX(0.5), y = FxI(r) + FX(0.5);
    village_npcs[i] = (NPCEntity){ x, y, x, y, type, i * 13, FACE_DOWN, line, 90 };
    npc_folk[i] = (int8_t)folk; npc_out[i] = 0;
    NpcResetRoutine(i);
    return i;
}
// Where a townsperson steps onto the screen: from the cell they came from when
// arriving, otherwise at home in town or near the middle of their work screen.
static int SpawnFolk(int f, int arriving) {
    int s, st = State(f, &s), n = route_n[f], from = -1, c = MAP_SIZE / 2 + f % 3 - 1, r = MAP_SIZE / 2 + 2;
    if (arriving) from = st == FS_GO ? s - 1 : st == FS_BACK ? s + 1 : st == FS_WORK && n > 1 ? n - 2 : -1;
    if (from >= 0 && from < n) EdgeTile(route_x[f][from] - screen_grid_x, route_y[f][from] - screen_grid_y, &c, &r);
    else if (WorldIsTown(screen_grid_x, screen_grid_y)) {
        fx hx, hy;
        if (VillageHomeCentre(f % 4, &hx, &hy)) { c = FxTrunc(hx) + (f & 1); r = FxTrunc(hy) + 2; }
    }
    return AddNpc(c, r, f % FOLK_PER_TOWN == J_WATCH ? 2 : 0, f, folk_line[f]);
}

// --- The road between the two towns, once both stand on their own -----------------------
static int OnSisterRoad(int x, int y) {
    int sx, sy, ex = elysium_gx, ey = elysium_gy;
    if (!WorldSisterTown(&sx, &sy) || WorldIsTown(x, y)) return 0;
    return (y == ey && (x - ex) * (x - sx) <= 0) || (x == sx && (y - ey) * (y - sy) <= 0); // Highway(): along Elysium's row, then the sister's column
}
int FolkRoadSafe(void) { return StoryBothStable() && OpenScreen() && current_screen_index < 20000 && OnSisterRoad(screen_grid_x, screen_grid_y); }
static void RoadEnd(int k, fx *x, fx *y) {
    int bits = WorldRoadBits(screen_grid_x, screen_grid_y), seen = 0, c = MAP_SIZE / 2;
    *x = FxI(c); *y = FxI(c);
    for (int b = 0; b < 4; b++) {
        if (!(bits & (1 << b)) || seen++ != k) continue;
        if (b == 0) *y = FxI(3); else if (b == 1) *x = FxI(MAP_SIZE - 4); else if (b == 2) *y = FxI(MAP_SIZE - 4); else *x = FxI(3);
    }
}
static void AddRoadFolk(void) {
    static const char *warden = "Road warden: Keep to the road, friend. Our torches keep it safe from here to Elysium.";
    static const char *trav = "Traveller: Market day in Elysium! The road's safe now, thanks to the wardens.";
    int c = MAP_SIZE / 2;
    fx x, y;
    AddNpc(c - 6, c - 2, 2, FOLK_WARDEN, warden);
    AddNpc(c + 6, c + 1, 2, FOLK_WARDEN, warden);
    trav_a = 0; trav_b = 1; trav_leg = 0;
    RoadEnd(trav_a, &x, &y);
    AddNpc(FxTrunc(x), FxTrunc(y), 0, FOLK_TRAVELLER, trav);
}

void FolkAddNPCs(void) {
    Routes();
    folk_screen = current_screen_index;
    for (int i = 0; i < MAX_NPCS; i++) { npc_folk[i] = -1; npc_out[i] = 0; }
    if (!OpenScreen()) return;
    if (FolkRoadSafe()) AddRoadFolk();
    for (int f = 0; f < FOLK_N; f++) if (ShouldBeHere(f)) SpawnFolk(f, 0);
}
static void FolkSync(void) {
    if (folk_screen != current_screen_index || !OpenScreen()) return;
    int here[FOLK_N] = { 0 };
    for (int i = 0; i < village_npc_count; i++)
        if (npc_folk[i] >= 0 && npc_folk[i] < FOLK_N && village_npcs[i].type != NPC_GONE) here[npc_folk[i]] = i + 1;
    for (int f = 0; f < FOLK_N; f++) {
        int want = ShouldBeHere(f);
        if (want && !here[f]) SpawnFolk(f, 1);
        else if (!want && here[f]) npc_out[here[f] - 1] = 1;
    }
}
void FolkUpdate(void) {
    Routes();
    int now = GameDayOfYear() * 1440 + Minute();
    if (folk_stamp < 0 || now < folk_stamp || now - folk_stamp > 1440) folk_stamp = now;
    while (now - folk_stamp >= 6) {
        folk_stamp += 6;
        for (int f = 0; f < FOLK_N; f++) {
            int s, st = StateAt(f, folk_stamp % 1440, &s), gain = st == FS_REST || st == FS_SLEEP || st == FS_HOME ? 1 : (folk_stamp / 6) % 5 == 0;
            if (folk_hp[f] < 100) folk_hp[f] = (int16_t)(folk_hp[f] + gain);
            if (folk_rest[f] && folk_hp[f] >= 90) folk_rest[f] = 0;
        }
    }
    if (world_frame % 10 == 0) FolkSync();
}

// Moves a townsperson who is passing through, heading off or on the road; the
// ordinary daily routine handles work. Returns 1 when it moved them.
int FolkMove(int i) {
    int f = FolkOfNpc(i);
    if (f < 0 || f == FOLK_WARDEN) return 0;
    NPCEntity *n = &village_npcs[i];
    if (f == FOLK_TRAVELLER) { // into the middle, then out the other end, and back again
        fx x, y; int c = MAP_SIZE / 2;
        if (trav_leg == 0) { x = FxI(c); y = FxI(c); } else RoadEnd(trav_b, &x, &y);
        if (WalkTo(n, x, y, FX(0.03))) { if (trav_leg) { int t = trav_a; trav_a = trav_b; trav_b = t; } trav_leg ^= 1; }
        return 1;
    }
    int s, st = State(f, &s), c, r;
    if (npc_out[i]) { // off to the next cell, or indoors
        int gx = screen_grid_x, gy = screen_grid_y, dx, dy;
        FolkCell(f, &gx, &gy);
        dx = Sign(gx - screen_grid_x); dy = Sign(gy - screen_grid_y);
        fx tx = n->home_x, ty = n->home_y;
        if (dx || dy) { EdgeTile(dx, dy, &c, &r); tx = FxI(c) + FX(0.5); ty = FxI(r) + FX(0.5); }
        if (WalkTo(n, tx, ty, FolkWeak(f) ? FX(0.045) : FX(0.03))) { n->type = NPC_GONE; n->x = n->y = -FxI(100); }
        return 1;
    }
    if (st == FS_GO || st == FS_BACK) { // passing through: on to the next cell's edge
        int next = st == FS_GO ? s + 1 : s - 1;
        if (next < 0 || next >= route_n[f]) return 0;
        EdgeTile(route_x[f][next] - screen_grid_x, route_y[f][next] - screen_grid_y, &c, &r);
        WalkTo(n, FxI(c) + FX(0.5), FxI(r) + FX(0.5), FX(0.03));
        return 1;
    }
    return 0;
}
int FolkActivity(int i) {
    static const int act[FOLK_PER_TOWN] = { NPC_WATER, NPC_CHOP, NPC_MINE, NPC_FARM, NPC_WATER, NPC_IDLE };
    int f = FolkOfNpc(i);
    return f >= 0 && f < FOLK_N ? act[f % FOLK_PER_TOWN] : -1;
}
int FolkTorch(int i) {
    int f = FolkOfNpc(i), h, m; GetGameClock(&h, &m);
    return f == FOLK_WARDEN || (f >= 0 && f < FOLK_N && f % FOLK_PER_TOWN == J_WATCH && (h >= 18 || h < 6));
}
// Monsters go for the nearest townsperson when one is closer than the hero.
fx FolkNearest(fx x, fx y, fx *tx, fx *ty) {
    fx best = FX_MAX;
    if (folk_screen != current_screen_index) return best;
    for (int i = 0; i < village_npc_count; i++) {
        if (npc_folk[i] < 0 || village_npcs[i].type == NPC_GONE) continue;
        fx d = FxLen(village_npcs[i].x - x, village_npcs[i].y - y);
        if (d < best) { best = d; *tx = village_npcs[i].x; *ty = village_npcs[i].y; }
    }
    return best;
}

// --- Map screen: who is where -------------------------------------------------------------
static const char *PlaceWord(int b) {
    switch (b) {
    case BIOME_LAKE: return "the lake"; case BIOME_RIVER: return "the river"; case BIOME_BEACH: return "the shore";
    case BIOME_SWAMP: return "the swamp"; case BIOME_OASIS: return "the oasis"; case BIOME_FOREST: return "the forest";
    case BIOME_MOUNTAIN: return "the hills"; default: return "the fields";
    }
}
static void FolkRow(int f, char *out, size_t n) {
    int s, st = State(f, &s), job = f % FOLK_PER_TOWN, gx = 0, gy = 0, tx = 0, ty = 0, end = route_n[f] - 1, away = end > 0;
    char town[40], what[80];
    FolkCell(f, &gx, &gy);
    TownCell(f / FOLK_PER_TOWN, &tx, &ty);
    TownNameAt(30000 + ty * META_GRID_SIZE + tx, town, sizeof(town));
    const char *place = PlaceWord(WorldBiomeAt(route_x[f][end], route_y[f][end]));
    if (folk_live[f] && GetTickCount() - folk_live_at[f] < 3000) snprintf(what, sizeof(what), folk_live[f] == 1 ? "Fleeing a monster" : "Fighting off a monster");
    else switch (st) {
    case FS_SLEEP: snprintf(what, sizeof(what), "Asleep at home"); break;
    case FS_HOME: snprintf(what, sizeof(what), "Home for the evening"); break;
    case FS_REST: snprintf(what, sizeof(what), "Resting at home to heal"); break;
    case FS_GO: snprintf(what, sizeof(what), "Walking to %s", place); break;
    case FS_BACK: snprintf(what, sizeof(what), "Walking home to %s", town); break;
    default:
        if (job == J_FISH) snprintf(what, sizeof(what), away ? "Fishing at %s" : "Fishing near town", place);
        else if (job == J_WOOD) snprintf(what, sizeof(what), away ? "Chopping wood in %s" : "Chopping wood near town", place);
        else if (job == J_MINE) snprintf(what, sizeof(what), away ? "Mining in %s" : "Mining near town", place);
        else if (job == J_FARM) snprintf(what, sizeof(what), "Farming the fields");
        else if (job == J_WATER) snprintf(what, sizeof(what), "Fetching water at the well");
        else snprintf(what, sizeof(what), "On night watch");
    }
    snprintf(out, n, "%s, %s of %s - %dHP, %s (%d,%d)%s", folk_name[f], job_name[job], town, folk_hp[f], what, gx, gy,
             gx == screen_grid_x && gy == screen_grid_y ? " - here" : "");
}
static int row_top = -1, row_l, row_r, row_n, row_f[FOLK_N];
void DrawFolkPanel(HDC hdc, int l, int t, int r, int b) {
    char buf[200];
    Routes();
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(220, 225, 230));
    TextOut(hdc, l, t, "TOWNSFOLK - click a name, or Y / T, to point them out", 53);
    row_top = t + 22; row_l = l; row_r = r; row_n = 0;
    for (int f = 0; f < FOLK_N; f++) {
        if (!Listed(f) || row_top + (row_n + 1) * ROW_H > b) continue;
        FolkRow(f, buf, sizeof(buf));
        SetTextColor(hdc, f == folk_pick ? RGB(255, 120, 70) : folk_hp[f] < 50 ? RGB(230, 110, 100) : f < FOLK_PER_TOWN ? RGB(235, 235, 225) : RGB(190, 215, 240));
        RECT rr = { l, row_top + row_n * ROW_H, r, row_top + (row_n + 1) * ROW_H };
        DrawText(hdc, buf, -1, &rr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        row_f[row_n++] = f;
    }
}
static void Point(int f) {
    int gx, gy;
    folk_pick = f;
    if (FolkCell(f, &gx, &gy)) { map_cursor_x = gx; map_cursor_y = gy; }
}
int FolkMapClick(int x, int y) {
    if (row_top < 0 || x < row_l || x > row_r || y < row_top || y >= row_top + row_n * ROW_H) return 0;
    Point(row_f[(y - row_top) / ROW_H]);
    return 1;
}
void FolkPickNext(void) {
    Routes();
    for (int k = 1; k <= FOLK_N; k++) {
        int f = ((folk_pick < 0 ? -1 : folk_pick) + k + FOLK_N) % FOLK_N;
        if (Listed(f)) { Point(f); return; }
    }
}
int FolkPointer(int *gx, int *gy) { return folk_pick >= 0 && folk_pick < FOLK_N && Listed(folk_pick) && FolkCell(folk_pick, gx, gy); }

// --- Save block -------------------------------------------------------------------------
#define FOLK_MAGIC 0x4B4C4F46 // "FOLK"
int FolkSave(FILE *f) {
    int32_t b[16] = { 0 }, m = FOLK_MAGIC;
    FolkInit();
    for (int k = 0; k < FOLK_N; k++) b[k] = folk_hp[k] | (folk_rest[k] << 16);
    b[FOLK_N] = folk_stamp;
    return fwrite(&m, sizeof(m), 1, f) == 1 && fwrite(b, sizeof(b), 1, f) == 1;
}
void FolkReset(void) { folk_ready = 0; folk_stamp = -1; FolkInit(); }
int FolkLoad(FILE *f) {
    int32_t b[16], m;
    if (fread(&m, sizeof(m), 1, f) != 1 || m != FOLK_MAGIC || fread(b, sizeof(b), 1, f) != 1) return 0;
    for (int k = 0; k < FOLK_N; k++) {
        int hp = b[k] & 0xFFFF;
        folk_hp[k] = (int16_t)(hp < 1 ? 1 : hp > 100 ? 100 : hp);
        folk_rest[k] = (uint8_t)((b[k] >> 16) & 1);
    }
    folk_stamp = b[FOLK_N];
    folk_ready = 1;
    return 1;
}
