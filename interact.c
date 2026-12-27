#include "game.h"

int IsNearPoint(fx x, fx y, fx radius) {
    fx dx = player_x - x, dy = player_y - y;
    return FxMul(dx, dx) + FxMul(dy, dy) <= FxMul(radius, radius);
}

int IsNearMerchant(void) {
    return current_biome == BIOME_CASTLE && IsNearPoint(merchant_x, merchant_y, FxI(2));
}

int IsNearBedroll(void) {
    return bedroll_screen_id == current_screen_index && IsNearPoint(bedroll_x, bedroll_y, FX(1.2));
}

int IsAppleTree(int x, int y) {
    return TreeHasApples(y * MAP_SIZE + x);
}

void RememberChoppedAppleTree(int x, int y) {
    for (int i = 0; i < MAX_APPLE_TREES; i++) {
        if (apple_tree_states[i].active && apple_tree_states[i].screen_id == current_screen_index &&
            apple_tree_states[i].x == x && apple_tree_states[i].y == y) return;
    }
    for (int i = 0; i < MAX_APPLE_TREES; i++) if (!apple_tree_states[i].active) {
        apple_tree_states[i] = (AppleTreeState){ x, y, current_screen_index, 0, 1, 0 };
        return;
    }
}

int chop_frame = 0;
int mine_frame = 0; // pickaxe swing shown after a strike, visual only
static int chop_tx, chop_ty;
static fx chop_px, chop_py;

static void FellTree(int tx, int ty) {
    SpawnTreeDebris(FxI(tx), FxI(ty));
    int gained_wood = 3 + (rand() % 3);
    AddMaterialToInventory("Wood", gained_wood);
    if (IsAppleTree(tx, ty)) {
        int apples = 2 + rand() % 3;
        RememberChoppedAppleTree(tx, ty);
        DropGroundLoot(FxI(tx), FxI(ty), LOOT_APPLE, apples);
    }
    VISUAL_MAP[ty][tx] = 0;
    RememberTileCleared(tx, ty, 11);
    sprintf(arpg_action_log, "CHOP: Felled a tree, +%d wood!", gained_wood);
    if (BirdsFleeTree(tx, ty)) strcat(arpg_action_log, " Birds burst from the branches!");
}

// One step of a chop in progress: each strike lands at the end of a swing, the third fells the tree.
void UpdateTreeChop(void) {
    if (mine_frame > 0) mine_frame--;
    if (chop_frame <= 0) return;
    if (in_cave || VISUAL_MAP[chop_ty][chop_tx] != 11) { chop_frame = 0; return; }
    if (FxAbs(player_x - chop_px) > FX(0.05) || FxAbs(player_y - chop_py) > FX(0.05) || hero_hop_frame > 0) {
        chop_frame = 0;
        strcpy(arpg_action_log, "CHOP: You moved, so the tree still stands. Stand still to chop.");
        return;
    }
    chop_frame--;
    if (chop_frame == 0) FellTree(chop_tx, chop_ty);
    else if (chop_frame % CHOP_SWING == 0) SpawnTreeDebris(FxI(chop_tx), FxI(chop_ty));
}

