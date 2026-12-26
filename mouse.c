#include "game.h"
#include "worldmap.h"

#define BELT_SLOTS 10
static volatile int m_x = 0, m_y = 0, m_lclick = 0, m_rclick = 0, m_wheel = 0, m_xbtn = 0;
static volatile DWORD last_mouse_event = 0;
static int walk_active = 0, target_enemy = -1, belt_sel = 0;
static fx walk_x, walk_y;
static int walk_interact = 0;
void HandleContextInteract(void);
static DWORD walk_started = 0;
static DWORD last_mouse_attack = 0;

void MouseEvent(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) { m_x = (short)LOWORD(lp); m_y = (short)HIWORD(lp); }
    if (msg == WM_LBUTTONDOWN) m_lclick = 1;
    else if (msg == WM_RBUTTONDOWN) m_rclick = 1;
    else if (msg == WM_MOUSEWHEEL) m_wheel += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
    else if (msg == WM_XBUTTONDOWN) m_xbtn = GET_XBUTTON_WPARAM(wp);
    if (msg != WM_MOUSEMOVE) last_mouse_event = GetTickCount();
}

int MouseBusy(void) { return walk_active || GetTickCount() - last_mouse_event < 1000; }

// Inverse of GetIsoCoords (tile centre is half a tile below its top corner).
static void ScreenToWorld(int sx, int sy, fx *wx, fx *wy) {
    fx a = FxI(sx - WINDOW_WIDTH / 2 + cam_x) / (TILE_WIDTH / 2);
    fx b = FxI(sy - TILE_HEIGHT / 2 - WINDOW_HEIGHT / 2 + cam_y + HillAt(player_x, player_y)) / (TILE_HEIGHT / 2);
    *wx = (a + b) / 2; *wy = (b - a) / 2;
}

// The belt holds the first ten weapons, tools and food in the pack.
static int BeltItems(int *idx) {
    int n = 0;
    for (int i = 0; i < player_item_count && n < BELT_SLOTS; i++) {
        const char *s = player_inventory[i].slot;
        if (!strcmp(s, "Weapon") || !strcmp(s, "Food") || !strcmp(s, "Tool")) idx[n++] = i;
    }
    return n;
}

static void UseBeltSlot(int k) {
    int idx[BELT_SLOTS], n = BeltItems(idx);
    if (k < 0 || k >= n) return;
    selected_inv_index = idx[k];
    const char *s = player_inventory[idx[k]].slot;
    if (!strcmp(s, "Food")) ConsumeSelectedFood();
    else if (!strcmp(s, "Weapon")) ToggleEquipSelectedItem();
    else HandleInventoryPrimaryAction();
}

static RECT BeltRect(int k) {
    int w = 46, l = WINDOW_WIDTH / 2 - BELT_SLOTS * w / 2 + k * w;
    RECT r = { l, WINDOW_HEIGHT - 74, l + 42, WINDOW_HEIGHT - 32 };
    return r;
}

static int BeltSlotAt(int x, int y) {
    POINT p = { x, y };
    for (int k = 0; k < BELT_SLOTS; k++) { RECT r = BeltRect(k); if (PtInRect(&r, p)) return k; }
    return -1;
}

// Clicking loot or a villager walks there and does what X would.
static int ClickTargetsInteract(fx wx, fx wy) {
    for (int i = 0; i < MAX_GROUND_LOOT; i++) {
        GroundLoot *l = &ground_loot[i];
        if (l->active && l->screen_id == current_screen_index && FxAbs(l->x - wx) < FX(0.9) && FxAbs(l->y - wy) < FX(0.9)) return 1;
    }
    for (int i = 0; i < MAX_DROPPED_ITEMS; i++) {
        DroppedInventoryItem *d = &dropped_items[i];
        if (d->active && d->screen_id == current_screen_index && FxAbs(d->x - wx) < FX(0.9) && FxAbs(d->y - wy) < FX(0.9)) return 1;
    }
    for (int i = 0; i < village_npc_count; i++)
        if (FxAbs(village_npcs[i].x - wx) < FX(1.2) && FxAbs(village_npcs[i].y - wy) < FX(1.2)) return 1;
    return 0;
}

