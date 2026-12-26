#include "game.h"

static int IsBowItem(const InventoryItem *item) {
    return strcmp(item->slot, "Weapon") == 0 && strstr(item->name, "Bow") != NULL;
}

// A Bow is a secondary weapon: it can be equipped alongside a sword/axe and is
// fired with RT / F, while the melee weapon stays in hand for A / Space.
void SyncActiveWeapon(void) {
    active_weapon = WEAPON_SWORD;
    bow_equipped = 0;
    int has_melee = 0;
    for (int i = 0; i < player_item_count; i++) {
        if (!player_inventory[i].is_equipped || strcmp(player_inventory[i].slot, "Weapon") != 0) continue;
        if (IsBowItem(&player_inventory[i])) { bow_equipped = 1; continue; }
        if (!has_melee) {
            active_weapon = strcmp(player_inventory[i].name, "Axe") == 0 ? WEAPON_AXE :
                            strcmp(player_inventory[i].name, "Spear") == 0 ? WEAPON_SPEAR : WEAPON_SWORD;
            has_melee = 1;
        }
    }
    if (!has_melee && bow_equipped) active_weapon = WEAPON_BOW;
}

// Groups the pack by type (weapons, armor, shields, tools, food, materials),
// equipped gear first within each group, then alphabetically.
static int SlotRank(const char *slot) {
    static const char *order[] = { "Weapon", "Armor", "Shield", "Head", "Cloak", "Clothes", "Ring", "Tool", "Food", "Material" };
    for (int i = 0; i < 10; i++) if (strcmp(slot, order[i]) == 0) return i;
    return 10;
}

static int CompareItems(const void *a, const void *b) {
    const InventoryItem *x = a, *y = b;
    int d = SlotRank(x->slot) - SlotRank(y->slot);
    if (d) return d;
    if (x->is_equipped != y->is_equipped) return y->is_equipped - x->is_equipped;
    return strcmp(x->name, y->name);
}

void SortInventory(void) {
    if (player_item_count < 2) return;
    qsort(player_inventory, player_item_count, sizeof(InventoryItem), CompareItems);
    for (int i = 0; i < player_item_count; i++) player_inventory[i].id = i + 1;
    selected_inv_index = 0;
    strcpy(arpg_action_log, "INVENTORY: Sorted by type.");
}

void ToggleEquipSelectedItem(void) {
    if (player_item_count == 0) return;
    InventoryItem *item = &player_inventory[selected_inv_index];

    // Raw materials (Wood/Stone) can't be worn or wielded; they always count
    // toward carry weight, so equipping them makes no sense.
    if (strcmp(item->slot, "Material") == 0) {
        strcpy(arpg_action_log, "INVENTORY: That can't be equipped.");
        return;
    }

    if (item->is_equipped) {
        item->is_equipped = 0;
        SyncActiveWeapon();
        if (!strcmp(item->name, "Wood Cart")) strcpy(arpg_action_log, "INVENTORY: Wood Cart packed away.");
        else sprintf(arpg_action_log, "INVENTORY: Unequipped %s", item->name);
    } else {
        int item_is_bow = IsBowItem(item), tool = strcmp(item->slot, "Tool") == 0, work = IsWorkTool(item->name);
        for (int i = 0; i < player_item_count; i++) {
            InventoryItem *o = &player_inventory[i];
            if (strcmp(o->slot, item->slot) != 0) continue;
            if (tool ? work && IsWorkTool(o->name) : IsBowItem(o) == item_is_bow) o->is_equipped = 0;
        }
        item->is_equipped = 1;
        SyncActiveWeapon();
        if (!strcmp(item->name, "Wood Cart"))
            strcpy(arpg_action_log, "INVENTORY: Wood Cart deployed. It rolls behind you until you unequip it here.");
        else if (work)
            sprintf(arpg_action_log, "INVENTORY: Equipped %s. X uses it on what you face.", item->name);
        else if (item_is_bow) sprintf(arpg_action_log, "INVENTORY: Equipped %s as secondary (RT / F to shoot)", item->name);
        else sprintf(arpg_action_log, "INVENTORY: Equipped %s", item->name);
    }
    RecalculateCarriedWeight();
}

