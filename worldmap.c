#include "game.h"

// Explored-world map: every overworld screen the procedural generator has
// produced is remembered in visited_biomes (biome per grid cell); map_poi adds
// the landmarks drawn on top (villages, castles, claimed cave treasure). Both
// arrays are written to SAVE_FILE_NAME whenever the game auto-saves.

#define SAVE_FILE_NAME "rpg2_save.dat"
#define SAVE_TEMP_NAME "rpg2_save.tmp"
#define SAVE_MAGIC   0x32475052u /* "RPG2" */
#define SAVE_VERSION 3u // 2: positions, weights and the clock are whole numbers (fixed point); 3: 64-tile screens

uint8_t map_poi[META_GRID_SIZE][META_GRID_SIZE] = {0};

typedef struct {
    uint32_t magic, version;
    int32_t grid_size;
} SaveHeader;

static int CellInWorld(int gx, int gy) {
    return gx >= 0 && gx < META_GRID_SIZE && gy >= 0 && gy < META_GRID_SIZE;
}

// Map thumbnails: each screen seen this session keeps a 4x4 summary of its real
// tiles (ground, rock, water, trees, sand), so the World Map shows the same layout
// and colours as the land you walked. Fixed 256-entry ring (~2.5 KB), not saved.
#define MAP_THUMBS 256
enum { MT_GROUND, MT_ROCK, MT_WATER, MT_TREE, MT_SAND, MT_KINDS };
static struct { int16_t cell; uint8_t cls[8]; } map_thumbs[MAP_THUMBS];
static int map_thumb_next, map_thumbs_ready;

static int FindMapThumb(int cell) {
    if (!map_thumbs_ready) {
        for (int i = 0; i < MAP_THUMBS; i++) map_thumbs[i].cell = -1;
        map_thumbs_ready = 1;
    }
    for (int i = 0; i < MAP_THUMBS; i++) if (map_thumbs[i].cell == cell) return i;
    return -1;
}

static int MapThumbClass(int slot, int i) { return (map_thumbs[slot].cls[i / 2] >> ((i & 1) * 4)) & 15; }

static void RecordMapThumb(int gx, int gy) {
    int cell = gy * META_GRID_SIZE + gx, slot = FindMapThumb(cell);
    if (slot < 0) { slot = map_thumb_next; map_thumb_next = (map_thumb_next + 1) % MAP_THUMBS; map_thumbs[slot].cell = (int16_t)cell; }
    const int B = MAP_SIZE / 4;
    memset(map_thumbs[slot].cls, 0, sizeof(map_thumbs[slot].cls));
    for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) {
        int n[MT_KINDS] = { 0 }, best = MT_GROUND;
        for (int r = by * B; r < (by + 1) * B; r++) for (int c = bx * B; c < (bx + 1) * B; c++) {
            uint8_t t = VISUAL_MAP[r][c];
            n[t == 1 ? MT_ROCK : t == 12 ? MT_WATER : t == 11 ? MT_TREE : t == 10 ? MT_SAND : MT_GROUND]++;
        }
        for (int k = 1; k < MT_KINDS; k++) if (n[k] * 2 > n[best] * (best == MT_GROUND ? 1 : 2)) best = k; // features show from a third of a block
        int i = by * 4 + bx;
        map_thumbs[slot].cls[i / 2] |= (uint8_t)(best << ((i & 1) * 4));
    }
}

// The ground colour the game paints that biome in full daylight.
static COLORREF MapGroundColor(int biome) {
    if (biome == BIOME_DESERT) return RGB(250, 210, 55);
    if (biome == BIOME_TUNDRA) return RGB(220, 228, 235);
    return RGB(105, 185, 85);
}

void RecordCurrentScreenOnMap(void) {
    int gx = screen_grid_x, gy = screen_grid_y;
    if (in_cave || current_biome == BIOME_CAVE || !CellInWorld(gx, gy)) return;
    if (current_biome != BIOME_CASTLE) RecordMapThumb(gx, gy);
    if (current_biome == BIOME_CASTLE || VillageNpcsHere() > 0) {
        if (current_screen_index >= 30000) map_poi[gy][gx] |= POI_TOWN_ALT;
        else map_poi[gy][gx] &= (uint8_t)~POI_TOWN_ALT;
    }
    if (current_biome == BIOME_CASTLE) { map_poi[gy][gx] |= POI_CASTLE; return; }
    map_poi[gy][gx] &= (uint8_t)~POI_CASTLE;
    if (VillageNpcsHere() > 0) map_poi[gy][gx] |= POI_VILLAGE;
    else map_poi[gy][gx] &= (uint8_t)~POI_VILLAGE;
}

int IsMapCastle(int gx, int gy) {
    return CellInWorld(gx, gy) && (map_poi[gy][gx] & POI_CASTLE);
}

void MarkMapTreasureFound(int origin_cell) {
    int gx = origin_cell % META_GRID_SIZE, gy = origin_cell / META_GRID_SIZE;
    if (origin_cell >= 0 && CellInWorld(gx, gy)) map_poi[gy][gx] |= POI_TREASURE_FOUND;
}