void HandleContextInteract(void) {
    if (town_menu) return;
    if (FishingActive()) { FishingPressX(); return; }
    if (OpenNearbyChest()) return;
    if (TryPickupGroundLoot()) return;
    if (TryPickupDroppedItems()) return;
    if (TryBreakBarrel()) return;
    if (TryGatherPeyote()) return;
    if (TryWishingWell()) return;
    if (TryIsleTreasure()) return;
    if (in_cave && IsNearPoint(cave_treasure_x, cave_treasure_y, FX(1.2))) {
        ClaimCaveTreasureAndExit();
        return;
    }
    // Caves are entered only through the crevice itself: standing in it or facing it, never by mining rock nearby.
    if (!in_cave && current_biome == BIOME_MOUNTAIN && IsNearPoint(FxI(torch_gate_x), FxI(torch_gate_y), FX(1.3))) {
        int c = FxTrunc(player_x), r = FxTrunc(player_y), fc = FxTrunc(player_x + facing_x), fr = FxTrunc(player_y + facing_y);
        if ((c == torch_gate_x && r == torch_gate_y) || (fc == torch_gate_x && fr == torch_gate_y)) {
            EnterCave();
            return;
        }
    }
    if (TutorInteract()) return; // the swamp keep's graves and crypt
    if (TryGearSwing()) return;
    if (TryClimbCliff()) return;
    if (BuildModeInteract()) return; // a repair target in build mode comes before the campfire
    // The bedroll sits one tile from its campfire, so X goes to whichever of
    // the two the hero is standing closer to.
    int fire = FindNearbyCampfire(FX(1.6));
    if (fire >= 0) {
        fx fdx = player_x - campfires[fire].x, fdy = player_y - campfires[fire].y;
        fx bdx = player_x - bedroll_x, bdy = player_y - bedroll_y;
        if (!IsNearBedroll() || FxMul(fdx, fdx) + FxMul(fdy, fdy) <= FxMul(bdx, bdx) + FxMul(bdy, bdy)) {
            AddWoodToFire(fire);
            return;
        }
    }
    if (HomeInteract()) return;
    if (IsNearBedroll()) {
        sleep_fade_frame = 1;
        strcpy(arpg_action_log, "Rested and recovered! You feel the night air...");
        return;
    }
    for (int i = 0; i < village_npc_count; i++) {
        if (!IsNearPoint(village_npcs[i].x, village_npcs[i].y, FX(1.5))) continue;
        if (StoryTalk(i) || OutlawGuardTalk(village_npcs[i].type) || QuestDeliverTo(village_npcs[i].type) || AdvTalk(village_npcs[i].type)) return;
        if (village_npcs[i].type == 1) {
            vendor_menu_open = 1;
            vendor_tab = 0;
            strcpy(arpg_action_log, "MARKET: LB Buy / RB Sell, SPACE confirms, ESC or START closes, LT or Q asks for work.");
        } else if (village_npcs[i].type >= 3 && village_npcs[i].type <= 9) {
            static const int menus[7] = { TM_SMITH, TM_PETS, TM_CARDS, TM_KING, TM_BEGGAR, TM_ALTAR, TM_BANK };
            OpenTownMenu(menus[village_npcs[i].type - 3]);
        } else if (village_npcs[i].type == 0 || village_npcs[i].type == 2) { if (!VillagerQuestTalk()) OpenVillagerTalk(i); }
        else if (village_npcs[i].type == TUTOR_NPC) OpenVillagerTalk(i);
        else strcpy(arpg_action_log, village_npcs[i].dialogue);
        return;
    }
    if (IsFacingWater() && ToolEquipped("Fishing Pole")) { if (ToolTire(TOOL_CAST_STAMINA)) CastFishingLine(); return; }
    if (IsFacingWater() && HasInventoryItem("Fishing Pole")) { strcpy(arpg_action_log, "FISH: Equip the Fishing Pole in the inventory to cast."); return; }

    int px = FxTrunc(player_x);
    int py = FxTrunc(player_y);
    int fpx = px;
    int fy = py;
    if (player_facing == FACE_UP) fy -= 1;
    else if (player_facing == FACE_DOWN) fy += 1;
    else if (player_facing == FACE_LEFT) fpx -= 1;
    else if (player_facing == FACE_RIGHT) fpx += 1;
    SyncToolMode();
    if (!in_cave && (TryFarmPlot(FxTrunc(player_x + facing_x), FxTrunc(player_y + facing_y)) || TryFarmPlot(fpx, fy) || TryFarmPlot(px, py))) return;

    int target_x = -1, target_y = -1;
    uint8_t target_tile = 0;

    // 1. Check tile directly in front of player
    if (fpx >= 0 && fpx < MAP_SIZE && fy >= 0 && fy < MAP_SIZE) {
        uint8_t t = VISUAL_MAP[fy][fpx];
        if (t == 11 || t == 3 || (t == 1 && !IsCliffTile(fpx, fy) && fpx > 0 && fpx < MAP_SIZE - 1 && fy > 0 && fy < MAP_SIZE - 1)) {
            target_x = fpx;
            target_y = fy;
            target_tile = t;
        }
    }

    // 2. Check current player tile if facing was not interactable
    if (target_tile == 0 && px >= 0 && px < MAP_SIZE && py >= 0 && py < MAP_SIZE) {
        uint8_t t = VISUAL_MAP[py][px];
        if (t == 11 || t == 3 || (t == 1 && !IsCliffTile(px, py) && px > 0 && px < MAP_SIZE - 1 && py > 0 && py < MAP_SIZE - 1)) {
            target_x = px;
            target_y = py;
            target_tile = t;
        }
    }

    // 3. Check adjacent tiles if still not found
    if (target_tile == 0) {
        int adj[4][2] = { {px, py - 1}, {px, py + 1}, {px - 1, py}, {px + 1, py} };
        for (int i = 0; i < 4; i++) {
            int ax = adj[i][0];
            int ay = adj[i][1];
            if (ax >= 0 && ax < MAP_SIZE && ay >= 0 && ay < MAP_SIZE) {
                uint8_t t = VISUAL_MAP[ay][ax];
                if (t == 11 || t == 3 || (t == 1 && !IsCliffTile(ax, ay) && ax > 0 && ax < MAP_SIZE - 1 && ay > 0 && ay < MAP_SIZE - 1)) {
                    target_x = ax;
                    target_y = ay;
                    target_tile = t;
                    break;
                }
            }
        }
    }

    int has_axe = ToolEquipped("Axe"), has_pickaxe = ToolEquipped("Pickaxe");

    if (target_tile == 11) {
        if (chop_frame > 0) return; // already swinging
        if (has_axe) {
            if (!ToolTire(TOOL_CHOP_STAMINA)) return;
            chop_frame = CHOP_SWING * 3; chop_tx = target_x; chop_ty = target_y; chop_px = player_x; chop_py = player_y;
            SetHeroFacing8(FxI(target_x) + FX(0.5) - player_x, FxI(target_y) + FX(0.5) - player_y);
            strcpy(arpg_action_log, "CHOP: Swinging the axe... stand still.");
        } else {
            strcpy(arpg_action_log, HasInventoryItem("Axe") ? "CHOP: Equip the Axe in the inventory to chop trees." : "CHOP: You need an Axe to chop trees.");
        }
        return;
    }

    if (target_tile == 1 && IsCliffTile(target_x, target_y)) { if (has_pickaxe) strcpy(arpg_action_log, "CLIFF: This rock face is far too solid to mine."); return; }
    if (target_tile == 1 || target_tile == 3) {
        if (has_pickaxe) {
            if (!ToolTire(TOOL_MINE_STAMINA)) return;
            mine_frame = MINE_SWING;
            SetHeroFacing8(FxI(target_x) + FX(0.5) - player_x, FxI(target_y) + FX(0.5) - player_y);
            SpawnTreeDebris(FxI(target_x), FxI(target_y));
            int iron = IronVeinAt(target_x, target_y) ? 1 + rand() % 2 : 0;
            int gained_stone = iron ? 1 : 2 + (rand() % 3);
            AddMaterialToInventory("Stone", gained_stone);
            if (iron) AddMaterialToInventory("Iron Ore", iron);
            RememberTileCleared(target_x, target_y, target_tile);
            VISUAL_MAP[target_y][target_x] = 0;
            if (iron) sprintf(arpg_action_log, "MINE: An iron vein! +%d Iron Ore, +%d stone.", iron, gained_stone);
            else sprintf(arpg_action_log, "MINE: Quarried stone rock, +%d stone!", gained_stone);
        } else {
            strcpy(arpg_action_log, HasInventoryItem("Pickaxe") ? "MINE: Equip the Pickaxe in the inventory to mine rocks." : "MINE: You need a Pickaxe to mine rocks.");
        }
        return;
    }

    if (!build_mode && (ToolEquipped("Hammer") || ToolEquipped("Shovel") || ToolEquipped("Hoe"))) {
        strcpy(arpg_action_log, "BUILD: Press B (or hold Back and press A) for build mode to use that tool.");
        return;
    }

    // X/C never lights a new campfire (that is done from the inventory menu via
    // HandleMenuLightFire() to avoid accidental wood loss); it only feeds one.
    strcpy(arpg_action_log, "INTERACT: Nothing to chop or mine here.");
}

