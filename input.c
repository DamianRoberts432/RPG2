#include "game.h"

static int gp_run_held = 0, gp_hop_down = 0; // left trigger runs, B hops
static int gp_b_for_menu = 0; // B pressed while a menu was open: it closes the menu, not a hop
#include "worldmap.h"

// 1 while any key, mouse button, gamepad button, trigger or stick is in use.
// Walking: the arrow keys, the d-pad or the left stick pushed well over.
int HeroMoveInput(void) {
    if ((GetAsyncKeyState(VK_LEFT) | GetAsyncKeyState(VK_RIGHT) | GetAsyncKeyState(VK_UP) | GetAsyncKeyState(VK_DOWN)) & 0x8000) return 1;
    XINPUT_STATE s; SecureZeroMemory(&s, sizeof(s));
    if (XInputGetState(0, &s) != ERROR_SUCCESS) return 0;
    XINPUT_GAMEPAD *g = &s.Gamepad;
    return (g->wButtons & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT)) != 0 ||
           abs(g->sThumbLX) > 18000 || abs(g->sThumbLY) > 18000;
}

int AnyPlayerInput(void) {
    for (int vk = 0x01; vk <= 0xFE; vk++) if (GetAsyncKeyState(vk) & 0x8000) return 1;
    XINPUT_STATE s; SecureZeroMemory(&s, sizeof(s));
    if (XInputGetState(0, &s) == ERROR_SUCCESS) {
        XINPUT_GAMEPAD *g = &s.Gamepad;
        if (g->wButtons) return 1;
        // Sticks and triggers count when pushed well over (walking, running) or when
        // they move; a worn stick drifting slightly off centre no longer blocks AFK.
        static int prev[6], have_prev = 0;
        int now_v[6] = { g->sThumbLX, g->sThumbLY, g->sThumbRX, g->sThumbRY, g->bLeftTrigger * 128, g->bRightTrigger * 128 };
        int active = 0;
        for (int i = 0; i < 6; i++) {
            if (now_v[i] > 18000 || now_v[i] < -18000) active = 1;
            if (have_prev && abs(now_v[i] - prev[i]) > 4000) active = 1;
            prev[i] = now_v[i];
        }
        have_prev = 1;
        if (active) return 1;
    }
    return 0;
}

// Delete needs two presses within 3 seconds so it can't happen by accident.
void RequestDeleteSave(void) {
    static DWORD armed_at = 0;
    DWORD now = GetTickCount();
    if (armed_at == 0 || now - armed_at > 3000) {
        armed_at = now;
        strcpy(arpg_action_log, "DELETE SAVE: press again within 3 seconds to confirm.");
        return;
    }
    armed_at = 0;
    WriteLegacy();
    if (DeleteSaveFile()) strcpy(arpg_action_log, "SAVE DELETED. Quit and restart for a fresh world (saving is off until then).");
    else strcpy(arpg_action_log, "DELETE SAVE: could not delete rpg2_save.dat.");
}