int IsMapTreasureFound(int origin_cell) {
    int gx = origin_cell % META_GRID_SIZE, gy = origin_cell / META_GRID_SIZE;
    return origin_cell >= 0 && CellInWorld(gx, gy) && (map_poi[gy][gx] & POI_TREASURE_FOUND);
}

static int save_disabled = 0; // set after the player deletes their save, until restart

// Options tab: wipes rpg2_save.dat and stops auto-saving so it isn't recreated.
int DeleteSaveFile(void) {
    save_disabled = 1;
    return DeleteFileA(SAVE_FILE_NAME) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND;
}

int SaveWorldMapState(void) {
    if (save_disabled) return 0;
    FILE *f = fopen(SAVE_TEMP_NAME, "wb");
    if (!f) return 0;
    SaveHeader hdr = { SAVE_MAGIC, SAVE_VERSION, META_GRID_SIZE };
    int ok = fwrite(&hdr, sizeof(hdr), 1, f) == 1 &&
             fwrite(visited_biomes, sizeof(visited_biomes), 1, f) == 1 &&
             fwrite(map_poi, sizeof(map_poi), 1, f) == 1;
    int32_t pos[2] = { screen_grid_x, screen_grid_y };
    ok = ok && fwrite(pos, sizeof(pos), 1, f) == 1;
    int32_t cal[2] = { current_season, SeasonClockMs() };
    ok = ok && fwrite(cal, sizeof(cal), 1, f) == 1;
    int32_t hero[4 + STAT_COUNT] = { player_level, player_xp, player_next_level_xp, stat_points };
    for (int i = 0; i < STAT_COUNT; i++) hero[4 + i] = stat_spent[i];
    ok = ok && fwrite(hero, sizeof(hero), 1, f) == 1;
    ok = ok && fwrite(&karma, sizeof(karma), 1, f) == 1;
    ok = ok && fwrite(card_collection_bits, CARD_BYTES_V1, 1, f) == 1 &&
         fwrite(deck_of_cards_bits, CARD_BYTES_V1, 1, f) == 1 &&
         fwrite(monster_card_links, sizeof(monster_card_links), 1, f) == 1;
    // Backpack, purse and identity, so logging back in restores the same hero.
    int32_t pack[4] = { gold_count, player_item_count, (int32_t)selected_race, (int32_t)selected_class };
    ok = ok && fwrite(pack, sizeof(pack), 1, f) == 1 &&
         fwrite(player_name, sizeof(player_name), 1, f) == 1 &&
         fwrite(player_inventory, sizeof(InventoryItem), (size_t)player_item_count, f) == (size_t)player_item_count;
    // Town state: bank vault, Legendary quest and deity favor.
    int32_t town[8] = { bank_gold, legendary_quest, legendary_quests_done, deity_favor[0], deity_favor[1], deity_favor[2], deity_favor[3], silver_count };
    ok = ok && fwrite(town, sizeof(town), 1, f) == 1;
    ok = ok && fwrite(chests, sizeof(chests), 1, f) == 1;
    ok = ok && fwrite(farm_plots, sizeof(farm_plots), 1, f) == 1;
    ok = ok && fwrite(worn_tiles, sizeof(worn_tiles), 1, f) == 1;
    ok = ok && fwrite(village_quest, sizeof(village_quest), 1, f) == 1;
    int32_t looks[4] = { hero_sex, hero_beard, hero_eyes, hero_hair };
    ok = ok && fwrite(looks, sizeof(looks), 1, f) == 1;
    ok = ok && fwrite(screen_edits, sizeof(screen_edits), 1, f) == 1 && fwrite(screen_memory, sizeof(screen_memory), 1, f) == 1 &&
         fwrite(melt_patches, sizeof(melt_patches), 1, f) == 1;
    ok = ok && fwrite(player_home, sizeof(player_home), 1, f) == 1;
    int32_t outfit[2] = { hero_cloth, hero_trim };
    ok = ok && fwrite(outfit, sizeof(outfit), 1, f) == 1;
    int32_t extra[8] = { familiar_size, familiar_color, card_guide_unlocked, cave_room_claimed, (int32_t)world_seed, isle_treasure_bits, 0, 0 };
    ok = ok && fwrite(extra, sizeof(extra), 1, f) == 1;
    ok = ok && AdvSave(f);
    ok = ok && fwrite(card_collection_bits + CARD_BYTES_V1, CARD_BYTES - CARD_BYTES_V1, 1, f) == 1 &&
         fwrite(deck_of_cards_bits + CARD_BYTES_V1, CARD_BYTES - CARD_BYTES_V1, 1, f) == 1;
    ok = ok && TownGrowthSave(f);
    ok = ok && StorySave(f);
    ok = ok && FolkSave(f);
    ok = ok && BuildSave(f);
    ok = ok && TutorSave(f);
    ok = (fclose(f) == 0) && ok;
    if (!ok) { remove(SAVE_TEMP_NAME); return 0; }
    return MoveFileExA(SAVE_TEMP_NAME, SAVE_FILE_NAME, MOVEFILE_REPLACE_EXISTING) != 0;
}