// Single context-sensitive "use" action for whatever item is currently
// selected in the inventory (bound to A on gamepad / "1" on keyboard):
//   Weapon/Armor/Shield -> equip/unequip
//   Matches              -> ignite a campfire (consumes 1 Match + 2 Wood)
//   Fish/Apple            -> eat to restore health
//   Tools                 -> equip/unequip: a tool only works while equipped, one work
//                            tool in hand at a time; equipping the Wood Cart deploys it
void HandleInventoryPrimaryAction(void) {
    if (player_item_count == 0) return;
    InventoryItem *item = &player_inventory[selected_inv_index];
    if (strcmp(item->name, "Matches") == 0) {
        HandleMenuLightFire();
    } else if (strcmp(item->name, "Wood") == 0 && AddWoodToNearbyFire()) {
        // handled inside AddWoodToNearbyFire()
    } else if (strcmp(item->name, "Strategy Guide") == 0) {
        guide_flash_until = GetTickCount() + GUIDE_FLASH_MS; card_guide_unlocked = 1;
        strcpy(arpg_action_log, "CARD GAME STRATEGY GUIDE: secret card combos revealed!");
    } else if (strcmp(item->name, "Peyote") == 0) {
        EatPeyote();
    } else if (strcmp(item->name, "Fish") == 0 || strcmp(item->name, "Apple") == 0 || strcmp(item->name, "Turnip") == 0 ||
               strcmp(item->name, "Carrot") == 0 || UpdatedFoodHeal(item->name) > 0 || CropHeal(item->name) > 0) {
        ConsumeSelectedFood();
    } else if (strcmp(item->slot, "Weapon") == 0 || strcmp(item->slot, "Armor") == 0 || strcmp(item->slot, "Shield") == 0 ||
               strcmp(item->slot, "Ring") == 0 || IsClothingSlot(item->slot)) {
        ToggleEquipSelectedItem();
    } else if (strcmp(item->slot, "Tool") == 0) {
        ToggleEquipSelectedItem();
    } else {
        strcpy(arpg_action_log, "INVENTORY: Nothing to do with that item.");
    }
}

WeaponStats *GetEquippedWeaponStats(void) {
    for (int i = 0; i < player_item_count; i++) {
        if (!player_inventory[i].is_equipped || strcmp(player_inventory[i].slot, "Weapon") != 0) continue;
        if (IsBowItem(&player_inventory[i])) continue;
        for (int j = 0; j < WEAPON_CATALOG_COUNT; j++) if (strcmp(player_inventory[i].name, weapon_catalog[j].name) == 0) return &weapon_catalog[j];
        if (strcmp(player_inventory[i].name, "Iron Sword") == 0) return &weapon_catalog[0];
        if (strcmp(player_inventory[i].name, "Silver Dagger") == 0) return &weapon_catalog[LOOT_DAGGER - 1];
        if (strcmp(player_inventory[i].name, "Axe") == 0) return &weapon_catalog[2];
    }
    return NULL;
}

static int WearEquipped(int want_bow) {
    for (int i = 0; i < player_item_count; i++) {
        InventoryItem *item = &player_inventory[i];
        if (!item->is_equipped || strcmp(item->slot, "Weapon") != 0 || item->durability_max <= 0) continue;
        if (IsBowItem(item) != want_bow) continue;
        if (--item->durability_current <= 0) {
            sprintf(arpg_action_log, "%s broke!", item->name);
            for (int j = i; j < player_item_count - 1; j++) player_inventory[j] = player_inventory[j + 1];
            player_item_count--;
            RecalculateCarriedWeight();
            SyncActiveWeapon();
            return 1;
        }
        return 0;
    }
    return 0;
}

int WearEquippedWeapon(void) { return WearEquipped(0); }
int WearEquippedBow(void) { return WearEquipped(1); }