void ProcessGamepadInput(void) {
    if (sleep_fade_frame > 0) return;
    XINPUT_STATE state; SecureZeroMemory(&state, sizeof(XINPUT_STATE));
    fx dx = FxI(0), dy = FxI(0);
    
    if (XInputGetState(0, &state) == ERROR_SUCCESS) {
        WORD buttons = state.Gamepad.wButtons;
        if (is_character_creation) {
            static DWORD last_c_tick = 0;
            if (GetTickCount() - last_c_tick > 200) {
                if (buttons & XINPUT_GAMEPAD_DPAD_UP) { selected_creation_field = (selected_creation_field - 1 + CREATION_FIELDS) % CREATION_FIELDS; last_c_tick = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { selected_creation_field = (selected_creation_field + 1) % CREATION_FIELDS; last_c_tick = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_LEFT || buttons & XINPUT_GAMEPAD_DPAD_RIGHT) {
                    int dir = (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) ? 1 : -1;
                    if (selected_creation_field == 0) creation_name_letter_cursor = (creation_name_letter_cursor + dir + 26) % 26;
                    CycleCreationField(selected_creation_field, dir);
                    ApplyClassAndRaceStats(); last_c_tick = GetTickCount();
                }
                if (selected_creation_field == 0) {
                    // Gamepad name entry: cycle a letter with DPAD L/R, then
                    // press A to spell it into the name; X backspaces; Y adds
                    // a space. This replaces the previously non-functional
                    // gamepad name entry (A no longer finalizes creation here).
                    int len = (int)strlen(player_name);
                    if ((buttons & XINPUT_GAMEPAD_A) && len < (int)sizeof(player_name) - 1) {
                        player_name[len] = (char)('A' + creation_name_letter_cursor);
                        player_name[len + 1] = '\0';
                        last_c_tick = GetTickCount();
                    } else if ((buttons & XINPUT_GAMEPAD_X) && len > 0) {
                        player_name[len - 1] = '\0';
                        last_c_tick = GetTickCount();
                    } else if ((buttons & XINPUT_GAMEPAD_Y) && len < (int)sizeof(player_name) - 1) {
                        player_name[len] = ' '; player_name[len + 1] = '\0';
                        last_c_tick = GetTickCount();
                    }
                } else if (buttons & XINPUT_GAMEPAD_A) {
                    if (IsNameValid()) {
                        is_character_creation = 0; ApplyLegacy();
                        creation_error_msg[0] = '\0';
                        sprintf(arpg_action_log, "FORGED: Engine live! Playing as %s %s", race_names[selected_race], class_names[selected_class]);
                    } else {
                        strcpy(creation_error_msg, "Enter a name before starting!");
                    }
                    last_c_tick = GetTickCount();
                }
            } 
            return;
        }
        
        static DWORD last_tab_gp = 0;
        if (is_menu_open && (GetTickCount() - last_tab_gp > 200)) {
            if (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) { current_menu_tab = MenuTabStep(current_menu_tab, -1); last_tab_gp = GetTickCount(); }
            if (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) { current_menu_tab = MenuTabStep(current_menu_tab, 1); last_tab_gp = GetTickCount(); }
            if (current_menu_tab == 1) {
                if (state.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD && world_map_zoom > 1) { world_map_zoom /= 2; last_tab_gp = GetTickCount(); }
                if (state.Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD && world_map_zoom < 8) { world_map_zoom *= 2; last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_LEFT) { WorldMapMoveCursor(-1, 0); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) { WorldMapMoveCursor(1, 0); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_UP) { WorldMapMoveCursor(0, -1); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { WorldMapMoveCursor(0, 1); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_Y) { FolkPickNext(); last_tab_gp = GetTickCount(); }
            }
            
            if (current_menu_tab == 2 && (buttons & XINPUT_GAMEPAD_BACK)) { RequestDeleteSave(); last_tab_gp = GetTickCount(); }
            if (current_menu_tab == MENU_TAB_CARDS) {
                if (buttons & XINPUT_GAMEPAD_DPAD_UP) { CardInspectorMove(-1); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { CardInspectorMove(1); last_tab_gp = GetTickCount(); }
            }
            if (current_menu_tab == MENU_TAB_QUESTS) {
                int u = (buttons & XINPUT_GAMEPAD_DPAD_UP) != 0, d = (buttons & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
                int l = (buttons & XINPUT_GAMEPAD_DPAD_LEFT) != 0, r = (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;
                int t = (buttons & XINPUT_GAMEPAD_A) != 0, a = (buttons & XINPUT_GAMEPAD_Y) != 0;
                if (u || d || l || r || t || a) { AdvJournalInput(u, d, l, r, t, a); last_tab_gp = GetTickCount(); }
            }
            if (current_menu_tab == 0 && (buttons & XINPUT_GAMEPAD_Y)) { stat_assign_mode = !stat_assign_mode; last_tab_gp = GetTickCount(); }
            if (current_menu_tab == 0 && stat_assign_mode) {
                if (buttons & XINPUT_GAMEPAD_DPAD_UP) { stat_cursor = (stat_cursor + STAT_COUNT - 1) % STAT_COUNT; last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { stat_cursor = (stat_cursor + 1) % STAT_COUNT; last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_A) { SpendStatPoint(); last_tab_gp = GetTickCount(); }
            } else if (current_menu_tab == 0 && player_item_count > 0) {
                if (buttons & XINPUT_GAMEPAD_DPAD_UP) { selected_inv_index = (selected_inv_index - 1 + player_item_count) % player_item_count; last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { selected_inv_index = (selected_inv_index + 1) % player_item_count; last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_A) { HandleInventoryPrimaryAction(); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_X) { DropSelectedItem(); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_LEFT_THUMB) { SortInventory(); last_tab_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_RIGHT_THUMB) { CombineSelectedItem(); last_tab_gp = GetTickCount(); }
            }
        }

        static DWORD last_menu_gp = 0;
        if (!(buttons & XINPUT_GAMEPAD_B)) gp_b_for_menu = 0;
        else if (is_menu_open || vendor_menu_open || town_menu || is_character_creation) gp_b_for_menu = 1;
        if ((buttons & XINPUT_GAMEPAD_START) && (GetTickCount() - last_menu_gp > 300)) { // START backs out of talk/shop menus first
            if (town_menu) TownMenuBack();
            else if (vendor_menu_open) { vendor_menu_open = 0; shop_action_menu = 0; }
            else is_menu_open = !is_menu_open;
            last_menu_gp = GetTickCount();
        }
        if ((buttons & XINPUT_GAMEPAD_B) && is_menu_open && (GetTickCount() - last_menu_gp > 300)) { is_menu_open = 0; last_menu_gp = GetTickCount(); return; }
        if (!is_menu_open) {
            // "Y" is the class special ability trigger (gameplay-only). Edge
            // detection ensures it fires exactly once per press, and the
            // cooldown inside FireClassAbility() prevents spamming further.
            int y_down_gp = (buttons & XINPUT_GAMEPAD_Y) != 0;
            if (y_down_gp && !y_button_was_down) {
                FireClassAbility();
            }
            y_button_was_down = y_down_gp;
            static int rb_was_down = 0; // RB: the skill learned from a master
            int rb_down_gp = (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
            if (rb_down_gp && !rb_was_down && !(vendor_menu_open && IsNearMerchant()) && !town_menu) FireLearnedSkill(); // RB is the Sell tab in a shop
            rb_was_down = rb_down_gp;
            static int rs_was_down = 0;
            int rs_down_gp = (buttons & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
            if (rs_down_gp && !rs_was_down) CycleCameraZoom();
            rs_was_down = rs_down_gp;
            static int ls_was_down = 0;
            int ls_down_gp = (buttons & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
            if (ls_down_gp && !ls_was_down && !town_menu && !vendor_menu_open) ToggleLockOn();
            ls_was_down = ls_down_gp;

            int shopping = vendor_menu_open && IsNearMerchant();
            if (!shopping && !town_menu && !QuickWheelUpdate(buttons)) {
                if (buttons & XINPUT_GAMEPAD_DPAD_LEFT)  { dx = -FxI(1); player_facing = FACE_LEFT; }
                if (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) { dx = FxI(1); player_facing = FACE_RIGHT; }
                if (buttons & XINPUT_GAMEPAD_DPAD_UP)    { dy = -FxI(1); player_facing = FACE_UP; }
                if (buttons & XINPUT_GAMEPAD_DPAD_DOWN)  { dy = FxI(1); player_facing = FACE_DOWN; }
                SetHeroFacing8(dx, dy);
            }

            static DWORD last_interact_gp = 0;
            if ((buttons & XINPUT_GAMEPAD_X) && (GetTickCount() - last_interact_gp > 350)) {
                HandleContextInteract();
                last_interact_gp = GetTickCount();
            }

            // Town building menus: up/down pick a row, A confirms once per
            // press, B leaves.
            int town_busy_gp = town_menu;
            static DWORD last_town_gp = 0;
            static int town_a_was_down = 0;
            int town_a_down = (buttons & XINPUT_GAMEPAD_A) != 0;
            if (town_menu && GetTickCount() - last_town_gp > 200) {
                if (buttons & XINPUT_GAMEPAD_DPAD_UP)   { TownMenuMove(-1); last_town_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { TownMenuMove(1); last_town_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_B) { TownMenuBack(); last_town_gp = GetTickCount(); }
            }
            if (town_menu && town_a_down && !town_a_was_down) TownMenuConfirm();
            town_a_was_down = town_a_down;

            // Shop UI: LB switches to the Buy tab (merchant's items for sale),
            // RB switches to the Sell tab (player's inventory). DPAD up/down
            // cycles the highlighted row within whichever tab is active, A
            // confirms the buy/sell, and B closes the shop.
            static DWORD last_vendor_gp = 0;
            if (shopping && (GetTickCount() - last_vendor_gp > 200)) {
                if (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER)  { vendor_tab = 0; shop_action_menu = 0; last_vendor_gp = GetTickCount(); }
                if (buttons & XINPUT_GAMEPAD_RIGHT_SHOULDER) { vendor_tab = 1; shop_action_menu = 0; last_vendor_gp = GetTickCount(); }
                if (vendor_tab == 0 && shop_action_menu) {
                    if (buttons & XINPUT_GAMEPAD_DPAD_UP)   { ShopMoveCursor(-1); last_vendor_gp = GetTickCount(); }
                    if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { ShopMoveCursor(1); last_vendor_gp = GetTickCount(); }
                } else if (vendor_tab == 0) {
                    if (buttons & XINPUT_GAMEPAD_DPAD_UP)   { merchant_selection = (merchant_selection + MERCH_ITEMS - 1) % MERCH_ITEMS; last_vendor_gp = GetTickCount(); }
                    if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { merchant_selection = (merchant_selection + 1) % MERCH_ITEMS; last_vendor_gp = GetTickCount(); }
                } else if (player_item_count > 0) {
                    if (buttons & XINPUT_GAMEPAD_DPAD_UP)   { selected_inv_index = (selected_inv_index + player_item_count - 1) % player_item_count; last_vendor_gp = GetTickCount(); }
                    if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) { selected_inv_index = (selected_inv_index + 1) % player_item_count; last_vendor_gp = GetTickCount(); }
                }
                if (buttons & XINPUT_GAMEPAD_B) { if (shop_action_menu) shop_action_menu = 0; else vendor_menu_open = 0; last_vendor_gp = GetTickCount(); }
                if (state.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) { AskForWork(1); last_vendor_gp = GetTickCount() + 300; }
            }

            static DWORD last_attack_gp = 0;
            WeaponStats *held_weapon = GetEquippedWeaponStats();
            DWORD attack_delay_gp = held_weapon && held_weapon->attack_speed_mult < FxI(1) ?
                (DWORD)FxTrunc(FxDiv(FxI(MELEE_DELAY_MS), held_weapon->attack_speed_mult)) : MELEE_DELAY_MS;
            if (player_stamina < MELEE_SWING_STAMINA) attack_delay_gp = attack_delay_gp * 8 / 5; // tired arms swing slower
            if ((buttons & XINPUT_GAMEPAD_A) && !QuickWheelOpen() && (GetTickCount() - last_attack_gp > attack_delay_gp)) {
                if (shopping) {
                    if (vendor_tab == 0) ShopConfirm(); else HandleVendorSell();
                } else if (!town_busy_gp && active_weapon != WEAPON_BOW) {
                    PerformMeleeAttack();
                }
                last_attack_gp = GetTickCount();
            }
        }

        static DWORD bow_charge_start_gp = 0;
        BYTE rt = state.Gamepad.bRightTrigger;
        gp_run_held = !is_menu_open && state.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        gp_hop_down = !is_menu_open && !vendor_menu_open && !town_menu && !gp_b_for_menu && (state.Gamepad.wButtons & XINPUT_GAMEPAD_B) != 0;
        if (bow_equipped && !is_menu_open && rt > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) {
            if (!is_charging_bow) {
                is_charging_bow = 1;
                bow_charge_start_gp = GetTickCount();
                bow_charge_started_at = bow_charge_start_gp;
                bow_charge_time = FxI(0);
            }
            ChargeBow();
        } else if (is_charging_bow && bow_charge_start_gp != 0) {
            DWORD hold_duration = GetTickCount() - bow_charge_start_gp;
            int is_tap = (hold_duration < 150 || bow_charge_time < FX(0.1));
            if (!player_arrow.active) FirePlayerArrow(is_tap);
            is_charging_bow = 0; bow_charge_time = FxI(0); bow_charge_start_gp = 0;
        }
        static int spear_rt_was_down = 0;
        int spear_rt = rt > XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        if (!bow_equipped && !is_menu_open && active_weapon == WEAPON_SPEAR && spear_rt && !spear_rt_was_down) ThrowSpear();
        spear_rt_was_down = spear_rt;
    }

    if (is_character_creation) {
        static DWORD last_kb_c = 0;
        if (GetTickCount() - last_kb_c > 200) {
            if (GetAsyncKeyState(VK_UP) & 0x8000) { selected_creation_field = (selected_creation_field - 1 + CREATION_FIELDS) % CREATION_FIELDS; last_kb_c = GetTickCount(); }
            if (GetAsyncKeyState(VK_DOWN) & 0x8000) { selected_creation_field = (selected_creation_field + 1) % CREATION_FIELDS; last_kb_c = GetTickCount(); }
            if (selected_creation_field != 0 && ((GetAsyncKeyState(VK_LEFT) & 0x8000) || (GetAsyncKeyState(VK_RIGHT) & 0x8000))) {
                int dir = (GetAsyncKeyState(VK_RIGHT) & 0x8000) ? 1 : -1;
                CycleCreationField(selected_creation_field, dir);
                ApplyClassAndRaceStats(); last_kb_c = GetTickCount();
            }
            // SPACE finalizes creation from the Class/Race fields (legacy
            // shortcut), but while the Name field is selected it is treated
            // as a typed space character instead (see typing block below).
            if (selected_creation_field != 0 && (GetAsyncKeyState(VK_SPACE) & 0x8000)) {
                is_character_creation = 0; ApplyLegacy(); ApplyClassAndRaceStats();
                sprintf(arpg_action_log, "FORGED: Engine live! Playing as %s %s", race_names[selected_race], class_names[selected_class]);
            }
        }

        // ENTER always finalizes creation, regardless of which field is
        // selected, so a typed name can be confirmed without needing to
        // first tab away from the Name field.
        static int enter_was_down = 0;
        int enter_down = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
        if (enter_down && !enter_was_down) {
            is_character_creation = 0; ApplyLegacy(); ApplyClassAndRaceStats();
            sprintf(arpg_action_log, "FORGED: Engine live! Playing as %s %s", race_names[selected_race], class_names[selected_class]);
        }
        enter_was_down = enter_down;

        // Live text entry for the Hero Name field. Edge-triggered per key (not
        // gated by the 200ms cursor-navigation cooldown above) so typing feels
        // responsive. This is the fix for the previously-nonfunctional
        // "add name to character" feature: selecting the Name field used to
        // highlight it but no key ever actually wrote into player_name.
        if (selected_creation_field == 0) {
            static int key_was_down[256] = {0};
            int len = (int)strlen(player_name);
            for (int k = 'A'; k <= 'Z'; k++) {
                int down = (GetAsyncKeyState(k) & 0x8000) != 0;
                if (down && !key_was_down[k] && len < (int)sizeof(player_name) - 1) {
                    int shift_down = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                    player_name[len] = (char)(shift_down ? k : (k + 32));
                    player_name[len + 1] = '\0';
                    len++;
                }
                key_was_down[k] = down;
            }
            int space_down = (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
            if (space_down && !key_was_down[VK_SPACE] && len < (int)sizeof(player_name) - 1) {
                player_name[len] = ' '; player_name[len + 1] = '\0';
            }
            key_was_down[VK_SPACE] = space_down;
            int back_down = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
            if (back_down && !key_was_down[VK_BACK] && len > 0) {
                player_name[len - 1] = '\0';
            }
            key_was_down[VK_BACK] = back_down;
        }
        return;
    }

    static DWORD last_tab_kb = 0;
    static int abandon_key, abandon_press; // watched every poll, so a quick second press still counts
    { int k = (GetAsyncKeyState(VK_DELETE) & 0x8000) != 0 || (GetAsyncKeyState('4') & 0x8000) != 0;
      if (k && !abandon_key) abandon_press = 1;
      abandon_key = k; if (!is_menu_open || current_menu_tab != MENU_TAB_QUESTS) abandon_press = 0; } // only a press made on Quests
    if (is_menu_open && (GetTickCount() - last_tab_kb > 200)) {
        if (GetAsyncKeyState('Q') & 0x8000) { current_menu_tab = MenuTabStep(current_menu_tab, -1); last_tab_kb = GetTickCount(); }
        if (GetAsyncKeyState('E') & 0x8000) { current_menu_tab = MenuTabStep(current_menu_tab, 1); last_tab_kb = GetTickCount(); }
        if (current_menu_tab == 1) {
            if ((GetAsyncKeyState(VK_OEM_MINUS) & 0x8000) && world_map_zoom > 1) { world_map_zoom /= 2; last_tab_kb = GetTickCount(); }
            if ((GetAsyncKeyState(VK_OEM_PLUS) & 0x8000) && world_map_zoom < 8) { world_map_zoom *= 2; last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_LEFT) & 0x8000) { WorldMapMoveCursor(-1, 0); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_RIGHT) & 0x8000) { WorldMapMoveCursor(1, 0); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_UP) & 0x8000) { WorldMapMoveCursor(0, -1); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_DOWN) & 0x8000) { WorldMapMoveCursor(0, 1); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('T') & 0x8000) { FolkPickNext(); last_tab_kb = GetTickCount(); }
        }
        
        if (current_menu_tab == MENU_TAB_CARDS) {
            if (GetAsyncKeyState(VK_UP) & 0x8000) { CardInspectorMove(-1); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_DOWN) & 0x8000) { CardInspectorMove(1); last_tab_kb = GetTickCount(); }
        }
        if (current_menu_tab == MENU_TAB_QUESTS) {
            int u = (GetAsyncKeyState(VK_UP) & 0x8000) != 0, d = (GetAsyncKeyState(VK_DOWN) & 0x8000) != 0;
            int l = (GetAsyncKeyState(VK_LEFT) & 0x8000) != 0, r = (GetAsyncKeyState(VK_RIGHT) & 0x8000) != 0;
            int t = (GetAsyncKeyState('T') & 0x8000) != 0;
            if (u || d || l || r || t || abandon_press) { AdvJournalInput(u, d, l, r, t, abandon_press); last_tab_kb = GetTickCount(); }
        }
        if (current_menu_tab == 0 && (GetAsyncKeyState('P') & 0x8000)) { stat_assign_mode = !stat_assign_mode; last_tab_kb = GetTickCount(); }
        if (current_menu_tab == 0 && stat_assign_mode) {
            if (GetAsyncKeyState(VK_UP) & 0x8000) { stat_cursor = (stat_cursor + STAT_COUNT - 1) % STAT_COUNT; last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_DOWN) & 0x8000) { stat_cursor = (stat_cursor + 1) % STAT_COUNT; last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_RETURN) & 0x8000) { SpendStatPoint(); last_tab_kb = GetTickCount(); }
        } else if (current_menu_tab == 0 && player_item_count > 0) {
            if (GetAsyncKeyState(VK_UP) & 0x8000) { selected_inv_index = (selected_inv_index - 1 + player_item_count) % player_item_count; last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_DOWN) & 0x8000) { selected_inv_index = (selected_inv_index + 1) % player_item_count; last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('1') & 0x8000) { HandleInventoryPrimaryAction(); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('3') & 0x8000) { HandleMenuLightFire(); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('4') & 0x8000) { DropSelectedItem(); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('7') & 0x8000) { CombineSelectedItem(); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('5') & 0x8000) { SortInventory(); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('6') & 0x8000) { BuildChest(); last_tab_kb = GetTickCount(); }
        } else if (current_menu_tab == 2) {
            if (GetAsyncKeyState('1') & 0x8000) { opt_xp_mult += FX(0.5); if (opt_xp_mult > FxI(3)) opt_xp_mult = FX(0.5); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('2') & 0x8000) { opt_loot_mult += FX(0.5); if (opt_loot_mult > FxI(3)) opt_loot_mult = FX(0.5); last_tab_kb = GetTickCount(); }
            if (GetAsyncKeyState('3') & 0x8000) { opt_day_night_speed += FX(0.5); if (opt_day_night_speed > FxI(3)) opt_day_night_speed = FX(0.5); last_tab_kb = GetTickCount(); }
            static int sfx_key, music_key; // toggle once per press, not on key repeat
            int k4 = (GetAsyncKeyState('4') & 0x8000) != 0, k5 = (GetAsyncKeyState('5') & 0x8000) != 0;
            if (k4 && !sfx_key) ToggleSfx();
            if (k5 && !music_key) ToggleMusic();
            sfx_key = k4; music_key = k5;
            static int look_key;
            int k6 = (GetAsyncKeyState(0x36) & 0x8000) != 0;
            if (k6 && !look_key) ToggleLook();
            look_key = k6;
            if (GetAsyncKeyState('9') & 0x8000) { RequestDeleteSave(); last_tab_kb = GetTickCount(); }
        }
        abandon_press = 0; // a press is used once, on whichever tab sees it
    }

    static DWORD last_menu_kb = 0;
    if ((GetAsyncKeyState('M') || GetAsyncKeyState('I')) && (GetTickCount() - last_menu_kb > 300)) {
        if (town_menu) TownMenuBack();
        else if (vendor_menu_open) { vendor_menu_open = 0; shop_action_menu = 0; }
        else is_menu_open = !is_menu_open;
        last_menu_kb = GetTickCount();
    }
    if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) && is_menu_open && (GetTickCount() - last_menu_kb > 300)) { is_menu_open = 0; last_menu_kb = GetTickCount(); }

    if (!is_menu_open) {
        // Keyboard "Y" mirrors the gamepad class special, also edge-triggered.
        int y_down_kb = (GetAsyncKeyState('Y') & 0x8000) != 0;
        if (y_down_kb && !y_key_was_down) {
            FireClassAbility();
        }
        y_key_was_down = y_down_kb;
        static int u_key_was_down = 0; // U: the skill learned from a master
        int u_down_kb = (GetAsyncKeyState('U') & 0x8000) != 0;
        if (u_down_kb && !u_key_was_down) FireLearnedSkill();
        u_key_was_down = u_down_kb;
        static int v_key_was_down = 0;
        int v_down_kb = (GetAsyncKeyState('V') & 0x8000) != 0;
        if (v_down_kb && !v_key_was_down) CycleCameraZoom();
        v_key_was_down = v_down_kb;
        static int b_key_was_down = 0;
        int b_down_kb = (GetAsyncKeyState('B') & 0x8000) != 0;
        if (b_down_kb && !b_key_was_down && !is_menu_open && !vendor_menu_open) ToggleBuildMode();
        b_key_was_down = b_down_kb;
        static int g_key_was_down = 0;
        int g_down_kb = (GetAsyncKeyState('G') & 0x8000) != 0;
        if (g_down_kb && !g_key_was_down && !is_menu_open && !vendor_menu_open) CycleToolMode();
        g_key_was_down = g_down_kb;

        static DWORD last_vendor_kb = 0;
        int shopping_kb = vendor_menu_open && IsNearMerchant();
        if (shopping_kb && GetTickCount() - last_vendor_kb > 220) {
            // Shop UI: Q switches to the Buy tab (merchant's items for sale),
            // E switches to the Sell tab (player's inventory). Bracket keys
            // cycle the highlighted row within the active tab, SPACE/Z
            // confirms, and ESCAPE closes the shop.
            if (GetAsyncKeyState('Q') & 0x8000) { vendor_tab = 0; shop_action_menu = 0; last_vendor_kb = GetTickCount(); }
            if (GetAsyncKeyState('E') & 0x8000) { vendor_tab = 1; shop_action_menu = 0; last_vendor_kb = GetTickCount(); }
            if (vendor_tab == 0 && shop_action_menu) {
                if ((GetAsyncKeyState(VK_OEM_4) | GetAsyncKeyState(VK_UP)) & 0x8000) { ShopMoveCursor(-1); last_vendor_kb = GetTickCount(); }
                if ((GetAsyncKeyState(VK_OEM_6) | GetAsyncKeyState(VK_DOWN)) & 0x8000) { ShopMoveCursor(1); last_vendor_kb = GetTickCount(); }
            } else if (vendor_tab == 0) {
                if ((GetAsyncKeyState(VK_OEM_4) | GetAsyncKeyState(VK_UP)) & 0x8000) { merchant_selection = (merchant_selection + MERCH_ITEMS - 1) % MERCH_ITEMS; last_vendor_kb = GetTickCount(); }
                if ((GetAsyncKeyState(VK_OEM_6) | GetAsyncKeyState(VK_DOWN)) & 0x8000) { merchant_selection = (merchant_selection + 1) % MERCH_ITEMS; last_vendor_kb = GetTickCount(); }
            } else if (player_item_count > 0) {
                if ((GetAsyncKeyState(VK_OEM_4) | GetAsyncKeyState(VK_UP)) & 0x8000) { selected_inv_index = (selected_inv_index + player_item_count - 1) % player_item_count; last_vendor_kb = GetTickCount(); }
                if ((GetAsyncKeyState(VK_OEM_6) | GetAsyncKeyState(VK_DOWN)) & 0x8000) { selected_inv_index = (selected_inv_index + 1) % player_item_count; last_vendor_kb = GetTickCount(); }
            }
            if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { if (shop_action_menu) shop_action_menu = 0; else vendor_menu_open = 0; last_vendor_kb = GetTickCount(); }
            if (GetAsyncKeyState('Q') & 0x8000) { AskForWork(1); last_vendor_kb = GetTickCount() + 300; }
        }

        static DWORD last_eat = 0;
        if ((GetAsyncKeyState('H') & 0x8000) && player_item_count > 0 && GetTickCount() - last_eat > 250) {
            ConsumeSelectedFood(); last_eat = GetTickCount();
        }

        if (!shopping_kb && !town_menu) {
            if (GetAsyncKeyState(VK_LEFT) & 0x8000)  { dx = -FxI(1); player_facing = FACE_LEFT; }
            if (GetAsyncKeyState(VK_RIGHT) & 0x8000) { dx = FxI(1); player_facing = FACE_RIGHT; }
            if (GetAsyncKeyState(VK_UP) & 0x8000)    { dy = -FxI(1); player_facing = FACE_UP; }
            if (GetAsyncKeyState(VK_DOWN) & 0x8000)  { dy = FxI(1); player_facing = FACE_DOWN; }
            SetHeroFacing8(dx, dy);
        }

        int town_busy_kb = town_menu;
        static DWORD last_town_kb = 0;
        static int town_ok_was_down = 0;
        int town_ok_down = ((GetAsyncKeyState(VK_SPACE) | GetAsyncKeyState('Z')) & 0x8000) != 0;
        if (town_menu && GetTickCount() - last_town_kb > 200) {
            if ((GetAsyncKeyState(VK_OEM_4) | GetAsyncKeyState(VK_UP)) & 0x8000) { TownMenuMove(-1); last_town_kb = GetTickCount(); }
            if ((GetAsyncKeyState(VK_OEM_6) | GetAsyncKeyState(VK_DOWN)) & 0x8000) { TownMenuMove(1); last_town_kb = GetTickCount(); }
            if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { TownMenuBack(); last_town_kb = GetTickCount(); }
        }
        if (town_menu && town_ok_down && !town_ok_was_down) TownMenuConfirm();
        town_ok_was_down = town_ok_down;

        static DWORD last_interact_kb = 0;
        if (((GetAsyncKeyState('X') | GetAsyncKeyState('C')) & 0x8000) && (GetTickCount() - last_interact_kb > 350)) {
            HandleContextInteract();
            last_interact_kb = GetTickCount();
        }

        static DWORD last_attack_kb = 0;
        WeaponStats *held_weapon = GetEquippedWeaponStats();
        DWORD attack_delay_kb = held_weapon && held_weapon->attack_speed_mult < FxI(1) ?
            (DWORD)FxTrunc(FxDiv(FxI(MELEE_DELAY_MS), held_weapon->attack_speed_mult)) : MELEE_DELAY_MS;
        if (((GetAsyncKeyState(VK_SPACE) | GetAsyncKeyState('Z')) & 0x8000) && (GetTickCount() - last_attack_kb > attack_delay_kb)) {
            if (shopping_kb) {
                if (vendor_tab == 0) ShopConfirm(); else HandleVendorSell();
            } else if (!town_busy_kb && active_weapon != WEAPON_BOW) {
                PerformMeleeAttack();
            }
            last_attack_kb = GetTickCount();
        }

        static DWORD bow_charge_start_kb = 0;
        int bow_key_down = ((GetAsyncKeyState('F') | GetAsyncKeyState('R')) & 0x8000) != 0;
        if (bow_equipped && bow_key_down) {
            if (!is_charging_bow) {
                is_charging_bow = 1;
                bow_charge_start_kb = GetTickCount();
                bow_charge_started_at = bow_charge_start_kb;
                bow_charge_time = FxI(0);
            }
            ChargeBow();
        } else if (is_charging_bow && bow_charge_start_kb != 0) {
            DWORD hold_duration = GetTickCount() - bow_charge_start_kb;
            int is_tap = (hold_duration < 150 || bow_charge_time < FX(0.1));
            if (!player_arrow.active) FirePlayerArrow(is_tap);
            is_charging_bow = 0; bow_charge_time = FxI(0); bow_charge_start_kb = 0;
        }
        static int spear_key_was_down = 0;
        if (!bow_equipped && active_weapon == WEAPON_SPEAR && !fishing_active && bow_key_down && !spear_key_was_down) ThrowSpear();
        spear_key_was_down = bow_key_down;


        UpdateMouseInput(&dx, &dy);
        static int hop_was_down = 0;
        int hop_down = gp_hop_down || (GetAsyncKeyState('J') & 0x8000) != 0;
        if (hop_down && !hop_was_down && player_stamina > FxI(5) && !HeroAfloat()) { // press again on the way down for a double jump
            if (hero_hop_frame == 0) { StartHeroHop(0); player_stamina -= FxI(5); }
            else if (!hero_hop_double && hero_hop_frame <= hero_hop_len / 2 + 2) { StartHeroHop(1); player_stamina -= FxI(8); }
        }
        hop_was_down = hop_down;
        if (GetTickCount() < hero_held_until) { dx = FxI(0); dy = FxI(0); } // held by a zombie
        int running = (gp_run_held || (GetAsyncKeyState(VK_SHIFT) & 0x8000)) && player_stamina > FxI(0);
        if (dx != FxI(0) || dy != FxI(0)) {
            is_running = 1; run_bob = FxWrapAdd(run_bob, FX(0.4));
            fx race_mult = GetRaceSpeedMultiplier();
            fx speed = FxMul(FxMul(FxMul(FX(0.135), race_mult), WeightSpeedFactor()), FxI(1) + FX(0.02) * stat_spent[1]); if (speed < FX(0.01)) speed = FxI(0);
            if (speed <= FxI(0)) strcpy(arpg_action_log, "OVERLOADED: Too heavy to move! Drop something.");
            // Sprint and exhaustion stay close to the walking pace: sprinting helps you
            // cross a screen, not skip it, and tired legs only drag a little.
            if (HeroMounted()) speed = FxMul(speed, FX(1.78)); // the horse does the running: no stamina spent
            else if (running && !HeroExhausted()) { speed = FxMul(speed, FX(1.44)); player_stamina -= FX(0.15); }
            if (!HeroMounted() && (HeroExhausted() || player_stamina <= FxI(0))) speed = FxMul(speed, FX(0.8)); // one penalty, never stacked
            if (player_stamina <= FxI(0)) {
                strcpy(arpg_action_log, "Exhausted! Rest to recover stamina.");
            } else {
                player_stamina -= FX(0.035); // walking barely tires you; a full bar lasts about a minute
                if (player_stamina < FxI(0)) player_stamina = FxI(0);
            }
            if (IsOnSlipperyGround()) {
                // On ice the hero speeds up and turns gradually; UpdateIceSlide
                // carries the momentum every frame, so they glide to a stop.
                ice_vx += FxMul(FxMul(dx, speed) - ice_vx, FX(0.14));
                ice_vy += FxMul(FxMul(dy, speed) - ice_vy, FX(0.14));
            } else {
                fx tx = player_x + FxMul(dx, speed), ty = player_y + FxMul(dy, speed);
                fx nx, ny;
                if (PlayerTryMove(tx, ty, &nx, &ny)) { player_x = nx; player_y = ny; }
            }
        } else is_running = 0;
    }
}