// Version 1 saves held decimals; turn their bits into fixed point once on load.
static fx Fb(int32_t v) { return FxFromFloatBits((uint32_t)v); }
static void ConvertVersion1(int32_t *cal, int has_cal, InventoryItem *items, int n, StashChest *ch, int has_ch, MeltPatch *mp, int has_mp) {
    if (has_cal) { cal[0] = FxTrunc(Fb(cal[0])); cal[1] = FxMulInt(1000, Fb(cal[1])); }
    for (int i = 0; i < n; i++) items[i].weight = Fb(FxBits(items[i].weight));
    if (has_ch) for (int i = 0; i < MAX_CHESTS; i++) {
        ch[i].x = Fb(FxBits(ch[i].x)); ch[i].y = Fb(FxBits(ch[i].y));
        for (int k = 0; k < CHEST_SLOTS; k++) ch[i].items[k].weight = Fb(FxBits(ch[i].items[k].weight));
    }
    if (has_mp) for (int i = 0; i < MAX_MELT_PATCHES; i++) { mp[i].x = Fb(FxBits(mp[i].x)); mp[i].y = Fb(FxBits(mp[i].y)); mp[i].fill = Fb(FxBits(mp[i].fill)); }
}

int LoadWorldMapState(void) {
    static uint8_t biomes[META_GRID_SIZE][META_GRID_SIZE], pois[META_GRID_SIZE][META_GRID_SIZE];
    FILE *f = fopen(SAVE_FILE_NAME, "rb");
    if (!f) return 0;
    SaveHeader hdr;
    int ok = fread(&hdr, sizeof(hdr), 1, f) == 1 && hdr.magic == SAVE_MAGIC &&
             (hdr.version >= 1u && hdr.version <= SAVE_VERSION) && hdr.grid_size == META_GRID_SIZE &&
             fread(biomes, sizeof(biomes), 1, f) == 1 && fread(pois, sizeof(pois), 1, f) == 1;
    // The hero's grid cell was appended later; older saves simply lack it.
    int32_t pos[2];
    int has_pos = ok && fread(pos, sizeof(pos), 1, f) == 1;
    int32_t cal[2]; // season + milliseconds into it (seconds as a float in version 1 saves)
    int has_cal = has_pos && fread(cal, sizeof(cal), 1, f) == 1;
    int32_t hero[4 + STAT_COUNT]; // level, xp, next-level xp, unspent points, points spent per stat
    int has_hero = has_cal && fread(hero, sizeof(hero), 1, f) == 1;
    KarmaState saved_karma;
    int has_karma = has_hero && fread(&saved_karma, sizeof(saved_karma), 1, f) == 1;
    uint8_t cards[CARD_BYTES_V1], deck[CARD_BYTES_V1];
    uint8_t cards2[CARD_BYTES - CARD_BYTES_V1], deck2[CARD_BYTES - CARD_BYTES_V1];
    MonsterCardLink links[MONSTER_TYPE_COUNT];
    int has_cards = has_karma && fread(cards, sizeof(cards), 1, f) == 1 && fread(deck, sizeof(deck), 1, f) == 1 &&
                    fread(links, sizeof(links), 1, f) == 1;
    int32_t pack[4];
    char name[sizeof(player_name)];
    static InventoryItem items[MAX_INVENTORY_ITEMS];
    int has_pack = has_cards && fread(pack, sizeof(pack), 1, f) == 1 && fread(name, sizeof(name), 1, f) == 1 &&
                   pack[1] >= 0 && pack[1] <= MAX_INVENTORY_ITEMS &&
                   fread(items, sizeof(InventoryItem), (size_t)pack[1], f) == (size_t)pack[1];
    int32_t town[8];
    int has_town = has_pack && fread(town, sizeof(town), 1, f) == 1;
    static StashChest saved_chests[MAX_CHESTS];
    int has_chests = has_town && fread(saved_chests, sizeof(saved_chests), 1, f) == 1;
    static FarmPlot saved_plots[MAX_FARM_PLOTS];
    int has_farm = has_chests && fread(saved_plots, sizeof(saved_plots), 1, f) == 1;
    static WornTile saved_worn[MAX_WORN_TILES];
    int has_paths = has_farm && fread(saved_worn, sizeof(saved_worn), 1, f) == 1;
    int32_t saved_quest[5];
    int has_quest = has_paths && fread(saved_quest, sizeof(saved_quest), 1, f) == 1;
    int32_t looks[4];
    int has_looks = has_quest && fread(looks, sizeof(looks), 1, f) == 1;
    static ScreenEdit saved_edits[MAX_SCREEN_EDITS];
    static ScreenMemory saved_memory[MAX_SCREEN_MEMORY];
    static MeltPatch saved_melt[MAX_MELT_PATCHES];
    int has_world = has_looks && fread(saved_edits, sizeof(saved_edits), 1, f) == 1 && fread(saved_memory, sizeof(saved_memory), 1, f) == 1 &&
                    fread(saved_melt, sizeof(saved_melt), 1, f) == 1;
    int32_t saved_home[8];
    int has_home = has_world && fread(saved_home, sizeof(saved_home), 1, f) == 1;
    int32_t outfit[2];
    int has_outfit = has_home && fread(outfit, sizeof(outfit), 1, f) == 1;
    int32_t extra[8];
    int has_extra = has_outfit && fread(extra, sizeof(extra), 1, f) == 1;
    int has_cards2 = has_extra && AdvLoad(f) && fread(cards2, sizeof(cards2), 1, f) == 1 && fread(deck2, sizeof(deck2), 1, f) == 1;
    FolkReset(); BuildReset(); TutorReset();
    if (has_cards2 && ok && TownGrowthLoad(f) && StoryLoad(f) && FolkLoad(f) && BuildLoad(f)) TutorLoad(f);
    fclose(f);
    if (!ok) return 0;
    if (hdr.version == 1u) ConvertVersion1(cal, has_cal, items, has_pack ? pack[1] : 0, saved_chests, has_chests, saved_melt, has_world);
    if (hdr.version < 3u) { // saved on 32-tile screens: move everything placed there to the same spot in the centred layout
        for (int i = 0; i < MAX_CHESTS; i++) { saved_chests[i].x += FxI(MAP_MID); saved_chests[i].y += FxI(MAP_MID); }
        for (int i = 0; i < MAX_FARM_PLOTS; i++) { saved_plots[i].x += MAP_MID; saved_plots[i].y += MAP_MID; }
        for (int i = 0; i < MAX_WORN_TILES; i++) { saved_worn[i].x += MAP_MID; saved_worn[i].y += MAP_MID; }
        for (int i = 0; i < MAX_SCREEN_EDITS; i++) { saved_edits[i].x += MAP_MID; saved_edits[i].y += MAP_MID; }
        for (int i = 0; i < MAX_MELT_PATCHES; i++) { saved_melt[i].x += FxI(MAP_MID); saved_melt[i].y += FxI(MAP_MID); }
        saved_home[2] += MAP_MID * 100; saved_home[3] += MAP_MID * 100;
    }
    memcpy(visited_biomes, biomes, sizeof(biomes));
    memcpy(map_poi, pois, sizeof(pois));
    if (has_pos && CellInWorld(pos[0], pos[1])) { screen_grid_x = pos[0]; screen_grid_y = pos[1]; }
    if (has_cal) RestoreCalendar(cal[0], cal[1]);
    if (has_hero && hero[0] >= 1 && hero[2] > 0) {
        player_level = hero[0]; player_xp = hero[1]; player_next_level_xp = hero[2]; stat_points = hero[3];
        for (int i = 0; i < STAT_COUNT; i++) stat_spent[i] = (hero[4 + i] < 0 || hero[4 + i] > STAT_CAP) ? 0 : hero[4 + i];
    }
    if (has_karma) karma = saved_karma;
    if (has_extra) {
        familiar_size = (extra[0] >= 0 && extra[0] <= 2) ? extra[0] : 1;
        familiar_color = extra[1] & 3;
        card_guide_unlocked = extra[2] != 0;
        cave_room_claimed = extra[3] & 0xFF;
        world_seed = (uint32_t)extra[4];
        isle_treasure_bits = extra[5] & 0xFF;
    }
    if (has_cards) {
        memset(card_collection_bits, 0, sizeof(card_collection_bits));
        memset(deck_of_cards_bits, 0, sizeof(deck_of_cards_bits));
        memcpy(card_collection_bits, cards, sizeof(cards));
        memcpy(deck_of_cards_bits, deck, sizeof(deck));
        if (has_cards2) { memcpy(card_collection_bits + CARD_BYTES_V1, cards2, sizeof(cards2)); memcpy(deck_of_cards_bits + CARD_BYTES_V1, deck2, sizeof(deck2)); }
        FillEmptyDeck();
        for (int i = 0; i < MONSTER_TYPE_COUNT; i++) monster_card_links[i].kills = links[i].kills;
    }
    if (has_pack) {
        gold_count = pack[0] < 0 ? 0 : pack[0];
        player_item_count = pack[1];
        memcpy(player_inventory, items, sizeof(InventoryItem) * (size_t)pack[1]);
        for (int i = 0; i < player_item_count; i++) {
            player_inventory[i].name[sizeof(player_inventory[i].name) - 1] = 0;
            player_inventory[i].slot[sizeof(player_inventory[i].slot) - 1] = 0;
        }
        if (selected_inv_index >= player_item_count) selected_inv_index = 0;
        if (pack[2] >= 0 && pack[2] < 5) selected_race = (RaceType)pack[2];
        if (pack[3] >= 0 && pack[3] < CLASS_COUNT) selected_class = (ClassType)pack[3];
        name[sizeof(name) - 1] = 0;
        if (name[0]) strcpy(player_name, name);
        RecalculateCarriedWeight();
    }
    if (has_town) {
        bank_gold = town[0] < 0 ? 0 : town[0];
        silver_count = town[7] & 3;
        legendary_quest = (town[1] >= 0 && town[1] <= 2) ? town[1] : 0;
        legendary_quests_done = town[2] < 0 ? 0 : town[2];
        for (int i = 0; i < 4; i++) deity_favor[i] = town[3 + i];
    }
    if (has_chests) {
        memcpy(chests, saved_chests, sizeof(chests));
        for (int i = 0; i < MAX_CHESTS; i++) if (chests[i].count < 0 || chests[i].count > CHEST_SLOTS) chests[i].active = chests[i].count = 0;
    }
    if (has_farm) memcpy(farm_plots, saved_plots, sizeof(farm_plots));
    if (has_paths) memcpy(worn_tiles, saved_worn, sizeof(worn_tiles));
    if (has_quest && saved_quest[1] >= 0 && saved_quest[1] < QUEST_TEMPLATE_MAX) memcpy(village_quest, saved_quest, sizeof(village_quest));
    if (has_looks) {
        hero_sex = looks[0] & 1;
        hero_beard = (looks[1] >= 0 && looks[1] < 3) ? looks[1] : 0;
        hero_eyes = (looks[2] >= 0 && looks[2] < EYE_COLORS) ? looks[2] : 0;
        hero_hair = (looks[3] >= 0 && looks[3] < HAIR_COLORS) ? looks[3] : 1;
    }
    if (has_outfit) {
        hero_cloth = (outfit[0] >= 0 && outfit[0] < CLOTH_COLORS) ? outfit[0] : 0;
        hero_trim = (outfit[1] >= 0 && outfit[1] < TRIM_COLORS) ? outfit[1] : 1;
    }
    if (has_world) {
        memcpy(screen_edits, saved_edits, sizeof(saved_edits));
        memcpy(screen_memory, saved_memory, sizeof(saved_memory));
        memcpy(melt_patches, saved_melt, sizeof(saved_melt));
    }
    memset(player_home, 0, sizeof(player_home));
    if (has_home && saved_home[0] == 2 && saved_home[4] >= 0 && saved_home[4] < HOME_FRONTS) memcpy(player_home, saved_home, sizeof(player_home));
    return 1;
}