// Canonical weight-per-item lookup used across the inventory system. Matches
// the player-specified reference scale (Wood 1, Stone 1, Matches 1, Dagger 1,
// Short Bow 1.5, Fishing Pole 2, Short Sword 2, Long Bow 2, Axe 4, Iron Sword
// 4, Armor 5, Shield 3) with sensible proportional defaults for every other
// item already present in the game. This weight only ever counts against the
// carry limit while an item sits unequipped in the pack - see
// RecalculateCarriedWeight(), which excludes anything currently worn/wielded.
fx GetNamedItemWeight(const char *name) {
    if (strcmp(name, "Wood") == 0) return CartDeployed() ? FX(0.1) : FX(0.4);
    if (strcmp(name, "Stone") == 0) return CartDeployed() ? FX(0.15) : FX(0.6);
    if (strcmp(name, "Short Sword") == 0) return FxI(2);
    if (strcmp(name, "Long Bow") == 0) return FxI(2);
    if (strcmp(name, "Short Bow") == 0) return FX(1.5);
    fx edited = UpdatedItemWeight(name);
    if (edited >= FxI(0)) return edited;
    if (strcmp(name, "Dagger") == 0 || strcmp(name, "Silver Dagger") == 0) return FxI(1);
    if (strcmp(name, "Garlic") == 0) return FX(0.2);
    if (strcmp(name, "Wood Cart") == 0) return FxI(6);
    if (strcmp(name, "Hoe") == 0) return FxI(2);
    if (strcmp(name, "Hammer") == 0 || strcmp(name, "Shovel") == 0) return FxI(2);
    if (strcmp(name, "Rope") == 0) return FxI(1);
    if (strcmp(name, "Grappling Hook") == 0) return FxI(2);
    if (strcmp(name, "Climbing Gear") == 0) return FxI(4);
    if (strcmp(name, "Seeds") == 0) return FX(0.1);
    if (strcmp(name, "Turnip") == 0 || strcmp(name, "Carrot") == 0) return FX(0.5);
    if (strcmp(name, "Iron Ore") == 0) return CartDeployed() ? FX(0.2) : FX(0.8);
    if (strcmp(name, "Peyote") == 0) return FX(0.2);
    if (strcmp(name, "Long Sword") == 0) return FxI(5);
    if (strcmp(name, "Axe") == 0) return FxI(4);
    if (strcmp(name, "Spear") == 0) return FxI(3);
    if (strcmp(name, "Mace") == 0) return FxI(5);
    if (strcmp(name, "Raft") == 0) return FxI(8);
    if (strcmp(name, "Canoe") == 0) return FxI(6);
    if (strcmp(name, "Boat") == 0) return FxI(4);
    if (strcmp(name, "Horse") == 0) return FxI(0); // it carries itself
    if (strcmp(name, "Night Vision Ring") == 0) return FX(0.1);
    if (strcmp(name, "Strategy Guide") == 0) return FX(0.5);
    if (strcmp(name, "Rusty Sword") == 0) return FxI(2);
    if (strcmp(name, "Iron Sword") == 0) return FxI(4);
    if (strcmp(name, "Wooden Shield") == 0) return FxI(3);
    if (strcmp(name, "Leather Armor") == 0) return FxI(5);
    if (strcmp(name, "Pickaxe") == 0) return FxI(3);
    if (strcmp(name, "Fishing Pole") == 0) return FxI(2);
    if (strcmp(name, "Fish") == 0) return FxI(1);
    if (strcmp(name, "Apple") == 0) return FX(0.5);
    if (strcmp(name, "Matches") == 0) return FxI(1);
    if (strcmp(name, "Dragon Scale Armor") == 0) return FxI(6);
    if (strcmp(name, "Musashi's Blade") == 0) return FxI(1);
    if (strcmp(name, "Fur Mantle") == 0 || strcmp(name, "Padded Gambeson") == 0) return FxI(2);
    if (strstr(name, "Cloak") || strcmp(name, "Leather Jerkin") == 0) return FX(1.5);
    if (ClothingColor(name) != CLOTH_UNKNOWN) return FX(0.5);
    return FxI(0);
}

const char *WornItem(const char *slot) {
    for (int i = 0; i < player_item_count; i++)
        if (player_inventory[i].is_equipped && strcmp(player_inventory[i].slot, slot) == 0) return player_inventory[i].name;
    return NULL;
}

int IsClothingSlot(const char *slot) {
    return strcmp(slot, "Head") == 0 || strcmp(slot, "Cloak") == 0 || strcmp(slot, "Clothes") == 0;
}

COLORREF ClothingColor(const char *name) {
    static const struct { const char *name; COLORREF c; } dyes[] = {
        { "Cloth Hood", RGB(70, 58, 44) }, { "Straw Hat", RGB(215, 185, 100) }, { "Wool Cap", RGB(150, 40, 40) },
        { "Leather Cap", RGB(110, 72, 40) }, { "Feathered Hat", RGB(40, 90, 60) },
        { "Travel Cloak", RGB(105, 80, 50) }, { "Wool Cloak", RGB(120, 120, 125) }, { "Black Cloak", RGB(24, 20, 28) },
        { "Fur Mantle", RGB(200, 190, 170) }, { "Linen Shirt", RGB(225, 215, 190) }, { "Work Smock", RGB(120, 135, 90) },
        { "Leather Jerkin", RGB(125, 85, 50) }, { "Padded Gambeson", RGB(170, 150, 110) },
    };
    for (int i = 0; i < (int)(sizeof(dyes) / sizeof(dyes[0])); i++) if (strcmp(name, dyes[i].name) == 0) return dyes[i].c;
    return CLOTH_UNKNOWN;
}