// Tools tire the hero like swings do; too winded and the work has to wait.
int ToolTire(fx cost) {
    if (HeroExhausted() || player_stamina < cost) { strcpy(arpg_action_log, "TIRED: Too winded to work. Catch your breath first."); return 0; }
    player_stamina -= cost; stamina_rest_timer = 0;
    return 1;
}

int IsFacingWater(void) {
    int x = FxTrunc(player_x), y = FxTrunc(player_y);
    if (VISUAL_MAP[y][x] == 12) return 1;
    if (player_facing == FACE_UP) y--;
    else if (player_facing == FACE_DOWN) y++;
    else if (player_facing == FACE_LEFT) x--;
    else x++;
    return x >= 0 && x < MAP_SIZE && y >= 0 && y < MAP_SIZE && VISUAL_MAP[y][x] == 12;
}

int IsFacingFishWater(void) {
    int x = FxTrunc(player_x), y = FxTrunc(player_y);
    if (VISUAL_MAP[y][x] != 12) {
        if (player_facing == FACE_UP) y--;
        else if (player_facing == FACE_DOWN) y++;
        else if (player_facing == FACE_LEFT) x--;
        else x++;
    }
    if (x < 0 || x >= MAP_SIZE || y < 0 || y >= MAP_SIZE || VISUAL_MAP[y][x] != 12) return 0;
    return (current_screen_index * 17 + y * MAP_SIZE + x) % 3 == 0;
}