static COLORREF MapBiomeColor(int biome) {
    switch (biome) {
        case BIOME_PRAIRIE:    return RGB(110, 170, 80);
        case BIOME_SWAMP:      return RGB(70, 105, 70);
        case BIOME_BEACH:      return RGB(225, 205, 140);
        case BIOME_MOUNTAIN:   return RGB(125, 118, 110);
        case BIOME_DESERT:     return RGB(215, 185, 110);
        case BIOME_TUNDRA:     return RGB(220, 228, 235);
        case BIOME_GRASSLANDS: return RGB(135, 190, 85);
        case BIOME_OASIS:      return RGB(205, 180, 105);
        case BIOME_FOREST:     return RGB(45, 110, 55);
        case BIOME_ISLAND:     return RGB(40, 95, 175);
        case BIOME_OCEAN:      return RGB(40, 90, 170);
        case BIOME_LAKE:       return RGB(105, 165, 80);
        case BIOME_RIVER:      return RGB(105, 165, 80);
        default:               return RGB(60, 60, 70);
    }
}

// Fills sub-square (sx, sy) of a cell split into a 4x4 grid of q-pixel squares.
static void FillSub(HDC hdc, int cx, int cy, int q, int sx, int sy, int w, int h, HBRUSH b) {
    RECT r = { cx + sx * q, cy + sy * q, cx + (sx + w) * q, cy + (sy + h) * q };
    FillRect(hdc, &r, b);
}