// Recomputes current_payload_weight from scratch by summing the weight of
// every inventory stack that is NOT currently equipped/worn. Equipped gear
// (active weapon, worn armor/shield) is carried on the body and never counts
// against the pack's carry limit - only loose inventory items do. Call this
// any time player_inventory, quantities, or equip state changes instead of
// manually incrementing/decrementing the total.
void RecalculateCarriedWeight(void) {
    fx total = FxI(0);
    for (int i = 0; i < player_item_count; i++) {
        const char *n = player_inventory[i].name; // hauls weigh less once the cart is out
        if (!strcmp(n, "Wood") || !strcmp(n, "Stone") || !strcmp(n, "Iron Ore")) player_inventory[i].weight = GetNamedItemWeight(n);
        if (!player_inventory[i].is_equipped) {
            total += player_inventory[i].weight * player_inventory[i].quantity;
        }
    }
    current_payload_weight = total;
}

int AddInventoryItem(const char *name, const char *slot, int quantity) {
    if (player_item_count >= MAX_INVENTORY_ITEMS) return 0;
    player_inventory[player_item_count].id = player_item_count + 1;
    strncpy(player_inventory[player_item_count].name, name, 31);
    player_inventory[player_item_count].name[31] = '\0';
    strncpy(player_inventory[player_item_count].slot, slot, 31);
    player_inventory[player_item_count].slot[31] = '\0';
    player_inventory[player_item_count].is_equipped = 0;
    player_inventory[player_item_count].quantity = quantity;
    player_inventory[player_item_count].weight = GetNamedItemWeight(name);
    player_inventory[player_item_count].durability_current = 0;
    player_inventory[player_item_count].durability_max = 0;
    player_inventory[player_item_count].damage = 0;
    player_item_count++;
    return 1;
}

// Food, materials and matches stack up to MAX_STACK per inventory slot.
int IsStackableItem(const char *name, const char *slot) {
    return strcmp(slot, "Food") == 0 || strcmp(slot, "Material") == 0 || strcmp(name, "Matches") == 0;
}

static int StackRoom(const char *name) {
    int room = 0;
    for (int i = 0; i < player_item_count; i++)
        if (strcmp(player_inventory[i].name, name) == 0 && player_inventory[i].quantity < MAX_STACK) room += MAX_STACK - player_inventory[i].quantity;
    return room;
}

// Tops up existing stacks first, then opens new slots. Returns 1 if all fit
// (nothing is added when it would not).
int AddStackableItem(const char *name, const char *slot, int quantity) {
    int free_slots = MAX_INVENTORY_ITEMS - player_item_count;
    if (StackRoom(name) + free_slots * MAX_STACK < quantity) return 0;
    for (int i = 0; i < player_item_count && quantity > 0; i++) {
        InventoryItem *it = &player_inventory[i];
        if (strcmp(it->name, name) != 0 || it->quantity >= MAX_STACK) continue;
        int add = MAX_STACK - it->quantity; if (add > quantity) add = quantity;
        it->quantity += add; quantity -= add;
    }
    while (quantity > 0) {
        int add = quantity < MAX_STACK ? quantity : MAX_STACK;
        AddInventoryItem(name, slot, add);
        quantity -= add;
    }
    return 1;
}

fx CarryLimit(void) {
    return FxI(150) + FxI(10) * stat_spent[0]; // each STR point spent carries 10 more
}

// Returns the inventory slot index owning a stack named `name`, or -1 if the
// player doesn't currently have any.
int FindInventoryItemIndex(const char *name) {
    for (int i = 0; i < player_item_count; i++) {
        if (strcmp(player_inventory[i].name, name) == 0) return i;
    }
    return -1;
}

// Raw gathered quantity (e.g. Wood/Stone) currently sitting in the pack.
int GetMaterialCount(const char *name) {
    int total = 0;
    for (int i = 0; i < player_item_count; i++) if (strcmp(player_inventory[i].name, name) == 0) total += player_inventory[i].quantity;
    return total;
}

// Adds gathered material (Wood/Stone) straight into the weighted inventory,
// stacking onto an existing slot when one already exists so Wood/Stone show
// up, carry weight, and can be sold or dropped exactly like any other item.
void AddMaterialToInventory(const char *name, int quantity) {
    if (quantity <= 0) return;
    AddStackableItem(name, "Material", quantity);
    RecalculateCarriedWeight();
}