// Merchant window (160,90 - 640,420): click a tab, click a row to pick it, again to buy/sell.
static void VendorClick(int x, int y) {
    if (y >= 90 && y < 130) {
        if (x >= 160 && x < 310) { vendor_tab = 0; shop_action_menu = 0; }
        else if (x >= 310 && x < 460) { vendor_tab = 1; shop_action_menu = 0; }
        return;
    }
    if (x < 160 || x > 640 || y < 133 || y > 420) return;
    if (vendor_tab == 0 && shop_action_menu) { ShopConfirm(); return; }
    int i = (y - 133) / 20;
    if (i >= 10) return;
    if (vendor_tab == 0) {
        int start = merchant_selection - 5;
        if (start > MERCH_ITEMS - 10) start = MERCH_ITEMS - 10;
        if (start < 0) start = 0;
        int k = start + i; if (k >= MERCH_ITEMS) return;
        if (k == merchant_selection) ShopConfirm(); else merchant_selection = k;
    } else {
        int start = selected_inv_index - 5;
        if (start > player_item_count - 10) start = player_item_count - 10;
        if (start < 0) start = 0;
        int k = start + i; if (k >= player_item_count) return;
        if (k == selected_inv_index) HandleVendorSell(); else selected_inv_index = k;
    }
}

void UpdateMouseInput(fx *dx, fx *dy) {
    int busy = town_menu || vendor_menu_open || is_menu_open;
    static int key_was[BELT_SLOTS];
    for (int k = 0; k < BELT_SLOTS; k++) {
        int down = (GetAsyncKeyState(k == 9 ? '0' : '1' + k) & 0x8000) != 0;
        if (down && !key_was[k] && !busy) UseBeltSlot(k);
        key_was[k] = down;
    }
    if (m_wheel && town_menu) { TownMenuMove(m_wheel); m_wheel = 0; }
    if (m_wheel && vendor_menu_open && shop_action_menu) { ShopMoveCursor(m_wheel); m_wheel = 0; }
    if (m_wheel) { belt_sel = ((belt_sel + m_wheel) % BELT_SLOTS + BELT_SLOTS) % BELT_SLOTS; m_wheel = 0; }
    if (m_xbtn) {
        if (!busy) {
            if (m_xbtn == XBUTTON1) { if (bow_equipped && !player_arrow.active) FirePlayerArrow(1); }
            else UseBeltSlot(belt_sel);
        }
        m_xbtn = 0;
    }
    if (m_rclick) { // right click backs out of a shop
        if (town_menu) TownMenuBack();
        else if (vendor_menu_open) { if (shop_action_menu) shop_action_menu = 0; else vendor_menu_open = 0; }
        else if (!busy) FireClassAbility();
        m_rclick = 0;
    }
    if (m_lclick) {
        m_lclick = 0;
        if (town_menu) TownMenuClick(m_x, m_y);
        else if (vendor_menu_open) VendorClick(m_x, m_y);
        else if (is_menu_open && current_menu_tab == 1) { if (!FolkMapClick(m_x, m_y)) WorldMapClick(m_x, m_y); }
        int slot = busy ? -1 : BeltSlotAt(m_x, m_y);
        if (slot >= 0) UseBeltSlot(slot);
        else if (!busy) {
            ScreenToWorld(m_x, m_y, &walk_x, &walk_y);
            walk_interact = ClickTargetsInteract(walk_x, walk_y);
            StoreEnemy();
            target_enemy = EnemyAtPoint(walk_x, walk_y, FxI(1));
            walk_active = 1; walk_started = GetTickCount();
        }
    }
    if (*dx != FxI(0) || *dy != FxI(0) || busy) { walk_active = 0; return; }
    if (!walk_active) return;
    if (GetTickCount() - walk_started > (target_enemy >= 0 ? 20000u : 6000u)) { walk_active = 0; return; } // blocked or gave up
    fx tx = walk_x, ty = walk_y;
    if (target_enemy >= 0) {
        if (enemies[target_enemy].hearts <= FxI(0)) { walk_active = 0; return; }
        tx = enemies[target_enemy].x; ty = enemies[target_enemy].y;
    }
    fx ddx = tx - player_x, ddy = ty - player_y, d = FxLen(ddx, ddy);
    player_facing = FxAbs(ddx) > FxAbs(ddy) ? (ddx < 0 ? FACE_LEFT : FACE_RIGHT) : (ddy < 0 ? FACE_UP : FACE_DOWN);
    if (target_enemy >= 0 && d < FX(1.5)) { // walked up to it: keep swinging until it falls
        if (GetTickCount() - last_mouse_attack > 290) { PerformMeleeAttack(); last_mouse_attack = GetTickCount(); }
        return;
    }
    if (walk_interact && d < FX(1.1)) { walk_active = 0; walk_interact = 0; HandleContextInteract(); return; }
    if (d < FX(0.25)) { walk_active = 0; return; }
    *dx = FxDiv(ddx, d); *dy = FxDiv(ddy, d);
}