static void DrawLegendSwatch(HDC hdc, int x, int y, COLORREF c, const char *label) {
    HBRUSH b = CreateSolidBrush(c);
    RECT r = { x, y + 2, x + 12, y + 14 };
    FillRect(hdc, &r, b); DeleteObject(b);
    TextOut(hdc, x + 20, y, label, (int)strlen(label));
}

extern const char *biome_names[];
// White map cursor: arrows / D-pad / mouse click pick a tile and the line
// under the map names the town (god, card shop, pet shop) or the land there.
int map_cursor_x = -1, map_cursor_y = -1;
static int wm_left, wm_top, wm_cs, wm_minx, wm_miny, wm_span;
void WorldMapMoveCursor(int dx, int dy) {
    if (map_cursor_x < 0) { map_cursor_x = screen_grid_x; map_cursor_y = screen_grid_y; }
    map_cursor_x += dx; map_cursor_y += dy;
    if (map_cursor_x < 0) map_cursor_x = 0;
    if (map_cursor_y < 0) map_cursor_y = 0;
    if (map_cursor_x >= META_GRID_SIZE) map_cursor_x = META_GRID_SIZE - 1;
    if (map_cursor_y >= META_GRID_SIZE) map_cursor_y = META_GRID_SIZE - 1;
}
void WorldMapClick(int x, int y) {
    if (wm_cs <= 0 || x < wm_left || y < wm_top) return;
    int gx = (x - wm_left) / wm_cs, gy = (y - wm_top) / wm_cs;
    if (gx >= wm_span || gy >= wm_span) return;
    map_cursor_x = wm_minx + gx; map_cursor_y = wm_miny + gy;
}