// Removes up to `quantity` of a named material, deleting the slot entirely
// once it reaches zero. Returns 1 on success, 0 if not enough is owned.
int ConsumeMaterialFromInventory(const char *name, int quantity) {
    if (GetMaterialCount(name) < quantity) return 0;
    // Take from the last stacks first so the fuller, older stack stays put.
    for (int idx = player_item_count - 1; idx >= 0 && quantity > 0; idx--) {
        if (strcmp(player_inventory[idx].name, name) != 0) continue;
        int take = player_inventory[idx].quantity < quantity ? player_inventory[idx].quantity : quantity;
        player_inventory[idx].quantity -= take; quantity -= take;
        if (player_inventory[idx].quantity <= 0) {
            for (int i = idx; i < player_item_count - 1; i++) player_inventory[i] = player_inventory[i + 1];
            player_item_count--;
        }
    }
    if (selected_inv_index >= player_item_count && player_item_count > 0) selected_inv_index = player_item_count - 1;
    RecalculateCarriedWeight();
    return 1;
}

fx LootWeight(int item_id) {
    if (item_id >= LOOT_SHORT_SWORD && item_id <= LOOT_LAST_WEAPON) return weapon_catalog[item_id - 1].weight;
    return (item_id == LOOT_FISH || item_id == LOOT_APPLE) ? GetNamedItemWeight(item_id == LOOT_FISH ? "Fish" : "Apple") : FxI(0);
}

int AddLootToInventory(int item_id, int quantity) {
    const char *name;
    const char *slot;
    WeaponStats *weapon = NULL;
    if (item_id >= LOOT_SHORT_SWORD && item_id <= LOOT_LAST_WEAPON) {
        weapon = &weapon_catalog[item_id - 1];
        name = weapon->name; slot = item_id == LOOT_SHORT_BOW ? "Weapon" : "Weapon";
    } else if (item_id == LOOT_FISH) { name = "Fish"; slot = "Food"; }
    else if (item_id == LOOT_APPLE) { name = "Apple"; slot = "Food"; }
    else return 0;

    fx weight = LootWeight(item_id) * quantity;
    if (current_payload_weight + weight > CarryLimit()) return 0;
    if (!weapon) {
        if (!AddStackableItem(name, slot, quantity)) return 0;
        RecalculateCarriedWeight();
        return 1;
    }
    if (!AddInventoryItem(name, slot, quantity)) return 0;
    InventoryItem *item = &player_inventory[player_item_count - 1];
    item->weight = LootWeight(item_id);
    if (weapon) {
        item->damage = weapon->damage;
        item->durability_current = item->durability_max = weapon->durability_max;
    }
    RecalculateCarriedWeight();
    return 1;
}

static int SpotHasLoot(fx x, fx y) {
    for (int i = 0; i < MAX_GROUND_LOOT; i++)
        if (ground_loot[i].active && ground_loot[i].screen_id == current_screen_index && FxAbs(ground_loot[i].x - x) < FX(0.45) && FxAbs(ground_loot[i].y - y) < FX(0.45)) return 1;
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++)
        if (dropped_items[i].active && dropped_items[i].screen_id == current_screen_index && FxAbs(dropped_items[i].x - x) < FX(0.45) && FxAbs(dropped_items[i].y - y) < FX(0.45)) return 1;
    return 0;
}

// Picks a walkable, uncluttered spot near (x, y) so drops never land inside
// trees, rocks or water or on top of another drop. center_first tries (x, y)
// itself before the ring around it (nearest free tile); otherwise the ring is
// walked from a random direction so loot scatters around a fallen monster.
void FindDropSpot(fx x, fx y, int center_first, fx *ox, fx *oy) {
    static const fx ring[12][2] = { {FX(0.7), 0}, {FX(0.5), FX(0.5)}, {0, FX(0.7)}, {-FX(0.5), FX(0.5)}, {-FX(0.7), 0}, {-FX(0.5), -FX(0.5)},
                                       {0, -FX(0.7)}, {FX(0.5), -FX(0.5)}, {FX(1.3), 0}, {0, FX(1.3)}, {-FX(1.3), 0}, {0, -FX(1.3)} };
    if (center_first && PlayerCanStandAt(x, y) && !SpotHasLoot(x, y)) { *ox = x; *oy = y; return; }
    int start = center_first ? 0 : rand() % 8;
    for (int k = 0; k < 12; k++) {
        int i = k < 8 ? (start + k) % 8 : k;
        fx tx = x + ring[i][0], ty = y + ring[i][1];
        if (PlayerCanStandAt(tx, ty) && !SpotHasLoot(tx, ty)) { *ox = tx; *oy = ty; return; }
    }
    *ox = x; *oy = y;
}