static void Doodle(HDC hdc, int cx, int cy, const InventoryItem *it) {
    const char *n = it->name;
    COLORREF c = RGB(200, 200, 210);
    HPEN pen = CreatePen(PS_SOLID, 2, c); HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    if (strstr(n, "Bow")) { Arc(hdc, cx - 12, cy - 14, cx + 4, cy + 14, cx - 4, cy - 14, cx - 4, cy + 14); MoveToEx(hdc, cx - 4, cy - 13, NULL); LineTo(hdc, cx - 4, cy + 13); }
    else if (!strcmp(it->slot, "Weapon")) { MoveToEx(hdc, cx - 8, cy + 10, NULL); LineTo(hdc, cx + 9, cy - 11); MoveToEx(hdc, cx - 9, cy + 1, NULL); LineTo(hdc, cx - 1, cy + 9); }
    else if (!strcmp(n, "Apple")) { HBRUSH r = CreateSolidBrush(RGB(210, 45, 35)); SelectObject(hdc, r); Ellipse(hdc, cx - 9, cy - 7, cx + 9, cy + 10); SelectObject(hdc, ob); DeleteObject(r); MoveToEx(hdc, cx, cy - 7, NULL); LineTo(hdc, cx + 3, cy - 12); }
    else if (!strcmp(n, "Fish")) { HBRUSH b = CreateSolidBrush(RGB(80, 175, 220)); SelectObject(hdc, b); Ellipse(hdc, cx - 11, cy - 5, cx + 6, cy + 5); POINT t[3] = { { cx + 5, cy }, { cx + 12, cy - 6 }, { cx + 12, cy + 6 } }; Polygon(hdc, t, 3); SelectObject(hdc, ob); DeleteObject(b); }
    else if (!strcmp(n, "Matches")) { for (int k = -1; k <= 1; k++) { MoveToEx(hdc, cx + k * 5, cy + 10, NULL); LineTo(hdc, cx + k * 5, cy - 6); } HBRUSH r = CreateSolidBrush(RGB(220, 50, 40)); RECT tip = { cx - 7, cy - 10, cx + 8, cy - 6 }; FillRect(hdc, &tip, r); DeleteObject(r); }
    else if (strstr(n, "Fishing")) { MoveToEx(hdc, cx - 10, cy + 10, NULL); LineTo(hdc, cx + 10, cy - 10); LineTo(hdc, cx + 10, cy + 6); }
    else if (strstr(n, "Guide")) { Rectangle(hdc, cx - 9, cy - 11, cx + 9, cy + 11); MoveToEx(hdc, cx - 5, cy - 4, NULL); LineTo(hdc, cx + 5, cy - 4); }
    else { HBRUSH b = CreateSolidBrush(RGB(140, 100, 60)); RECT r = { cx - 8, cy - 8, cx + 8, cy + 8 }; FillRect(hdc, &r, b); DeleteObject(b); }
    SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(pen);
}