// One line about a map tile: the town (god, shops) or the land, plus any job
// given there and any unclaimed cave treasure.
static void TileInfo(int gx, int gy, char *info, size_t n) {
    char nm[32];
    uint8_t p = map_poi[gy][gx];
    int b = GetVisitedBiomeAt(gx, gy), screen = gy * META_GRID_SIZE + gx;
    if (p & (POI_VILLAGE | POI_CASTLE)) {
        int town = screen + ((p & POI_TOWN_ALT) ? 30000 : 0);
        int castle = (p & POI_CASTLE) != 0, d = TownDeityAt(town), shops = castle ? TownShopsToday(town) : 0;
        TownNameAt(town, nm, sizeof(nm));
        snprintf(info, n, "%s (%s) - god: %s, %s - card shop: %s - pet shop: %s", nm, castle ? "castle town" : "village",
                 DeityName(d), DeityKind(d), !castle ? "none" : (shops & 2) ? "open today" : "closed today",
                 !castle ? "none" : (shops & 1) ? "open today" : "closed today");
    } else if (b >= 0) snprintf(info, n, "%s", biome_names[b]);
    else { snprintf(info, n, "Unexplored"); return; }
    if (village_quest[0] && quest_screen % 30000 == screen) strncat(info, " - your job was given here", n - strlen(info) - 1);
    if (b == BIOME_MOUNTAIN && MountainHasCave(screen) && !(p & POI_TREASURE_FOUND)) strncat(info, " - cave treasure (unclaimed)", n - strlen(info) - 1);
}

static char wm_cursor_info[300];