void DropGroundLoot(fx x, fx y, int item_id, int quantity) {
    FindDropSpot(x, y, 0, &x, &y);
    for (int i = 0; i < MAX_GROUND_LOOT; i++) {
        if (!ground_loot[i].active) {
            ground_loot[i].x = x; ground_loot[i].y = y;
            ground_loot[i].item_id = item_id; ground_loot[i].quantity = quantity;
            ground_loot[i].screen_id = current_screen_index; ground_loot[i].active = 1;
            return;
        }
    }
}

int TryPickupGroundLoot(void) {
    for (int i = 0; i < MAX_GROUND_LOOT; i++) {
        GroundLoot *loot = &ground_loot[i];
        if (!loot->active || loot->screen_id != current_screen_index || !IsNearPoint(loot->x, loot->y, FX(1.2))) continue;
        if (loot->item_id == LOOT_GOLD) {
            gold_count += loot->quantity; loot->active = 0;
            sprintf(arpg_action_log, "PICKUP: %d gold", loot->quantity);
            return 1;
        }
        if (AddLootToInventory(loot->item_id, loot->quantity)) {
            sprintf(arpg_action_log, "PICKUP: %s x%d", loot->item_id == LOOT_FISH ? "Fish" :
                loot->item_id == LOOT_APPLE ? "Apple" : weapon_catalog[loot->item_id - 1].name, loot->quantity);
            loot->active = 0;
        } else {
            sprintf(arpg_action_log, "Inventory full! (%s/%s weight)", FxStr(current_payload_weight, 1), FxStr(CarryLimit(), 1));
        }
        return 1;
    }
    return 0;
}

int IsLegendaryItemName(const char *name) {
    for (int i = 0; i < MERCH_ITEMS; i++) {
        if (merchant_catalog[i].rarity == RARITY_LEGENDARY && strcmp(merchant_catalog[i].name, name) == 0) return 1;
    }
    return strcmp(name, "Musashi's Blade") == 0;
}

void ExpireDroppedItems(void) {
    DWORD now = GetTickCount();
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        DroppedInventoryItem *drop = &dropped_items[i];
        if (drop->active && !drop->legendary && (DWORD)(now - drop->dropped_at) >= DROPPED_ITEM_LIFETIME_MS) drop->active = 0;
    }
}

void ClearLegendaryDrops(void) {
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) if (dropped_items[i].legendary) dropped_items[i].active = 0;
}

// Removes the currently-selected inventory item (its whole stack) and places
// it on the ground just in front of the hero, where it can be walked back
// over and picked up again later. This is the new "drop item" action.
void DropSelectedItem(void) {
    if (player_item_count == 0) { strcpy(arpg_action_log, "No item selected to drop."); return; }
    InventoryItem *item = &player_inventory[selected_inv_index];
    if (strcmp(item->name, "Musashi's Blade") == 0) {
        strcpy(arpg_action_log, "INVENTORY: This blade cannot be sold, traded, or dropped."); return;
    }

    int slot = -1;
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) if (!dropped_items[i].active) { slot = i; break; }
    if (slot == -1) { strcpy(arpg_action_log, "Too much clutter nearby to drop anything else."); return; }

    fx dx = FxI(0), dy = FxI(0);
    if (player_facing == FACE_UP) dy = -FxI(1);
    else if (player_facing == FACE_DOWN) dy = FxI(1);
    else if (player_facing == FACE_LEFT) dx = -FxI(1);
    else dx = FxI(1);

    FindDropSpot(player_x + dx, player_y + dy, 1, &dropped_items[slot].x, &dropped_items[slot].y);
    dropped_items[slot].screen_id = current_screen_index;
    dropped_items[slot].item = *item;
    dropped_items[slot].active = 1;
    dropped_items[slot].dropped_at = GetTickCount();
    dropped_items[slot].legendary = IsLegendaryItemName(item->name);

    int was_equipped = item->is_equipped;
    char dropped_name[32]; strcpy(dropped_name, item->name);
    int dropped_qty = item->quantity;

    for (int i = selected_inv_index; i < player_item_count - 1; i++) player_inventory[i] = player_inventory[i + 1];
    player_item_count--;
    if (selected_inv_index >= player_item_count && player_item_count > 0) selected_inv_index = player_item_count - 1;
    RecalculateCarriedWeight();
    sprintf(arpg_action_log, "DROPPED: %s x%d", dropped_name, dropped_qty);
    if (was_equipped) SyncActiveWeapon();
}