void DrawBelt(HDC hdc) {
    if (is_menu_open || town_menu || vendor_menu_open) return;
    int idx[BELT_SLOTS], n = BeltItems(idx);
    SetBkMode(hdc, TRANSPARENT);
    for (int k = 0; k < BELT_SLOTS; k++) {
        RECT r = BeltRect(k);
        HBRUSH bg = CreateSolidBrush(RGB(22, 24, 30)); FillRect(hdc, &r, bg); DeleteObject(bg);
        HBRUSH fr = CreateSolidBrush(k == belt_sel ? RGB(255, 225, 90) : RGB(90, 95, 105)); FrameRect(hdc, &r, fr); DeleteObject(fr);
        char lab[8]; snprintf(lab, sizeof(lab), "%d", (k + 1) % 10);
        SetTextColor(hdc, RGB(160, 160, 170)); TextOut(hdc, r.left + 3, r.top + 1, lab, (int)strlen(lab));
        if (k >= n) continue;
        InventoryItem *it = &player_inventory[idx[k]];
        Doodle(hdc, (r.left + r.right) / 2, (r.top + r.bottom) / 2 + 2, it);
        if (it->durability_max > 0 && it->durability_current * 100 < it->durability_max * 15 && (world_frame / 15) % 2 == 0) {
            HBRUSH warn = CreateSolidBrush(RGB(230, 40, 40)); RECT w1 = r, w2 = { r.left + 1, r.top + 1, r.right - 1, r.bottom - 1 };
            FrameRect(hdc, &w1, warn); FrameRect(hdc, &w2, warn); DeleteObject(warn); // worn out: flashes red under 15%
        }
        if (it->is_equipped) { HBRUSH eq = CreateSolidBrush(RGB(90, 200, 120)); RECT e = { r.left + 2, r.bottom - 4, r.right - 2, r.bottom - 2 }; FillRect(hdc, &e, eq); DeleteObject(eq); }
        if (it->quantity > 1) { snprintf(lab, sizeof(lab), "%d", it->quantity); SetTextColor(hdc, RGB(235, 235, 235)); TextOut(hdc, r.right - 16, r.bottom - 18, lab, (int)strlen(lab)); }
    }
}

// Quick-use wheel: hold BACK and the first 4 foods/potions on you ring the hero;
// tap a D-pad direction (up, right, down, left) to use one. Movement pauses while held.
static int wheel_open = 0;
static int WheelItems(int *idx) {
    int n = 0;
    for (int i = 0; i < player_item_count && n < 4; i++) if (!strcmp(player_inventory[i].slot, "Food")) idx[n++] = i;
    return n;
}
int QuickWheelUpdate(WORD buttons) {
    static WORD prev = 0;
    wheel_open = (buttons & XINPUT_GAMEPAD_BACK) != 0 && !is_menu_open;
    WORD pressed = buttons & ~prev; prev = buttons;
    if (!wheel_open) return 0;
    static const WORD dirs[4] = { XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT };
    int idx[4], n = WheelItems(idx);
    for (int k = 0; k < 4; k++) if ((pressed & dirs[k]) && k < n) { selected_inv_index = idx[k]; ConsumeSelectedFood(); }
    if (pressed & XINPUT_GAMEPAD_A) ToggleBuildMode();
    if (pressed & XINPUT_GAMEPAD_Y) CycleToolMode();
    return 1;
}
int QuickWheelOpen(void) { return wheel_open; }
void DrawQuickWheel(HDC hdc) {
    if (!wheel_open) return;
    int idx[4], n = WheelItems(idx), cx = WINDOW_WIDTH / 2, cy = WINDOW_HEIGHT / 2 - 10;
    static const int ox[4] = { 0, 70, 0, -70 }, oy[4] = { -70, 0, 70, 0 };
    static const char *key[4] = { "Up", "Right", "Down", "Left" };
    SetBkMode(hdc, TRANSPARENT);
    for (int k = 0; k < 4; k++) {
        RECT r = { cx + ox[k] - 52, cy + oy[k] - 20, cx + ox[k] + 52, cy + oy[k] + 20 };
        FillRectAlpha(hdc, r.left, r.top, 104, 40, RGB(18, 22, 30), 190);
        char line[48];
        if (k < n) snprintf(line, sizeof(line), "%s x%d", player_inventory[idx[k]].name, player_inventory[idx[k]].quantity);
        else snprintf(line, sizeof(line), "(empty)");
        SetTextColor(hdc, k < n ? RGB(240, 230, 190) : RGB(120, 120, 130));
        RECT t1 = { r.left, r.top + 2, r.right, r.top + 20 }, t2 = { r.left, r.top + 20, r.right, r.bottom };
        DrawText(hdc, line, -1, &t1, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SetTextColor(hdc, RGB(150, 190, 230)); DrawText(hdc, key[k], -1, &t2, DT_CENTER | DT_SINGLELINE);
    }
    RECT mid = { cx - 60, cy - 10, cx + 60, cy + 10 };
    SetTextColor(hdc, build_mode ? RGB(150, 240, 160) : RGB(200, 200, 210));
    DrawText(hdc, build_mode ? "A: leave build mode" : "A: build mode", -1, &mid, DT_CENTER | DT_SINGLELINE);
}