void DrawWorldMapPanel(HDC hdc, int left, int top, int max_w, int max_h) {
    // world_map_zoom 1 shows the whole 64x64 world; 2/4/8 show a window
    // centred on the hero's screen. Unexplored cells stay dark until visited.
    int span = META_GRID_SIZE / world_map_zoom;
    int min_x = (map_cursor_x >= 0 ? map_cursor_x : screen_grid_x) - span / 2, min_y = (map_cursor_y >= 0 ? map_cursor_y : screen_grid_y) - span / 2;
    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (min_x > META_GRID_SIZE - span) min_x = META_GRID_SIZE - span;
    if (min_y > META_GRID_SIZE - span) min_y = META_GRID_SIZE - span;
    int max_x = min_x + span - 1, max_y = min_y + span - 1;
    int cols = span, rows = span;

    // Cells are drawn as a 4x4 grid of small squares so landmarks read as
    // "a few squares".
    int q = max_w / (cols * 4);
    if (max_h / (rows * 4) < q) q = max_h / (rows * 4);
    if (q > 24) q = 24;
    if (q < 1) q = 1;
    int cs = q * 4;

    HBRUSH bg = CreateSolidBrush(RGB(28, 32, 40));
    RECT panel = { left - 4, top - 4, left + cols * cs + 4, top + rows * cs + 4 };
    FillRect(hdc, &panel, bg); DeleteObject(bg);
    HBRUSH fog = CreateSolidBrush(RGB(40, 45, 55));
    RECT world = { left, top, left + cols * cs, top + rows * cs };
    FillRect(hdc, &world, fog); DeleteObject(fog);

    HBRUSH water = CreateSolidBrush(RGB(45, 120, 220));
    HBRUSH home = CreateSolidBrush(RGB(140, 85, 40));
    HBRUSH castle_wall = CreateSolidBrush(RGB(150, 150, 158));
    HBRUSH castle_tower = CreateSolidBrush(RGB(95, 95, 105));
    HBRUSH sand = CreateSolidBrush(RGB(225, 205, 140));
    HBRUSH treasure = CreateSolidBrush(RGB(245, 200, 40));
    HBRUSH treasure_edge = CreateSolidBrush(RGB(90, 60, 15));

    for (int gy = min_y; gy <= max_y; gy++) for (int gx = min_x; gx <= max_x; gx++) {
        int cx = left + (gx - min_x) * cs, cy = top + (gy - min_y) * cs;
        int biome = GetVisitedBiomeAt(gx, gy);
        uint8_t poi = map_poi[gy][gx];
        if (biome < 0 && !(poi & POI_CASTLE)) continue;

        if (biome >= 0) {
            HBRUSH base = CreateSolidBrush(MapBiomeColor(biome));
            RECT cell = { cx, cy, cx + cs, cy + cs };
            FillRect(hdc, &cell, base); DeleteObject(base);
        }

        int thumb = biome >= 0 ? FindMapThumb(gy * META_GRID_SIZE + gx) : -1;
        if (thumb >= 0) {
            for (int i = 0; i < 16; i++) {
                int k = MapThumbClass(thumb, i);
                COLORREF col = k == MT_ROCK ? GetTileColor(1, 0) : k == MT_WATER ? GetTileColor(12, 0) : k == MT_TREE ? RGB(45, 110, 55) :
                               k == MT_SAND ? GetTileColor(10, 0) : MapGroundColor(biome);
                HBRUSH b = CreateSolidBrush(col);
                FillSub(hdc, cx, cy, q, i % 4, i / 4, 1, 1, b);
                DeleteObject(b);
            }
        }
        else if (biome == BIOME_LAKE) FillSub(hdc, cx, cy, q, 1, 1, 2, 2, water);
        else if (biome == BIOME_RIVER) { for (int r = 0; r < 4; r++) FillSub(hdc, cx, cy, q, (r == 1 || r == 2) ? 2 : 1, r, 1, 1, water); }
        else if (biome == BIOME_OASIS) FillSub(hdc, cx, cy, q, 1, 1, 1, 1, water);
        else if (biome == BIOME_SWAMP) { FillSub(hdc, cx, cy, q, 0, 2, 1, 1, water); FillSub(hdc, cx, cy, q, 2, 1, 1, 1, water); }
        else if (biome == BIOME_BEACH) { for (int c = 0; c < 4; c++) FillSub(hdc, cx, cy, q, c, 3, 1, 1, water); }
        else if (biome == BIOME_ISLAND) FillSub(hdc, cx, cy, q, 1, 1, 2, 2, sand);

        int roads = biome >= 0 ? WorldRoadBits(gx, gy) : 0; // highways: stone lines from the centre to each linked edge
        if (roads) {
            HPEN hw_pen = CreatePen(PS_SOLID, cs >= 12 ? 3 : 2, RGB(196, 186, 160)); HGDIOBJ op = SelectObject(hdc, hw_pen);
            int mx = cx + cs / 2, my = cy + cs / 2;
            if (roads & 1) { MoveToEx(hdc, mx, my, NULL); LineTo(hdc, mx, cy); }
            if (roads & 2) { MoveToEx(hdc, mx, my, NULL); LineTo(hdc, cx + cs, my); }
            if (roads & 4) { MoveToEx(hdc, mx, my, NULL); LineTo(hdc, mx, cy + cs); }
            if (roads & 8) { MoveToEx(hdc, mx, my, NULL); LineTo(hdc, cx, my); }
            SelectObject(hdc, op); DeleteObject(hw_pen);
        }

        if (poi & POI_VILLAGE) {
            FillSub(hdc, cx, cy, q, 0, 0, 1, 1, home);
            FillSub(hdc, cx, cy, q, 2, 0, 1, 1, home);
            FillSub(hdc, cx, cy, q, 1, 2, 1, 1, home);
        }
        if (poi & POI_CASTLE) {
            FillSub(hdc, cx, cy, q, 0, 1, 4, 2, castle_wall);
            FillSub(hdc, cx, cy, q, 0, 0, 1, 1, castle_tower);
            FillSub(hdc, cx, cy, q, 3, 0, 1, 1, castle_tower);
            FillSub(hdc, cx, cy, q, 0, 3, 1, 1, castle_tower);
            FillSub(hdc, cx, cy, q, 3, 3, 1, 1, castle_tower);
        }
        if (player_home[0] == 2 && gx == player_home[6] && gy == player_home[7]) { // a tiny picture of your house
            HBRUSH hr = CreateSolidBrush(HomeRoofColor(player_home[4])), hw = CreateSolidBrush(HomeWallColor(player_home[4]));
            FillSub(hdc, cx, cy, q, 3, 2, 1, 1, hr); FillSub(hdc, cx, cy, q, 3, 3, 1, 1, hw);
            DeleteObject(hr); DeleteObject(hw);
            if (cs >= 64) { SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 255, 255)); TextOut(hdc, cx + 2, cy + 2, "Home", 4); }
        }
        for (int c = 0; c < MAX_CHESTS; c++) { // the Treasure Map marks your chests with a red X
            if (!chests[c].active || chests[c].screen_id != gy * META_GRID_SIZE + gx || !(ChestBuried(&chests[c]) ? CacheMapHeld(c) : HasInventoryItem("Treasure Map"))) continue;
            HPEN xp = CreatePen(PS_SOLID, cs >= 16 ? 2 : 1, RGB(230, 30, 30)); HGDIOBJ op = SelectObject(hdc, xp);
            MoveToEx(hdc, cx + 1, cy + 1, NULL); LineTo(hdc, cx + cs - 1, cy + cs - 1);
            MoveToEx(hdc, cx + cs - 1, cy + 1, NULL); LineTo(hdc, cx + 1, cy + cs - 1);
            SelectObject(hdc, op); DeleteObject(xp);
            break;
        }
        if (poi & (POI_VILLAGE | POI_CASTLE)) AdvMapDot(hdc, gy * META_GRID_SIZE + gx + ((poi & POI_TOWN_ALT) ? 30000 : 0), cx, cy, cs);
        if ((poi & (POI_VILLAGE | POI_CASTLE)) && cs >= 64) { // zoomed in far enough to write the name on the tile
            char nm[32]; TownNameAt(gy * META_GRID_SIZE + gx + ((poi & POI_TOWN_ALT) ? 30000 : 0), nm, sizeof(nm));
            SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(255, 240, 120));
            TextOut(hdc, cx + 2, cy + cs - 16, nm, (int)strlen(nm));
        }
        // Some Mountain screens hide a cave; its treasure marker disappears
        // once that cave's treasure has been claimed.
        if (biome == BIOME_MOUNTAIN && MountainHasCave(gy * META_GRID_SIZE + gx) && !(poi & POI_TREASURE_FOUND) && !CaveRoomClaimed(gy * META_GRID_SIZE + gx)) {
            FillSub(hdc, cx, cy, q, 1, 1, 2, 2, treasure_edge);
            RECT inner = { cx + q + 1, cy + q + 1, cx + 3 * q - 1, cy + 3 * q - 1 };
            if (inner.right <= inner.left) inner.right = inner.left + 1;
            if (inner.bottom <= inner.top) inner.bottom = inner.top + 1;
            FillRect(hdc, &inner, treasure);
        }
    }

    if (screen_grid_x >= min_x && screen_grid_x <= max_x && screen_grid_y >= min_y && screen_grid_y <= max_y && (world_frame % 40) < 28) {
        int cx = left + (screen_grid_x - min_x) * cs, cy = top + (screen_grid_y - min_y) * cs;
        HPEN you = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
        HGDIOBJ old_p = SelectObject(hdc, you), old_b = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, cx - 3, cy - 3, cx + cs + 4, cy + cs + 4);
        SelectObject(hdc, old_b); SelectObject(hdc, old_p); DeleteObject(you);
    }
    { int pgx, pgy; // the townsperson picked in the list
      if (FolkPointer(&pgx, &pgy) && pgx >= min_x && pgx <= max_x && pgy >= min_y && pgy <= max_y) {
        int cx = left + (pgx - min_x) * cs + cs / 2, cy = top + (pgy - min_y) * cs, bob = (world_frame / 6) % 4;
        POINT p[3] = { { cx - 7, cy - 16 - bob }, { cx + 7, cy - 16 - bob }, { cx, cy - 1 - bob } };
        HBRUSH pb = CreateSolidBrush(RGB(255, 90, 40)); HPEN pp = CreatePen(PS_SOLID, 1, RGB(20, 15, 10));
        HGDIOBJ ob = SelectObject(hdc, pb), op = SelectObject(hdc, pp);
        Polygon(hdc, p, 3);
        SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(pb); DeleteObject(pp);
      } }

    wm_left = left; wm_top = top; wm_cs = cs; wm_minx = min_x; wm_miny = min_y; wm_span = span;
    {
        int gx = map_cursor_x >= 0 ? map_cursor_x : screen_grid_x, gy = map_cursor_y >= 0 ? map_cursor_y : screen_grid_y;
        if (gx >= min_x && gx <= max_x && gy >= min_y && gy <= max_y) {
            int cx = left + (gx - min_x) * cs, cy = top + (gy - min_y) * cs;
            HPEN cur = CreatePen(PS_SOLID, 3, RGB(255, 255, 255));
            HGDIOBJ op = SelectObject(hdc, cur), ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, cx - 1, cy - 1, cx + cs + 2, cy + cs + 2);
            SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(cur);
        }
        char info[300];
        TileInfo(gx, gy, info, sizeof(info));
        if (gx == screen_grid_x && gy == screen_grid_y) strncat(info, " - you are here", sizeof(info) - strlen(info) - 1);
        strncpy(wm_cursor_info, info, sizeof(wm_cursor_info) - 1);
    }
    DeleteObject(water); DeleteObject(home); DeleteObject(castle_wall); DeleteObject(castle_tower);
    DeleteObject(sand); DeleteObject(treasure); DeleteObject(treasure_edge);

    // The side column stays put whatever the zoom, so its text never moves or overlaps the map.
    int lx = left + (max_w < max_h ? max_w : max_h) + 30, ly = top;
    RECT wrap;
    SetTextColor(hdc, RGB(220, 225, 230)); SetBkMode(hdc, TRANSPARENT);
    TextOut(hdc, lx, ly, "LEGEND", 6);
    DrawLegendSwatch(hdc, lx, ly + 22, RGB(255, 255, 255), "You are here");
    DrawLegendSwatch(hdc, lx, ly + 42, RGB(140, 85, 40), "Village homes");
    DrawLegendSwatch(hdc, lx, ly + 62, RGB(95, 95, 105), "Castle");
    DrawLegendSwatch(hdc, lx, ly + 82, RGB(45, 120, 220), "River / lake / sea");
    DrawLegendSwatch(hdc, lx, ly + 102, RGB(245, 200, 40), "Cave treasure (unclaimed)");
    DrawLegendSwatch(hdc, lx, ly + 122, RGB(45, 110, 55), "Forest");
    DrawLegendSwatch(hdc, lx, ly + 142, RGB(110, 170, 80), "Prairie / grassland");
    DrawLegendSwatch(hdc, lx, ly + 162, RGB(125, 118, 110), "Mountain");
    DrawLegendSwatch(hdc, lx, ly + 182, RGB(215, 185, 110), "Desert");
    DrawLegendSwatch(hdc, lx, ly + 202, RGB(220, 228, 235), "Tundra");

    // Only your own tile and the highlighted one are described, not every town.
    char here[300];
    TileInfo(screen_grid_x, screen_grid_y, here, sizeof(here));
    SetTextColor(hdc, RGB(220, 225, 230));
    TextOut(hdc, lx, ly + 236, "YOU ARE HERE", 12);
    SetTextColor(hdc, RGB(255, 240, 120));
    wrap.left = lx; wrap.top = ly + 258; wrap.right = WINDOW_WIDTH - 60; wrap.bottom = ly + 318;
    DrawText(hdc, here, -1, &wrap, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    SetTextColor(hdc, RGB(220, 225, 230));
    TextOut(hdc, lx, ly + 330, "WHITE CURSOR", 12);
    SetTextColor(hdc, RGB(255, 255, 255));
    wrap.top = ly + 352; wrap.bottom = ly + 412;
    DrawText(hdc, wm_cursor_info, -1, &wrap, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    SetTextColor(hdc, RGB(150, 160, 170));
    TextOut(hdc, lx, ly + 418, "Arrows / D-pad / click: move the white cursor", 45);
}