// Dropped items are never picked up automatically; X (HandleContextInteract)
// picks up the one the hero is standing on. Returns 1 if X was used up.
int TryPickupDroppedItems(void) {
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        DroppedInventoryItem *drop = &dropped_items[i];
        if (!drop->active || drop->screen_id != current_screen_index || !IsNearPoint(drop->x, drop->y, FxI(1))) continue;
        if (player_item_count >= MAX_INVENTORY_ITEMS || current_payload_weight + drop->item.weight * drop->item.quantity > CarryLimit()) {
            sprintf(arpg_action_log, "Inventory full! (%s/%s weight)", FxStr(current_payload_weight, 1), FxStr(CarryLimit(), 1));
            return 1;
        }
        drop->item.is_equipped = 0;
        if (IsStackableItem(drop->item.name, drop->item.slot)) {
            if (!AddStackableItem(drop->item.name, drop->item.slot, drop->item.quantity)) { strcpy(arpg_action_log, "Inventory full!"); return 1; }
        } else {
            player_inventory[player_item_count] = drop->item;
            player_inventory[player_item_count].id = player_item_count + 1;
            player_item_count++;
        }
        RecalculateCarriedWeight();
        sprintf(arpg_action_log, "PICKUP: %s x%d", drop->item.name, drop->item.quantity);
        drop->active = 0;
        return 1;
    }
    return 0;
}

// Full speed up to 70% of carry capacity, then slows steadily to a stop at 100%.
fx WeightSpeedFactor(void) {
    fx load = FxDiv(current_payload_weight, CarryLimit());
    if (load <= FX(0.70)) return FxI(1);
    if (load >= FxI(1)) return FxI(0);
    return FxDiv(FxI(1) - load, FX(0.30));
}

// Silver bites the undead: double melee damage against Dracula.
int SilverWeaponEquipped(void) {
    for (int i = 0; i < player_item_count; i++)
        if (player_inventory[i].is_equipped && strncmp(player_inventory[i].name, "Silver", 6) == 0) return 1;
    return 0;
}

// Worn Night Vision Ring: the night is drawn much brighter.
int NightVisionActive(void) {
    for (int i = 0; i < player_item_count; i++)
        if (player_inventory[i].is_equipped && strcmp(player_inventory[i].name, "Night Vision Ring") == 0) return 1;
    return 0;
}

// Tools only work while equipped. Work tools share the hand; the cart and rope don't.
int IsWorkTool(const char *name) {
    static const char *const tools[7] = { "Pickaxe", "Fishing Pole", "Hoe", "Hammer", "Shovel", "Grappling Hook", "Climbing Gear" };
    for (int i = 0; i < 7; i++) if (!strcmp(name, tools[i])) return 1;
    return 0;
}

// Two items that make something new: select one in the inventory and press 7 (R3).
void CombineSelectedItem(void) {
    static const char *const recipe[][3] = { { "Rope", "Grappling Hook", "Climbing Gear" } };
    if (player_item_count <= 0) return;
    char a[32]; strcpy(a, player_inventory[selected_inv_index].name);
    for (int i = 0; i < (int)(sizeof recipe / sizeof recipe[0]); i++)
        for (int s = 0; s < 2; s++) if (!strcmp(a, recipe[i][s])) {
            if (!HasInventoryItem(recipe[i][1 - s])) { snprintf(arpg_action_log, sizeof(arpg_action_log), "COMBINE: The %s goes with a %s.", a, recipe[i][1 - s]); return; }
            for (int k = 0; k < 2; k++) for (int j = 0; j < player_item_count; j++)
                if (!strcmp(player_inventory[j].name, recipe[i][k])) { player_inventory[j].is_equipped = 0; break; }
            ConsumeMaterialFromInventory(recipe[i][0], 1); ConsumeMaterialFromInventory(recipe[i][1], 1);
            AddStackableItem(recipe[i][2], "Tool", 1); RecalculateCarriedWeight();
            snprintf(arpg_action_log, sizeof(arpg_action_log), "COMBINE: %s + %s = %s. Equip it to climb cliffs.", recipe[i][0], recipe[i][1], recipe[i][2]);
            return;
        }
    strcpy(arpg_action_log, "COMBINE: That doesn't combine with anything you carry.");
}

// Each tool has modes; G (or Back + Y on a pad) cycles them. The Hoe's modes
// after Till are the seed types you carry, so you choose exactly what to plant.
int tool_mode = 0;
const char *EquippedWorkTool(void) {
    for (int i = 0; i < player_item_count; i++)
        if (player_inventory[i].is_equipped && player_inventory[i].quantity > 0 && IsWorkTool(player_inventory[i].name)) return player_inventory[i].name;
    return NULL;
}
static int ToolModeCount(const char *t) {
    if (!strcmp(t, "Shovel") || !strcmp(t, "Climbing Gear")) return 2;
    if (!strcmp(t, "Hoe")) { int n = 1; while (n < 16 && FarmCarriedSeed(n - 1, NULL)) n++; return n; }
    return 1;
}
// Clamps the mode to the tool and points the Hoe's seed choice at the seeds the mode names.
void SyncToolMode(void) {
    const char *t = EquippedWorkTool();
    if (t && tool_mode >= ToolModeCount(t)) tool_mode = 0;
    farm_seed_pick = -1;
    if (t && !strcmp(t, "Hoe") && tool_mode > 0) FarmCarriedSeed(tool_mode - 1, &farm_seed_pick);
}
void ToolModeText(char *buf, int n) {
    const char *t = EquippedWorkTool();
    if (!t) { snprintf(buf, n, "No tool"); return; }
    SyncToolMode();
    const char *m = "Use";
    if (!strcmp(t, "Pickaxe")) m = "Mine";
    else if (!strcmp(t, "Axe")) m = "Chop";
    else if (!strcmp(t, "Fishing Pole")) m = "Cast";
    else if (!strcmp(t, "Hammer")) m = "Build";
    else if (!strcmp(t, "Shovel")) m = tool_mode ? "Fill path" : "Dig path";
    else if (!strcmp(t, "Climbing Gear")) m = tool_mode ? "Swing" : "Climb";
    else if (!strcmp(t, "Hoe") && tool_mode > 0) { snprintf(buf, n, "Hoe: Plant %s", FarmCarriedSeed(tool_mode - 1, NULL)); return; }
    else if (!strcmp(t, "Hoe")) m = "Till";
    snprintf(buf, n, "%s: %s", t, m);
}
void CycleToolMode(void) {
    const char *t = EquippedWorkTool();
    if (!t) { strcpy(arpg_action_log, "MODE: Equip a tool first."); return; }
    tool_mode = (tool_mode + 1) % ToolModeCount(t);
    SyncToolMode();
    char m[64]; ToolModeText(m, sizeof(m));
    snprintf(arpg_action_log, sizeof(arpg_action_log), "MODE: %s", m);
}

int ToolEquipped(const char *name) {
    for (int i = 0; i < player_item_count; i++)
        if (player_inventory[i].is_equipped && player_inventory[i].quantity > 0 && !strcmp(player_inventory[i].name, name)) return 1;
    return 0;
}

int CartDeployed(void) { return ToolEquipped("Wood Cart"); }

int HasInventoryItem(const char *name) {
    for (int i = 0; i < player_item_count; i++) if (player_inventory[i].quantity > 0 && strcmp(player_inventory[i].name, name) == 0) return 1;
    return 0;
}

void ConsumeSelectedFood(void) {
    if (player_item_count <= 0) return;
    InventoryItem *item = &player_inventory[selected_inv_index];
    int heal = strcmp(item->name, "Fish") == 0 ? 10 : strcmp(item->name, "Apple") == 0 ? 15 : strcmp(item->name, "Turnip") == 0 || strcmp(item->name, "Carrot") == 0 ? 12 : 0;
    if (heal == 0) heal = UpdatedFoodHeal(item->name);
    if (heal == 0) heal = CropHeal(item->name);
    if (heal == 0) { strcpy(arpg_action_log, "Use a fish or apple to restore health."); return; }
    player_hp += FxI(heal);
    if (player_hp > max_player_hp) player_hp = max_player_hp;
    if (item->quantity > 1) item->quantity--;
    else {
        for (int i = selected_inv_index; i < player_item_count - 1; i++) player_inventory[i] = player_inventory[i + 1];
        player_item_count--;
        if (selected_inv_index >= player_item_count && player_item_count > 0) selected_inv_index = player_item_count - 1;
    }
    RecalculateCarriedWeight();
    strcpy(arpg_action_log, "Food eaten; health restored.");
}
