#include "game.h"
#include "worldlife.h"
#include "hero_sprites.h"

static void PenLine(HDC hdc, int w, COLORREF c, int x1, int y1, int x2, int y2);

// The hero's facing as one of 8 screen directions: 0 S (toward you), 1 SW, 2 W,
// 3 NW, 4 N (away), 5 NE, 6 E, 7 SE. Same screen vector the slash uses.
int HeroDir8(void) {
    fx vx = facing_x - facing_y, vy = (facing_x + facing_y) / 2;
    int i = FxFloor(FxDiv(FxAtan2(vx, vy), FX(0.785398)) + FX(0.5));
    static const int from_octant[9] = { 4, 3, 2, 1, 0, 7, 6, 5, 4 };
    if (i < -4) i = -4;
    if (i > 4) i = 4;
    return from_octant[i + 4];
}
static void Dir8Vec(int d, fx *vx, fx *vy) { fx a = -d * FX(0.785398); *vx = FxSin(a); *vy = FxCos(a); }

// Hand-drawn hero sprites: sprites/hero_<dir>.bmp, magenta = see-through.
// A missing east-side picture is mirrored from its west-side twin.
static HBITMAP hero_spr[8]; static int hero_spr_w[8], hero_spr_h[8], hero_spr_loaded;
static HBITMAP MirrorBitmap(HBITMAP src, int w, int h) {
    HDC screen = GetDC(NULL), s = CreateCompatibleDC(screen), d = CreateCompatibleDC(screen);
    HBITMAP out = CreateCompatibleBitmap(screen, w, h); ReleaseDC(NULL, screen);
    HGDIOBJ os = SelectObject(s, src), od = SelectObject(d, out);
    StretchBlt(d, w - 1, 0, -w, h, s, 0, 0, w, h, SRCCOPY);
    SelectObject(s, os); SelectObject(d, od); DeleteDC(s); DeleteDC(d);
    return out;
}
static void LoadHeroSprites(void) {
    static const char *names[8] = { "s", "sw", "w", "nw", "n", "ne", "e", "se" };
    hero_spr_loaded = 1;
    for (int d = 0; d < 8; d++) {
        char path[64]; snprintf(path, sizeof path, "sprites/hero_%s.bmp", names[d]);
        hero_spr[d] = (HBITMAP)LoadImageA(NULL, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
        if (hero_spr[d]) { BITMAP bm; GetObject(hero_spr[d], sizeof bm, &bm); hero_spr_w[d] = bm.bmWidth; hero_spr_h[d] = bm.bmHeight; }
    }
    static const int twin[3][2] = { { 1, 7 }, { 2, 6 }, { 3, 5 } };
    for (int k = 0; k < 3; k++) for (int j = 0; j < 2; j++) {
        int have = twin[k][j], miss = twin[k][1 - j];
        if (hero_spr[have] && !hero_spr[miss]) {
            hero_spr[miss] = MirrorBitmap(hero_spr[have], hero_spr_w[have], hero_spr_h[have]);
            hero_spr_w[miss] = hero_spr_w[have]; hero_spr_h[miss] = hero_spr_h[have];
        }
    }
}
// Built-in class sprites (hero_sprites.c, from tools/hero_sprites.py): little
// flat-shaded 3D figures, 4bpp. Only the hero's own class and sex are live, unpacked
// through a 16-colour CLUT into one small atlas of 8 facings x 3 steps (the east
// side mirrored), like keeping just the hero's VDP1 patterns in VRAM. It is rebuilt
// only when the class, sex, a colour or the look changes.
static COLORREF ShadePct(COLORREF c, int pct) { return RGB(GetRValue(c) * pct / 100, GetGValue(c) * pct / 100, GetBValue(c) * pct / 100); }
#define HERO_ATLAS_W (HERO_SPR_W * 8 * HERO_SPR_STEPS)
static int DrawClassSprite(HDC hdc, int sx, int sy, fx scale, int dir, int moving, COLORREF cloth, COLORREF hat, COLORREF trim) {
    static HDC atlas; static uint32_t *apx; static uint32_t had[8];
    if (!atlas) {
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), HERO_ATLAS_W, -HERO_SPR_H, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
        HBITMAP bm = CreateDIBSection(hdc, &bi, DIB_RGB_COLORS, (void **)&apx, NULL, 0);
        if (!bm || !apx) { if (bm) DeleteObject(bm); apx = NULL; return 0; }
        atlas = CreateCompatibleDC(hdc); SelectObject(atlas, bm);
    }
    int cls = (int)selected_class % HERO_SPR_CLASSES, sex = hero_sex ? 1 : 0;
    COLORREF skin = selected_race == RACE_DWARF ? RGB(225, 180, 145) : RGB(235, 200, 165);
    if (trim == CLOTH_UNKNOWN) trim = hat; // no trim: edges take the hat / hood colour
    uint32_t key[8] = { 1u + (uint32_t)(cls | sex << 4 | look_natural << 5 | pal_world << 6), cloth, hat, trim, HeroHairColor(), HeroEyeColor(), skin, 0 };
    if (memcmp(key, had, sizeof key)) {
        COLORREF hair = HeroHairColor(), c[16] = { 0, RGB(24, 20, 22), ShadePct(skin, 82), skin, ShadePct(hair, 70), hair,
            ShadePct(cloth, 70), cloth, RGB(GetRValue(cloth) + (255 - GetRValue(cloth)) / 5, GetGValue(cloth) + (255 - GetGValue(cloth)) / 5, GetBValue(cloth) + (255 - GetBValue(cloth)) / 5),
            ShadePct(hat, 72), hat, trim, RGB(104, 108, 120), RGB(176, 182, 192), RGB(104, 72, 46), HeroEyeColor() };
        uint32_t lut[16] = { 0 };
        int tone = pal_tone; pal_tone = PT_FIGURE;
        for (int i = 1; i < 16; i++) { COLORREF p = PalColor(c[i]); lut[i] = 0xFF000000u | (uint32_t)GetRValue(p) << 16 | (uint32_t)GetGValue(p) << 8 | GetBValue(p); }
        pal_tone = tone;
        for (int f8 = 0; f8 < 8; f8++) for (int st = 0; st < HERO_SPR_STEPS; st++) {
            int src = f8 <= 4 ? f8 : 8 - f8, mirror = f8 > 4;
            const uint8_t *px = hero_sprites[cls][sex][src][st];
            uint32_t *dst = apx + (f8 * HERO_SPR_STEPS + st) * HERO_SPR_W;
            for (int y = 0; y < HERO_SPR_H; y++) for (int x = 0; x < HERO_SPR_W; x++) {
                int n = y * HERO_SPR_W + x, v = px[n >> 1] >> (n & 1 ? 0 : 4) & 15;
                dst[y * HERO_ATLAS_W + (mirror ? HERO_SPR_W - 1 - x : x)] = lut[v];
            }
        }
        memcpy(had, key, sizeof key);
    }
    static const int walk[4] = { 1, 0, 2, 0 };
    int st = moving ? walk[GetTickCount() / 120 % 4] : 0;
    int dw = FxTrunc(HERO_SPR_W * scale), dh = FxTrunc(HERO_SPR_H * scale);
    int x = sx - FxTrunc(HERO_SPR_FOOT_X * scale), y = sy + FxTrunc(18 * scale) - FxTrunc(HERO_SPR_FOOT_Y * scale);
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    AlphaBlend(hdc, x, y, dw, dh, atlas, (dir * HERO_SPR_STEPS + st) * HERO_SPR_W, 0, HERO_SPR_W, HERO_SPR_H, bf);
    return 1;
}
// Worn cloaks and brimmed hats go over the sprite as flat panels, like the drawn hero's.
static void DrawSpriteWorn(HDC hdc, int sx, int sy, fx scale, int back, const char *cloak, const char *head_wear, COLORREF hat) {
#define WS(v) (FxTrunc((v) * scale))
    if (cloak) {
        COLORREF cc = ClothingColor(cloak);
        HBRUSH cb = CreateSolidBrush(cc); HPEN cp = CreatePen(PS_SOLID, 1, RGB(GetRValue(cc) * 3 / 4, GetGValue(cc) * 3 / 4, GetBValue(cc) * 3 / 4));
        HGDIOBJ ob = SelectObject(hdc, cb), op = SelectObject(hdc, cp);
        if (back) { POINT bk[] = { {sx - WS(5), sy + WS(7)}, {sx + WS(5), sy + WS(7)}, {sx + WS(7), sy + WS(18)}, {sx - WS(7), sy + WS(18)} }; Polygon(hdc, bk, 4); }
        else for (int side = -1; side <= 1; side += 2) { // open at the front
            POINT panel[] = { {sx + side * WS(6), sy + WS(7)}, {sx + side * WS(4), sy + WS(8)}, {sx + side * WS(5), sy + WS(18)}, {sx + side * WS(8), sy + WS(19)} };
            Polygon(hdc, panel, 4);
        }
        SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(cb); DeleteObject(cp);
    }
    if (head_wear && (strcmp(head_wear, "Straw Hat") == 0 || strcmp(head_wear, "Feathered Hat") == 0)) {
        HBRUSH hb = CreateSolidBrush(hat); HPEN hp = CreatePen(PS_SOLID, 1, RGB(GetRValue(hat) * 11 / 20, GetGValue(hat) * 11 / 20, GetBValue(hat) * 11 / 20));
        HGDIOBJ ob = SelectObject(hdc, hb), op = SelectObject(hdc, hp);
        POINT brim[] = { {sx - WS(13), sy - WS(1)}, {sx, sy - WS(5)}, {sx + WS(13), sy - WS(1)}, {sx, sy + WS(3)} };
        Polygon(hdc, brim, 4);
        POINT crown[] = { {sx - WS(6), sy - WS(2)}, {sx - WS(5), sy - WS(8)}, {sx + WS(5), sy - WS(8)}, {sx + WS(6), sy - WS(2)} };
        Polygon(hdc, crown, 4);
        if (head_wear[0] == 'F') PenLine(hdc, 2, RGB(200, 40, 40), sx + WS(3), sy - WS(6), sx + WS(10), sy - WS(16));
        SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(hb); DeleteObject(hp);
    }
#undef WS
}
// Beards and elf ears go over the sprite, so they need no frames of their own.
static void DrawSpriteHeadExtras(HDC hdc, int sx, int sy, fx scale, int side, int profile, int back) {
    if (hero_beard > 0 && !back) {
        HBRUSH b = CreateSolidBrush(HeroHairColor()); HGDIOBJ ob = SelectObject(hdc, b), op = SelectObject(hdc, GetStockObject(NULL_PEN));
        int bx = sx + side * FxTrunc((profile ? 5 : 2) * scale), top = sy + FxTrunc(8 * scale);
        POINT beard[] = { { bx - FxTrunc(4 * scale), top }, { bx + FxTrunc(4 * scale), top }, { bx + side * FxTrunc(2 * scale), top + FxTrunc((hero_beard == 2 ? 11 : 6) * scale) } };
        Polygon(hdc, beard, 3); SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(b);
    }
    if (selected_race == RACE_ELF && selected_class != CLASS_KNIGHT) {
        int w = scale >= FX(1.5) ? 2 : 1, ey = sy + FxTrunc(3 * scale);
        for (int s = -1; s <= 1; s += 2) {
            if (profile && s == side) continue; // the far ear is behind the head
            PenLine(hdc, w, RGB(235, 200, 165), sx + s * FxTrunc(7 * scale), ey, sx + s * FxTrunc(10 * scale), ey - FxTrunc(4 * scale));
        }
    }
}

// Draws the sprite for this direction with the feet on the shadow; 0 if there is none.
static int DrawHeroSprite(HDC hdc, int sx, int sy, fx scale, int dir) {
    if (!hero_spr_loaded) LoadHeroSprites();
    if (!hero_spr[dir] || hero_spr_h[dir] <= 0) return 0;
    int h = FxTrunc(36 * scale), w = hero_spr_w[dir] * h / hero_spr_h[dir];
    HDC m = CreateCompatibleDC(hdc); HGDIOBJ om = SelectObject(m, hero_spr[dir]);
    TransparentBlt(hdc, sx - w / 2, sy + FxTrunc(21 * scale) - h, w, h, m, 0, 0, hero_spr_w[dir], hero_spr_h[dir], RGB(255, 0, 255));
    SelectObject(m, om); DeleteDC(m);
    return 1;
}

void DrawHeroAssetEx(HDC hdc, int render_x, int render_y, fx override_scale) {
    int sx = render_x; int sy = render_y;
    fx scale = override_scale;
    
    if (override_scale == FxI(1)) {
        if (selected_race == RACE_ELF) scale = FX(1.15);
        else if (selected_race == RACE_HUMAN) scale = FxI(1);
        else if (selected_race == RACE_DWARF) scale = FX(0.80);
        else if (selected_race == RACE_HALFLING) scale = FX(0.70);
        else if (selected_race == RACE_GNOME) scale = FX(0.58);
    }

    int bob = (is_running && override_scale == FxI(1)) ? FxTrunc(FxMul(FxSinTurn(FxTurn64(((int64_t)FxBits(run_bob) * FX(1.2)) >> 16)), FX(1.5))) : 0; sy += bob;
    
    HGDIOBJ old = GetCurrentObject(hdc, OBJ_BRUSH);
    { fx ox, oy; SunShadowOffset(&ox, &oy); // a soft pool under the feet, leaning a little away from the sun or moon
      int fy = sy + FxTrunc(18 * scale), rx = FxTrunc(10 * scale) + FxTrunc(FxAbs(ox) * 5), ry = FxTrunc(4 * scale) + 1;
      DrawSoftShadow(hdc, sx + FxTrunc(ox * 4), fy + FxTrunc(oy * 2), rx, ry, 160); }

    // Menus and portraits show the hero facing you; in play the 8-way facing.
    int dir = override_scale == FxI(1) ? HeroDir8() : 0;
    int back = dir >= 3 && dir <= 5, side = (dir >= 1 && dir <= 3) ? -1 : dir >= 5 ? 1 : 0, profile = dir == 2 || dir == 6;
    int bl = side < 0 || (side == 0 && back); // weapon/bow held on the left of the picture
    fx wvx, wvy; Dir8Vec(dir, &wvx, &wvy);
    int spr = DrawHeroSprite(hdc, sx, sy, scale, dir);

    COLORREF body_color = RGB(245, 225, 195);
    COLORREF hat_color  = RGB(55, 185, 90);

    body_color = (COLORREF)hero_class_colours[selected_class % HERO_SPR_CLASSES][0];
    hat_color = (COLORREF)hero_class_colours[selected_class % HERO_SPR_CLASSES][1];
    if (hero_cloth > 0) { // clothes colour picked on the start screen; the hood a shade darker
        body_color = HeroClothColor(body_color);
        hat_color = RGB(GetRValue(body_color) * 3 / 4, GetGValue(body_color) * 3 / 4, GetBValue(body_color) * 3 / 4);
    }
    COLORREF trim = HeroTrimColor();
    int trim_w = scale >= FX(1.5) ? 2 : 1;
    // Worn clothes replace the class colours; a Cloth Hood hides the face like the necromancer's.
    const char *head_wear = WornItem("Head"), *clothes = WornItem("Clothes"), *cloak = WornItem("Cloak");
    int hooded = head_wear ? strcmp(head_wear, "Cloth Hood") == 0 : selected_class == CLASS_NECROMANCER;
    if (clothes) body_color = ClothingColor(clothes);
    if (head_wear) hat_color = ClothingColor(head_wear);
    if (!spr && DrawClassSprite(hdc, sx, sy, scale, dir, is_running && override_scale == FxI(1), body_color, hat_color, trim)) {
        spr = 1; DrawSpriteHeadExtras(hdc, sx, sy, scale, side, profile, back);
        DrawSpriteWorn(hdc, sx, sy, scale, back, cloak, head_wear, hat_color);
    }

    if (!spr) {
    HBRUSH body_b = CreateSolidBrush(body_color); HGDIOBJ prev_body = SelectObject(hdc, body_b);
    POINT body[] = {
        {sx - FxTrunc(4 * scale), sy + FxTrunc(3 * scale)}, 
        {sx + FxTrunc(4 * scale), sy + FxTrunc(3 * scale)}, 
        {sx + FxTrunc(6 * scale), sy + FxTrunc(20 * scale)}, 
        {sx - FxTrunc(6 * scale), sy + FxTrunc(20 * scale)}
    }; 
    if (hero_sex) { // bust, waist and hips, a touch more shapely
        POINT fb[] = { {sx - FxTrunc(4 * scale), sy + FxTrunc(3 * scale)}, {sx + FxTrunc(4 * scale), sy + FxTrunc(3 * scale)}, {sx + FxTrunc(5 * scale), sy + FxTrunc(8 * scale)},
                       {sx + FxTrunc(3 * scale), sy + FxTrunc(13 * scale)}, {sx + FxTrunc(7 * scale), sy + FxTrunc(20 * scale)}, {sx - FxTrunc(7 * scale), sy + FxTrunc(20 * scale)},
                       {sx - FxTrunc(3 * scale), sy + FxTrunc(13 * scale)}, {sx - FxTrunc(5 * scale), sy + FxTrunc(8 * scale)} };
        Polygon(hdc, fb, 8);
    } else Polygon(hdc, body, 4);
    SelectObject(hdc, prev_body); DeleteObject(body_b);
    if (trim != CLOTH_UNKNOWN) { // trim: hem, belt and a V collar in the second colour
        int hw = hero_sex ? 7 : 6;
        PenLine(hdc, trim_w, trim, sx - FxTrunc((hw - 1) * scale), sy + FxTrunc(19 * scale), sx + FxTrunc((hw - 1) * scale), sy + FxTrunc(19 * scale));
        PenLine(hdc, trim_w, trim, sx - FxTrunc(4 * scale), sy + FxTrunc(13 * scale), sx + FxTrunc(4 * scale), sy + FxTrunc(13 * scale));
        if (!back) { // the V collar is on the front
            int cx = sx + side * FxTrunc((profile ? 3 : 2) * scale);
            PenLine(hdc, trim_w, trim, cx - FxTrunc(4 * scale), sy + FxTrunc(6 * scale), cx, sy + FxTrunc(10 * scale));
            PenLine(hdc, trim_w, trim, cx, sy + FxTrunc(10 * scale), cx + FxTrunc(4 * scale), sy + FxTrunc(6 * scale));
        }
    }
    if (cloak) { // two panels hanging from the shoulders, open at the front
        COLORREF cc = ClothingColor(cloak);
        HBRUSH cb = CreateSolidBrush(cc); HPEN cp = CreatePen(PS_SOLID, 1, RGB(GetRValue(cc) * 3 / 4, GetGValue(cc) * 3 / 4, GetBValue(cc) * 3 / 4));
        HGDIOBJ pcb = SelectObject(hdc, cb), pcp = SelectObject(hdc, cp);
        for (int side = -1; side <= 1; side += 2) {
            POINT panel[] = { {sx + side * FxTrunc(6 * scale), sy + FxTrunc(3 * scale)}, {sx + side * FxTrunc(2 * scale), sy + FxTrunc(4 * scale)},
                              {sx + side * FxTrunc(4 * scale), sy + FxTrunc(20 * scale)}, {sx + side * FxTrunc(8 * scale), sy + FxTrunc(22 * scale)} };
            Polygon(hdc, panel, 4);
        }
        SelectObject(hdc, pcp); SelectObject(hdc, pcb); DeleteObject(cb); DeleteObject(cp);
    }

    if (hero_beard > 0 && !back) {
        HBRUSH beard_b = CreateSolidBrush(HeroHairColor()); HGDIOBJ prev_beard = SelectObject(hdc, beard_b);
        int bx = sx + side * FxTrunc((profile ? 4 : 2) * scale), bw = profile ? 4 : 6;
        POINT beard[] = {
            {bx - FxTrunc(bw * scale), sy + FxTrunc(6 * scale)},
            {bx + FxTrunc(bw * scale), sy + FxTrunc(6 * scale)},
            {bx + side * FxTrunc(2 * scale), sy + FxTrunc((hero_beard == 2 ? 18 : 12) * scale)}
        };
        Polygon(hdc, beard, 3); SelectObject(hdc, prev_beard); DeleteObject(beard_b);
    }

    if (selected_race == RACE_ELF) {
        HPEN ear_p = CreatePen(PS_SOLID, 1, RGB(245, 210, 170)); HGDIOBJ prev_ear_p = SelectObject(hdc, ear_p);
        MoveToEx(hdc, sx - FxTrunc(6 * scale), sy - FxTrunc(3 * scale), NULL); LineTo(hdc, sx - FxTrunc(8 * scale), sy - FxTrunc(6 * scale));
        MoveToEx(hdc, sx + FxTrunc(6 * scale), sy - FxTrunc(3 * scale), NULL); LineTo(hdc, sx + FxTrunc(8 * scale), sy - FxTrunc(6 * scale));
        SelectObject(hdc, prev_ear_p); DeleteObject(ear_p);
    }

    }

    // The secondary bow is shown in hand only while it is being drawn.
    WeaponType shown_weapon = (is_charging_bow && bow_equipped) ? WEAPON_BOW : active_weapon;
    // At rest the blade points the way the hero faces; straight up/down it tilts off to one side.
    int hand_x = sx + FxTrunc(wvx * 7) + (side ? 0 : back ? -7 : 7), hand_y = sy + 11 + FxTrunc(wvy * 3);
    int tip_x = hand_x + FxTrunc(wvx * 12) + (side ? 0 : back ? -4 : 4), tip_y = hand_y + FxTrunc(wvy * 8);
    if (chop_frame > 0) { // felling a tree: lift the axe overhead, then bring it down into the trunk
        int t = CHOP_SWING - 1 - (chop_frame - 1) % CHOP_SWING, ts = wvx < FxI(0) ? -1 : 1, hx, hy;
        if (t < 7) { hx = ts * (10 - 2 * t); hy = 4 - 3 * t; }
        else if (t < 9) { hx = ts * (-4 + 10 * (t - 6)); hy = -17 + 12 * (t - 6); }
        else { hx = ts * 16; hy = 7; }
        int gx = sx + ts * 4, gy = sy + 10;
        HPEN p = CreatePen(PS_SOLID, 3, RGB(135, 95, 60)); HGDIOBJ prev_p = SelectObject(hdc, p);
        MoveToEx(hdc, gx, gy, NULL); LineTo(hdc, sx + hx, sy + hy);
        HBRUSH head = CreateSolidBrush(RGB(175, 180, 188)); HGDIOBJ prev_b = SelectObject(hdc, head);
        SelectObject(hdc, GetStockObject(BLACK_PEN));
        POINT blade[4] = { { sx + hx - ts, sy + hy - 4 }, { sx + hx + ts * 6, sy + hy - 7 }, { sx + hx + ts * 6, sy + hy + 5 }, { sx + hx - ts, sy + hy + 2 } }; // a wedge blade on the haft, not a disc
        Polygon(hdc, blade, 4);
        SelectObject(hdc, prev_b); SelectObject(hdc, prev_p); DeleteObject(head); DeleteObject(p);
    } else if (mine_frame > 0) { // pickaxe: haft raised high, then driven down; a curved two-point head
        int t = MINE_SWING - mine_frame, ts = wvx < FxI(0) ? -1 : 1, hx, hy;
        if (t < 5) { hx = ts * (6 - t); hy = 2 - 4 * t; } else { hx = ts * (2 + 4 * (t - 5)); hy = -18 + 6 * (t - 5); }
        int gx = sx + ts * 4, gy = sy + 10;
        HPEN p = CreatePen(PS_SOLID, 3, RGB(135, 95, 60)); HGDIOBJ prev_p = SelectObject(hdc, p);
        MoveToEx(hdc, gx, gy, NULL); LineTo(hdc, sx + hx, sy + hy);
        HPEN ip = CreatePen(PS_SOLID, 2, RGB(150, 155, 165)); SelectObject(hdc, ip);
        int dx = hy - (gy - sy), dy = (gx - sx) - hx, len = abs(dx) + abs(dy); if (len < 1) len = 1;
        int px = dx * 8 / len, py = dy * 8 / len; // head lies across the haft
        MoveToEx(hdc, sx + hx - px, sy + hy - py + 2, NULL); LineTo(hdc, sx + hx, sy + hy - 1); LineTo(hdc, sx + hx + px, sy + hy + py + 2);
        SelectObject(hdc, prev_p); DeleteObject(p); DeleteObject(ip);
    } else if (shown_weapon == WEAPON_SWORD) {
        HPEN p = CreatePen(PS_SOLID, 2, RGB(200, 210, 220)); HGDIOBJ prev_p = SelectObject(hdc, p);
        if (sword_swipe_frame > 0 && (ClassFamily(selected_class) == CF_SKULK || selected_class == CLASS_SAMURAI)) { // rogues, ninja and samurai stab at vital spots instead of hacking
            int len = melee_combo_step == 2 ? 30 : 22, bx = sx + FxTrunc(wvx * 4), by = sy + 9 + FxTrunc(wvy * 2);
            DrawIronSword(hdc, bx, by, bx + FxTrunc(FxMul(wvx, FX(1.3)) * len), by + FxTrunc(FxMul(wvy, FX(1.3)) * len / 2));
        } else if (sword_swipe_frame > 0) {
            DrawSlash(hdc, sx, sy);
        } else {
            DrawIronSword(hdc, hand_x, hand_y, hand_x + (tip_x - hand_x) * 3 / 2, hand_y + (tip_y - hand_y) * 3 / 2);
        }
        SelectObject(hdc, prev_p); DeleteObject(p);
    } else if (shown_weapon == WEAPON_AXE) {
        HPEN p = CreatePen(PS_SOLID, 2, RGB(135, 95, 60)); HGDIOBJ prev_p = SelectObject(hdc, p);
        if (sword_swipe_frame > 0) {
            DrawSlash(hdc, sx, sy);
        } else { MoveToEx(hdc, hand_x, hand_y, NULL); LineTo(hdc, (hand_x + tip_x * 3) / 4, (hand_y + tip_y * 3) / 4); }
        SelectObject(hdc, prev_p); DeleteObject(p);
    } else if (shown_weapon == WEAPON_SPEAR) {
        // Iso screen direction of the facing; the thrust pushes the spear out.
        fx spx = FxMul(wvx, FX(1.3)), spy = FxMul(wvy, FX(1.3));
        int len = sword_swipe_frame > 0 ? (melee_combo_step == 2 ? 44 : 32) : 20;
        int bx = sx - FxTrunc(spx * 6), by = sy + 8 - FxTrunc(spy * 3);
        int tx = bx + FxTrunc(spx * len), ty = by + FxTrunc(spy * len / 2);
        HPEN shaft = CreatePen(PS_SOLID, 2, RGB(150, 110, 70)); HGDIOBJ prev_p = SelectObject(hdc, shaft);
        MoveToEx(hdc, bx, by, NULL); LineTo(hdc, tx, ty);
        HPEN tip = CreatePen(PS_SOLID, 3, RGB(210, 215, 225)); SelectObject(hdc, tip);
        MoveToEx(hdc, tx, ty, NULL); LineTo(hdc, tx + FxTrunc(spx * 5), ty + FxTrunc(spy * 3));
        SelectObject(hdc, prev_p); DeleteObject(shaft); DeleteObject(tip);
    } else {
        HPEN wood_pen = CreatePen(PS_SOLID, 2, RGB(235, 175, 45)); HGDIOBJ prev_wood_p = SelectObject(hdc, wood_pen);
        HPEN string_pen = CreatePen(PS_SOLID, 1, RGB(15, 18, 24)); 
        if (bl) { 
            Arc(hdc, sx + 4, sy + 4, sx + 16, sy + 20, sx + 10, sy + 20, sx + 10, sy + 4); 
            SelectObject(hdc, string_pen); MoveToEx(hdc, sx + 10, sy + 4, NULL); LineTo(hdc, sx + 10, sy + 20);
        } else { 
            Arc(hdc, sx - 16, sy + 4, sx - 4, sy + 20, sx - 10, sy + 4, sx - 10, sy + 20); 
            SelectObject(hdc, string_pen); MoveToEx(hdc, sx - 10, sy + 4, NULL); LineTo(hdc, sx - 10, sy + 20);
        }
        SelectObject(hdc, prev_wood_p); DeleteObject(wood_pen); DeleteObject(string_pen);

        // When bow is charging (drawn), display nocked arrow ready on the bow
        if (is_charging_bow) {
            HPEN arrow_pen = CreatePen(PS_SOLID, 1, RGB(220, 225, 235)); HGDIOBJ prev_arrow_p = SelectObject(hdc, arrow_pen);
            if (bl) { 
                MoveToEx(hdc, sx + 4, sy + 12, NULL); LineTo(hdc, sx + 16, sy + 12); 
            } else { 
                MoveToEx(hdc, sx - 16, sy + 12, NULL); LineTo(hdc, sx - 4, sy + 12); 
            }
            SelectObject(hdc, prev_arrow_p); DeleteObject(arrow_pen);
        }
    }
    
    if (!spr) {
    int body_sy = sy; sy -= FxTrunc((HeroBracing() ? 1 : 3) * scale); // the head sits up on a neck, not sunk into the shoulders
    if (selected_race == RACE_GNOME && !head_wear) {
        HBRUSH gnome_hat = CreateSolidBrush(RGB(220, 40, 40)); HGDIOBJ prev_hat = SelectObject(hdc, gnome_hat);
        POINT cap[] = {{sx, sy - FxTrunc(32 * scale)}, {sx + FxTrunc(7 * scale), sy + FxTrunc(4 * scale)}, {sx - FxTrunc(7 * scale), sy + FxTrunc(4 * scale)}};
        Polygon(hdc, cap, 3); SelectObject(hdc, prev_hat); DeleteObject(gnome_hat);
    } else if (hooded) {
#define HS(v) (FxTrunc((v) * scale))
        // Cloth hood: a soft cowl that falls onto the shoulders, the face lost
        // in shadow inside it. Elf ears and dwarf beards still poke out.
        HBRUSH hood = CreateSolidBrush(hat_color); HPEN fold = CreatePen(PS_SOLID, 1, RGB(48, 40, 56));
        HGDIOBJ prev_hood = SelectObject(hdc, hood), prev_fold = SelectObject(hdc, fold);
        // A slim cowl with a peak that falls back behind the head, close round the face.
        POINT cowl[] = { {sx - side * HS(3), sy - HS(17)}, {sx + HS(4), sy - HS(12)}, {sx + HS(7), sy - HS(6)}, {sx + HS(7), sy + HS(2)}, {sx + HS(8), sy + HS(9)},
                         {sx + HS(5), sy + HS(12)}, {sx - HS(5), sy + HS(12)}, {sx - HS(8), sy + HS(9)}, {sx - HS(7), sy + HS(2)}, {sx - HS(7), sy - HS(6)}, {sx - HS(4), sy - HS(12)} };
        Polygon(hdc, cowl, 11);
        MoveToEx(hdc, sx - HS(6), sy + HS(10), NULL); LineTo(hdc, sx - HS(3), sy + HS(5)); // drape folds
        MoveToEx(hdc, sx + HS(6), sy + HS(10), NULL); LineTo(hdc, sx + HS(3), sy + HS(5));
        HBRUSH shade = CreateSolidBrush(RGB(5, 4, 7)); SelectObject(hdc, shade); SelectObject(hdc, GetStockObject(NULL_PEN));
        int hx = sx; sx += side * HS(profile ? 4 : 2); // the face opening turns with the hero
        if (!back) {
        Ellipse(hdc, sx - HS(4), sy - HS(5), sx + HS(4), sy + HS(6));
        HBRUSH chin = CreateSolidBrush(selected_race == RACE_DWARF ? RGB(225, 180, 145) : RGB(235, 200, 165)); // the chin catches the light under the hood
        SelectObject(hdc, chin); Ellipse(hdc, sx - HS(2), sy + HS(1), sx + HS(2) + 1, sy + HS(5));
        COLORREF ec = HeroEyeColor(), glow = RGB((GetRValue(ec) + 255) / 2, (GetGValue(ec) + 255) / 2, (GetBValue(ec) + 255) / 2);
        HBRUSH halo = CreateSolidBrush(RGB(GetRValue(ec) / 2, GetGValue(ec) / 2, GetBValue(ec) / 2)), eyes = CreateSolidBrush(glow);
        int ew = scale >= FX(1.5) ? 2 : 1, ey = sy - HS(1);
        for (int eside = -1; eside <= 1; eside += 2) { // two glowing points in the shadow, one in profile
            if (profile && eside != side) continue;
            int ex = sx + eside * HS(2);
            SelectObject(hdc, halo); Ellipse(hdc, ex - ew - 1, ey - ew - 1, ex + ew + 2, ey + ew + 2);
            SelectObject(hdc, eyes);
            if (HeroBracing()) { RECT shut = { ex - ew, ey, ex + ew + 1, ey + 1 }; FillRect(hdc, &shut, eyes); } // eyes screwed shut
            else Ellipse(hdc, ex - ew + 1, ey - ew + 1, ex + ew, ey + ew);
        }
        if (trim != CLOTH_UNKNOWN) { // trimmed edge round the face opening
            HPEN tp = CreatePen(PS_SOLID, trim_w, trim); SelectObject(hdc, tp); SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Ellipse(hdc, sx - HS(5), sy - HS(6), sx + HS(5), sy + HS(7));
            SelectObject(hdc, prev_fold); DeleteObject(tp);
        }
        DeleteObject(chin); DeleteObject(halo); DeleteObject(eyes);
        }
        sx = hx;
        SelectObject(hdc, prev_fold); SelectObject(hdc, prev_hood); DeleteObject(fold); DeleteObject(hood); DeleteObject(shade);
        if (selected_race == RACE_ELF) {
            HPEN ear_p = CreatePen(PS_SOLID, 2, RGB(245, 210, 170)); HGDIOBJ prev_ear_p = SelectObject(hdc, ear_p);
            MoveToEx(hdc, sx - HS(7), sy, NULL); LineTo(hdc, sx - HS(9), sy - HS(4));
            MoveToEx(hdc, sx + HS(7), sy, NULL); LineTo(hdc, sx + HS(9), sy - HS(4));
            SelectObject(hdc, prev_ear_p); DeleteObject(ear_p);
        }
        if (hero_beard > 0 && !back) {
            HBRUSH beard_b = CreateSolidBrush(HeroHairColor()); HGDIOBJ prev_beard = SelectObject(hdc, beard_b);
            int bx = sx + side * HS(profile ? 4 : 2);
            POINT beard[] = { {bx - HS(4), sy + HS(4)}, {bx + HS(4), sy + HS(4)}, {bx + side * HS(2), sy + HS(hero_beard == 2 ? 17 : 11)} };
            Polygon(hdc, beard, 3); SelectObject(hdc, prev_beard); DeleteObject(beard_b);
        }
#undef HS
    } else {
        HBRUSH hat_b = CreateSolidBrush(hat_color); HGDIOBJ prev_hat = SelectObject(hdc, hat_b);
        POINT hat[] = {{sx, sy - FxTrunc(14 * scale)}, {sx + FxTrunc(7 * scale), sy + FxTrunc(2 * scale)}, {sx, sy + FxTrunc(3 * scale)}, {sx - FxTrunc(7 * scale), sy + FxTrunc(2 * scale)}}; // stops above the eyes
        Polygon(hdc, hat, 4); SelectObject(hdc, prev_hat); DeleteObject(hat_b);
        COLORREF band = RGB(GetRValue(hat_color) * 11 / 20, GetGValue(hat_color) * 11 / 20, GetBValue(hat_color) * 11 / 20); // a soft dark edge, not a black outline
        PenLine(hdc, 1, band, hat[3].x, hat[3].y, hat[2].x, hat[2].y); PenLine(hdc, 1, band, hat[2].x, hat[2].y, hat[1].x, hat[1].y);
        if (head_wear && (strcmp(head_wear, "Straw Hat") == 0 || strcmp(head_wear, "Feathered Hat") == 0)) {
            HBRUSH brim_b = CreateSolidBrush(hat_color); HGDIOBJ pbb = SelectObject(hdc, brim_b);
            POINT brim[] = { {sx - FxTrunc(15 * scale), sy + FxTrunc(1 * scale)}, {sx, sy - FxTrunc(3 * scale)}, {sx + FxTrunc(15 * scale), sy + FxTrunc(1 * scale)}, {sx, sy + FxTrunc(3 * scale)} };
            Polygon(hdc, brim, 4); SelectObject(hdc, pbb); DeleteObject(brim_b);
            COLORREF band = RGB(GetRValue(hat_color) * 11 / 20, GetGValue(hat_color) * 11 / 20, GetBValue(hat_color) * 11 / 20);
            PenLine(hdc, 1, band, brim[0].x, brim[0].y, brim[3].x, brim[3].y); PenLine(hdc, 1, band, brim[3].x, brim[3].y, brim[2].x, brim[2].y);
            if (head_wear[0] == 'F') {
                HPEN fp = CreatePen(PS_SOLID, 2, RGB(200, 40, 40)); HGDIOBJ pfp = SelectObject(hdc, fp);
                MoveToEx(hdc, sx + FxTrunc(3 * scale), sy - FxTrunc(6 * scale), NULL); LineTo(hdc, sx + FxTrunc(10 * scale), sy - FxTrunc(18 * scale));
                SelectObject(hdc, pfp); DeleteObject(fp);
            }
        }
    }

    if (!hooded) { // hair under the hat and eye dots; the hood hides both
        HBRUSH hair_b = CreateSolidBrush(HeroHairColor());
        HGDIOBJ prev_hb = SelectObject(hdc, hair_b), prev_hp = SelectObject(hdc, GetStockObject(NULL_PEN));
        int hair_len = hero_sex ? 15 : 9;
        POINT hl[] = { {sx - FxTrunc(7 * scale), sy + FxTrunc(4 * scale)}, {sx - FxTrunc(4 * scale), sy + FxTrunc(6 * scale)}, {sx - FxTrunc(6 * scale), sy + FxTrunc(hair_len * scale)} };
        POINT hr[] = { {sx + FxTrunc(7 * scale), sy + FxTrunc(4 * scale)}, {sx + FxTrunc(4 * scale), sy + FxTrunc(6 * scale)}, {sx + FxTrunc(6 * scale), sy + FxTrunc(hair_len * scale)} };
        if (side >= 0 || !profile) Polygon(hdc, hl, 3); // in profile only the far lock shows
        if (side <= 0 || !profile) Polygon(hdc, hr, 3);
        HBRUSH eye_b = CreateSolidBrush(HeroEyeColor()); SelectObject(hdc, eye_b);
        int ew = scale >= FX(1.5) ? 2 : 1, ey = sy + FxTrunc(3 * scale);
        if (back) { // the back of the head: hair, no face
            SelectObject(hdc, hair_b);
            Ellipse(hdc, sx - FxTrunc(5 * scale), sy + FxTrunc(1 * scale), sx + FxTrunc(5 * scale), sy + FxTrunc((hair_len - 1) * scale));
        } else {
            int fc = sx + side * FxTrunc((profile ? 3 : 2) * scale); // the face slides toward the way the hero looks
            HBRUSH skin = CreateSolidBrush(selected_race == RACE_DWARF ? RGB(225, 180, 145) : RGB(235, 200, 165)); SelectObject(hdc, skin);
            int fw = 4;
            Ellipse(hdc, fc - FxTrunc(fw * scale), sy, fc + FxTrunc(fw * scale) + 1, sy + FxTrunc(9 * scale));
            SelectObject(hdc, eye_b); DeleteObject(skin);
            for (int eside = -1; eside <= 1; eside += 2) {
                if (profile && eside != side) continue;
                int ex = fc + eside * FxTrunc((profile ? 2 : 2) * scale);
                RECT er = { ex - ew + 1, ey - ew + 1, ex + ew + 1, ey + ew + 1 };
                if (HeroBracing()) { er.left = ex - ew; er.right = ex + ew + 2; er.top = ey; er.bottom = ey + 1; } // eyes screwed shut
                FillRect(hdc, &er, eye_b);
            }
            if (profile) { // a nose past the eye
                HBRUSH nose = CreateSolidBrush(selected_race == RACE_DWARF ? RGB(225, 180, 145) : RGB(235, 200, 165)); SelectObject(hdc, nose);
                POINT n[] = { {sx + side * FxTrunc(6 * scale), sy + FxTrunc(3 * scale)}, {sx + side * FxTrunc(8 * scale), sy + FxTrunc(6 * scale)}, {sx + side * FxTrunc(6 * scale), sy + FxTrunc(7 * scale)} };
                Polygon(hdc, n, 3); SelectObject(hdc, eye_b); DeleteObject(nose);
            }
        }
        SelectObject(hdc, prev_hp); SelectObject(hdc, prev_hb); DeleteObject(hair_b); DeleteObject(eye_b);
    }
    sy = body_sy;
    }

    // Distinct charging ring on hero indicates bow is held and charging; projectile is only released post-release
    if (is_charging_bow && override_scale == FxI(1)) {
        int ring_r = 4 + FxTrunc(bow_charge_time * 12);
        HPEN chg_p = CreatePen(PS_SOLID, 2, RGB(255, 215, 0)); HGDIOBJ prev_chg_p = SelectObject(hdc, chg_p);
        HGDIOBJ null_b = GetStockObject(NULL_BRUSH); HGDIOBJ prev_null_b = SelectObject(hdc, null_b);
        Ellipse(hdc, sx - ring_r, sy - ring_r, sx + ring_r, sy + ring_r);
        SelectObject(hdc, prev_null_b);
        SelectObject(hdc, prev_chg_p);
        DeleteObject(chg_p);
    }

    SelectObject(hdc, old);
}

// Afloat: on open water outdoors, not walking a bridge deck.
int HeroAfloat(void) {
    int c = FxTrunc(player_x), r = FxTrunc(player_y);
    return !in_cave && inside_home < 0 && VISUAL_MAP[r][c] == 12 && !BridgeAt(c, r);
}

// A Horse carries the hero anywhere outdoors on dry land or a bridge.
int HeroMounted(void) {
    return HasInventoryItem("Horse") && !in_cave && inside_home < 0 && !HeroAfloat();
}

// The horse under a mounted hero: legs trotting, body, neck and head toward the side they face, tail behind.
static void DrawHeroHorse(HDC hdc, int sx, int sy) {
    int dir = facing_x < FxI(0) ? -1 : 1, trot = is_running ? ((GetTickCount() / 110) % 2 ? 3 : -3) : 0;
    HBRUSH b = CreateSolidBrush(RGB(120, 78, 45)); HPEN p = CreatePen(PS_SOLID, 3, RGB(85, 55, 32));
    HGDIOBJ ob = SelectObject(hdc, b), op = SelectObject(hdc, p);
    int lx[4] = { -14, -9, 9, 14 }; // under the belly, rooted inside the body
    HPEN lp = CreatePen(PS_SOLID, 4, RGB(100, 64, 38)); SelectObject(hdc, lp);
    for (int i = 0; i < 4; i++) { int t = (i & 1) ? trot : -trot; MoveToEx(hdc, sx + lx[i], sy - 13, NULL); LineTo(hdc, sx + lx[i] + t / 2, sy - 4); LineTo(hdc, sx + lx[i] + t, sy + 3); }
    SelectObject(hdc, p); DeleteObject(lp);
    MoveToEx(hdc, sx - dir * 21, sy - 15, NULL); LineTo(hdc, sx - dir * 27, sy - 2); // tail
    Ellipse(hdc, sx - 23, sy - 19, sx + 23, sy - 5); // body, longer than the rider is wide
    POINT neck[4] = { { sx + dir * 13, sy - 17 }, { sx + dir * 20, sy - 30 }, { sx + dir * 27, sy - 28 }, { sx + dir * 23, sy - 10 } };
    Polygon(hdc, neck, 4);
    POINT head[5] = { { sx + dir * 19, sy - 31 }, { sx + dir * 27, sy - 33 }, { sx + dir * 37, sy - 24 }, { sx + dir * 35, sy - 20 }, { sx + dir * 25, sy - 24 } };
    Polygon(hdc, head, 5); // long head, muzzle down
    HPEN mp = CreatePen(PS_SOLID, 3, RGB(45, 28, 18)); SelectObject(hdc, mp);
    MoveToEx(hdc, sx + dir * 12, sy - 18, NULL); LineTo(hdc, sx + dir * 20, sy - 31); // mane
    for (int i = 0; i < 4; i++) { int t = (i & 1) ? trot : -trot; MoveToEx(hdc, sx + lx[i] + t, sy + 2, NULL); LineTo(hdc, sx + lx[i] + t, sy + 4); } // hooves
    SelectObject(hdc, p); DeleteObject(mp);
    SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(b); DeleteObject(p);
}

// The Wood Cart: a plank bed on two wheels, its shaft reaching the hero's hands, loaded with what it hauls.
static void DrawHeroCart(HDC hdc, int cx, int cy, int hx, int hy) {
    HPEN shaft = CreatePen(PS_SOLID, 2, RGB(95, 62, 34)), edge = CreatePen(PS_SOLID, 1, RGB(40, 26, 14));
    HBRUSH bed = CreateSolidBrush(RGB(140, 96, 55)), wheel = CreateSolidBrush(RGB(70, 48, 28));
    HGDIOBJ op = SelectObject(hdc, shaft), ob = SelectObject(hdc, bed);
    int side = hx >= cx ? 1 : -1;
    MoveToEx(hdc, cx + side * 10, cy - 6, NULL); LineTo(hdc, hx, hy);
    SelectObject(hdc, edge);
    POINT box[4] = { { cx - 13, cy - 12 }, { cx + 13, cy - 12 }, { cx + 11, cy - 3 }, { cx - 11, cy - 3 } };
    Polygon(hdc, box, 4);
    MoveToEx(hdc, cx - 12, cy - 8, NULL); LineTo(hdc, cx + 12, cy - 8); // plank seam
    SelectObject(hdc, wheel);
    Ellipse(hdc, cx - 12, cy - 6, cx - 3, cy + 3); Ellipse(hdc, cx + 3, cy - 6, cx + 12, cy + 3);
    if (GetMaterialCount("Wood") > 0) {
        HBRUSH log = CreateSolidBrush(RGB(120, 80, 45)); SelectObject(hdc, log);
        for (int i = 0; i < 3; i++) Ellipse(hdc, cx - 10 + i * 6, cy - 17 + (i & 1), cx - 2 + i * 6, cy - 11 + (i & 1));
        SelectObject(hdc, wheel); DeleteObject(log);
    }
    if (GetMaterialCount("Stone") > 0) {
        HBRUSH rock = CreateSolidBrush(RGB(135, 135, 140)); SelectObject(hdc, rock);
        Ellipse(hdc, cx + 1, cy - 17, cx + 9, cy - 11); Ellipse(hdc, cx + 5, cy - 19, cx + 12, cy - 13);
        SelectObject(hdc, wheel); DeleteObject(rock);
    }
    SelectObject(hdc, op); SelectObject(hdc, ob);
    DeleteObject(shaft); DeleteObject(edge); DeleteObject(bed); DeleteObject(wheel);
}

void DrawHeroAsset(HDC hdc) {
    int sx, sy; GetIsoCoords(player_x, player_y, &sx, &sy);
    if (hero_hop_frame > 0) sy -= FxTrunc(HeroHopHeight()); // hop arc (double jump climbs higher)
    if ((int)(hero_ill_until - GetTickCount()) > 0) { // ill from a zombie bite: sickly bubbles rise
        HBRUSH ib = CreateSolidBrush(RGB(120, 165, 70)); HGDIOBJ oib = SelectObject(hdc, ib);
        int b = world_frame / 3 % 12;
        Ellipse(hdc, sx - 5, sy - 30 - b, sx - 2, sy - 27 - b); Ellipse(hdc, sx + 2, sy - 26 - (b + 6) % 12, sx + 5, sy - 23 - (b + 6) % 12);
        SelectObject(hdc, oib); DeleteObject(ib);
    }
    if (swing_frame > 0) { // swinging on the Climbing Gear: rise in an arc, the rope taut to the hook above
        sy -= GearSwingLift();
        fx ax, ay; int hx, hy; GearSwingAnchor(&ax, &ay); GetIsoCoords(ax, ay, &hx, &hy);
        HPEN rp = CreatePen(PS_SOLID, 1, RGB(190, 170, 120)); HGDIOBJ orp = SelectObject(hdc, rp);
        MoveToEx(hdc, sx, sy - 6, NULL); LineTo(hdc, hx, hy - 70);
        SelectObject(hdc, orp); DeleteObject(rp);
    }
    int afloat = HeroAfloat(), mounted = HeroMounted();
    if (afloat) DrawHeroBoat(hdc, sx, sy + 14); // the hull sits under the hero's feet
    // A deployed (equipped) Wood Cart rolls one tile behind the hero.
    int cart = !afloat && !mounted && !in_cave && inside_home < 0 && CartDeployed();
    int cx = sx - FxTrunc((facing_x - facing_y) * 30), cy = sy + 14 - FxTrunc((facing_x + facing_y) * 15);
    if (cart && cy <= sy + 14) DrawHeroCart(hdc, cx, cy, sx, sy + 10);
    if (mounted) { DrawHeroHorse(hdc, sx, sy); sy -= 24; } // in the saddle
    DrawHeroAssetEx(hdc, sx, sy, FxI(1));
    if (cart && cy > sy + 14) DrawHeroCart(hdc, cx, cy, sx, sy + 10);
}

void DrawFlyingArrow(HDC hdc) {
    // Projectile arrow is only drawn in flight post-release while player_arrow.active is 1
    if (!player_arrow.active) return;
    int sx, sy; GetIsoCoords(player_arrow.x, player_arrow.y, &sx, &sy); sy -= FxTrunc(player_arrow.z);
    // Point it along its real path on screen: world x runs down-right, world y down-left.
    fx ux = (player_arrow.vx - player_arrow.vy) * (TILE_WIDTH / 2), uy = (player_arrow.vx + player_arrow.vy) * (TILE_HEIGHT / 2);
    fx len = FxLen(ux, uy);
    if (len < FX(0.001)) return;
    fx ca = FxDiv(ux, len), sa = FxDiv(uy, len);
    int tx = sx + FxTrunc(9 * ca), ty = sy + FxTrunc(9 * sa), bx = sx - FxTrunc(11 * ca), by = sy - FxTrunc(11 * sa);
    PenLine(hdc, 2, RGB(150, 110, 70), bx, by, tx, ty);
    POINT head[] = { { sx + FxTrunc(14 * ca), sy + FxTrunc(14 * sa) }, { tx - FxTrunc(3 * sa), ty + FxTrunc(3 * ca) }, { tx + FxTrunc(3 * sa), ty - FxTrunc(3 * ca) } };
    HBRUSH hb = CreateSolidBrush(RGB(220, 225, 235)); HGDIOBJ ob = SelectObject(hdc, hb), op = SelectObject(hdc, GetStockObject(NULL_PEN));
    Polygon(hdc, head, 3); SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(hb);
    for (int k = -1; k <= 1; k += 2) // fletching at the tail
        PenLine(hdc, 1, RGB(200, 60, 35), bx + FxTrunc(3 * ca), by + FxTrunc(3 * sa), bx - FxTrunc(2 * ca) - k * FxTrunc(3 * sa), by - FxTrunc(2 * sa) + k * FxTrunc(3 * ca));
}

void DrawFlyingSpear(HDC hdc) {
    if (!thrown_spear.active) return;
    int sx, sy; GetIsoCoords(thrown_spear.x, thrown_spear.y, &sx, &sy); sy -= FxTrunc(thrown_spear.z);
    int ex, ey; GetIsoCoords(thrown_spear.x - thrown_spear.vx * 3, thrown_spear.y - thrown_spear.vy * 3, &ex, &ey); ey -= FxTrunc(thrown_spear.z);
    HPEN shaft = CreatePen(PS_SOLID, 2, RGB(150, 110, 70)); HGDIOBJ old_p = SelectObject(hdc, shaft);
    MoveToEx(hdc, ex, ey, NULL); LineTo(hdc, sx, sy);
    HPEN tip = CreatePen(PS_SOLID, 3, RGB(210, 215, 225)); SelectObject(hdc, tip);
    MoveToEx(hdc, sx, sy, NULL); LineTo(hdc, sx + (sx - ex) / 5, sy + (sy - ey) / 5);
    SelectObject(hdc, old_p); DeleteObject(shaft); DeleteObject(tip);
}

void DrawFlyingSpell(HDC hdc) {
    // Visibly distinct ranged bolts for the two caster classes: Necromancer
    // casts a dark, trailing necrotic orb; Wizard casts a bright arcane shard.
    if (!player_spell.active) return;
    int sx, sy; GetIsoCoords(player_spell.x, player_spell.y, &sx, &sy); sy -= FxTrunc(player_spell.z);

    if (spell_class == CLASS_NINJA) { // a spinning shuriken
        int a = world_frame % 4, d = a < 2 ? 5 : 4, e = a & 1 ? 3 : 0;
        PenLine(hdc, 2, RGB(190, 195, 205), sx - d, sy - e, sx + d, sy + e);
        PenLine(hdc, 2, RGB(190, 195, 205), sx + e, sy - d, sx - e, sy + d);
    } else if (spell_class == CLASS_NECROMANCER) {
        HBRUSH trail_b = CreateSolidBrush(RGB(60, 20, 90));
        RECT trail = { sx - 2, sy - 2, sx + 2, sy + 2 };
        FillRect(hdc, &trail, trail_b); DeleteObject(trail_b);
        HBRUSH core_b = CreateSolidBrush(RGB(140, 60, 220)); HGDIOBJ old_b = SelectObject(hdc, core_b);
        Ellipse(hdc, sx - 5, sy - 5, sx + 5, sy + 5);
        SelectObject(hdc, old_b); DeleteObject(core_b);
    } else {
        HBRUSH core_b = CreateSolidBrush(ClassSpellColour(spell_class)); HGDIOBJ old_b = SelectObject(hdc, core_b);
        POINT shard[] = { {sx, sy - 6}, {sx + 5, sy}, {sx, sy + 6}, {sx - 5, sy} };
        Polygon(hdc, shard, 4);
        SelectObject(hdc, old_b); DeleteObject(core_b);
        HPEN spark_p = CreatePen(PS_SOLID, 1, RGB(230, 245, 255)); HGDIOBJ old_p = SelectObject(hdc, spark_p);
        MoveToEx(hdc, sx - 8, sy, NULL); LineTo(hdc, sx + 8, sy);
        SelectObject(hdc, old_p); DeleteObject(spark_p);
    }
}

// Lightweight GDI feedback flash for the Knight/Warrior defensive backstep and
// the Rogue sneak, drawn for a handful of frames after FireClassAbility() runs.
void DrawClassAbilityFX(HDC hdc) {
    if (ability_visual_frame <= 0) return;
    int fc = ability_fx_class;
    if (ClassFamily((ClassType)fc) == CF_CASTER && fc != CLASS_HEALER) return;

    int sx, sy; GetIsoCoords(player_x, player_y, &sx, &sy);
    int r = 10 + (ABILITY_FLASH_FRAMES - ability_visual_frame);

    if (ClassFamily((ClassType)fc) == CF_SKULK) {
        HPEN dash_p = CreatePen(PS_DOT, 1, RGB(150, 220, 180)); HGDIOBJ old_p = SelectObject(hdc, dash_p);
        HGDIOBJ old_b = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Ellipse(hdc, sx - r, sy - r / 2, sx + r, sy + r / 2);
        SelectObject(hdc, old_b); SelectObject(hdc, old_p); DeleteObject(dash_p);
    } else {
        HPEN ring_p = CreatePen(PS_SOLID, 2, fc == CLASS_HEALER ? RGB(250, 225, 130) : fc == CLASS_WARRIOR ? RGB(255, 170, 60) : fc == CLASS_SAMURAI ? RGB(240, 240, 255) : RGB(210, 210, 230)); HGDIOBJ old_p = SelectObject(hdc, ring_p);
        HGDIOBJ old_b = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Ellipse(hdc, sx - r, sy - r, sx + r, sy + r);
        SelectObject(hdc, old_b); SelectObject(hdc, old_p); DeleteObject(ring_p);
    }
}

void DrawButterflies(HDC hdc) {
    if (IsAdverseWeather()) return;
    if (current_biome == BIOME_CAVE) return;
    for (int i = 0; i < MAX_BUTTERFLIES; i++) {
        if (!butterflies[i].active) continue;
        int sx, sy; GetIsoCoords(butterflies[i].x, butterflies[i].y, &sx, &sy); sy -= FxTrunc(butterflies[i].z);
        int wing_flap = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(butterflies[i].timer) * 8)) * 2);
        COLORREF c = (butterflies[i].color_profile == 1) ? RGB(255, 110, 20) : ((butterflies[i].color_profile == 2) ? RGB(30, 140, 255) : RGB(245, 220, 50));
        HBRUSH b = CreateSolidBrush(c); RECT r_l = {sx - 3, sy - 2 - wing_flap, sx, sy + 1}, r_r = {sx, sy - 2 - wing_flap, sx + 3, sy + 1};
        FillRect(hdc, &r_l, b); FillRect(hdc, &r_r, b); DeleteObject(b);
    }
}

void DrawBloodMistFX(HDC hdc) {
    for (int i = 0; i < MAX_BLOOD_MIST; i++) {
        if (!blood_mist[i].active) continue;
        int bsx, bsy; GetIsoCoords(blood_mist[i].x, blood_mist[i].y, &bsx, &bsy);
        int sz = (blood_mist[i].life > blood_mist[i].max_life - 3) ? 2 : 1;
        RECT r = { bsx - sz, bsy - sz, bsx + sz + 1, bsy + sz + 1 };
        HBRUSH b = CreateSolidBrush(blood_mist[i].color ? (COLORREF)blood_mist[i].color : RGB(200, 25, 25));
        FillRect(hdc, &r, b); DeleteObject(b);
    }
}

// Shared zombie renderer (hostile zombie + necromancer's summoned minion).
// Parts stack without gaps (legs, pants, shirt, head) so the figure never
// reads as two halves. face_dir (-1/1) is the way the arms reach when
// arms_out is set; otherwise they hang. Every so often one foot drags behind.
void DrawZombieBody(HDC hdc, int sx, int sy, int seed, int face_dir, int arms_out, COLORREF head_color) {
    int phase = (FxMulI(world_tick, FX(1.5)) + seed) & 63;
    int step = FxTrunc(FxSinTurn((uint32_t)phase << 26) * 3);
    int dragging = ((FxMulI(world_tick, FX(0.5)) + seed) % 50) < 14;

    int lfx = sx - 3 + (dragging ? 0 : step), lfy = sy + 18;
    int rfx = dragging ? sx + 3 - face_dir * 7 : sx + 3 - step, rfy = dragging ? sy + 19 : sy + 18;
    // Each zombie keeps its own trousers: full length, both legs torn off at the
    // knee, or just one. Torn legs show grey shins under a ragged cuff.
    int torn = (int)(((unsigned)seed >> 2) % 3); // 0 full, 1 both torn, 2 the left one torn
    COLORREF cloth = RGB(105, 80, 52), shin = RGB(GetRValue(head_color) * 4 / 5, GetGValue(head_color) * 4 / 5, GetBValue(head_color) * 4 / 5);
    HGDIOBJ prev = NULL;
    for (int leg = 0; leg < 2; leg++) {
        int hx = leg ? sx + 3 : sx - 3, hy = sy + 7, fx_ = leg ? rfx : lfx, fy_ = leg ? rfy : lfy;
        int kx = (hx + fx_) / 2, ky = (hy + fy_) / 2;
        int bare = torn == 1 || (torn == 2 && leg == 0);
        HPEN tp = CreatePen(PS_SOLID, 4, cloth); prev = SelectObject(hdc, tp);
        MoveToEx(hdc, hx, hy, NULL); LineTo(hdc, kx, ky);
        HPEN sp = CreatePen(PS_SOLID, bare ? 3 : 4, bare ? shin : cloth); SelectObject(hdc, sp); DeleteObject(tp);
        MoveToEx(hdc, kx, ky, NULL); LineTo(hdc, fx_, fy_ - 1);
        SelectObject(hdc, prev); DeleteObject(sp);
        if (bare) { // ragged cuff where the cloth gave way
            HBRUSH cb = CreateSolidBrush(cloth); HGDIOBJ ob = SelectObject(hdc, cb), op = SelectObject(hdc, GetStockObject(NULL_PEN));
            POINT cuff[] = { {kx - 3, ky - 1}, {kx + 3, ky - 1}, {kx + 2, ky + 3}, {kx + 1, ky + 1}, {kx - 1, ky + 3}, {kx - 2, ky + 1} };
            Polygon(hdc, cuff, 6); SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(cb);
        }
    }
    HBRUSH foot_b = CreateSolidBrush(RGB(60, 50, 40)); prev = SelectObject(hdc, foot_b);
    Ellipse(hdc, lfx - 3, lfy - 2, lfx + 3, lfy + 2);
    Ellipse(hdc, rfx - 3, rfy - 2, rfx + 3, rfy + 2);
    SelectObject(hdc, prev); DeleteObject(foot_b);

    HBRUSH pants_b = CreateSolidBrush(cloth); prev = SelectObject(hdc, pants_b);
    POINT pants[] = { {sx - 6, sy}, {sx + 6, sy}, {sx + 5, sy + 9}, {sx + 1, sy + 9}, {sx, sy + 7}, {sx - 1, sy + 9}, {sx - 5, sy + 9} };
    Polygon(hdc, pants, 7); SelectObject(hdc, prev); DeleteObject(pants_b);

    HBRUSH shirt_b = CreateSolidBrush(RGB(225, 225, 215)); prev = SelectObject(hdc, shirt_b);
    POINT shirt[] = { {sx - 6, sy - 11}, {sx + 6, sy - 11}, {sx + 6, sy + 1}, {sx + 3, sy + 3}, {sx, sy + 1}, {sx - 3, sy + 3}, {sx - 6, sy + 1} };
    Polygon(hdc, shirt, 7); SelectObject(hdc, prev); DeleteObject(shirt_b);

    HBRUSH head_b = CreateSolidBrush(head_color); prev = SelectObject(hdc, head_b);
    Ellipse(hdc, sx - 5, sy - 21, sx + 5, sy - 11);
    SelectObject(hdc, prev);
    HBRUSH eye_b = CreateSolidBrush(RGB(30, 25, 25));
    RECT eye_l = { sx - 3 + face_dir, sy - 17, sx - 1 + face_dir, sy - 15 };
    RECT eye_r = { sx + 1 + face_dir, sy - 17, sx + 3 + face_dir, sy - 15 };
    FillRect(hdc, &eye_l, eye_b); FillRect(hdc, &eye_r, eye_b); DeleteObject(eye_b);

    HPEN arm_pen = CreatePen(PS_SOLID, 3, RGB(200, 200, 190)); prev = SelectObject(hdc, arm_pen);
    int hx1, hy1, hx2, hy2;
    if (arms_out) {
        int bob = FxTrunc(FxMul(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 3 + (int64_t)seed * FX_ONE)), FX(1.5)));
        hx1 = sx - 4 + face_dir * 14; hy1 = sy - 7 + bob;
        hx2 = sx + 4 + face_dir * 14; hy2 = sy - 5 + bob;
        MoveToEx(hdc, sx - 4, sy - 8, NULL); LineTo(hdc, hx1, hy1);
        MoveToEx(hdc, sx + 4, sy - 6, NULL); LineTo(hdc, hx2, hy2);
    } else {
        hx1 = sx - 8; hy1 = sy + 3; hx2 = sx + 8; hy2 = sy + 3;
        MoveToEx(hdc, sx - 6, sy - 9, NULL); LineTo(hdc, hx1, hy1);
        MoveToEx(hdc, sx + 6, sy - 9, NULL); LineTo(hdc, hx2, hy2);
    }
    SelectObject(hdc, prev); DeleteObject(arm_pen);
    prev = SelectObject(hdc, head_b);
    Ellipse(hdc, hx1 - 2, hy1 - 2, hx1 + 2, hy1 + 2);
    Ellipse(hdc, hx2 - 2, hy2 - 2, hx2 + 2, hy2 + 2);
    SelectObject(hdc, prev); DeleteObject(head_b);
}

static void PenLine(HDC hdc, int w, COLORREF c, int x1, int y1, int x2, int y2) {
    HPEN pen = CreatePen(PS_SOLID, w, c); HGDIOBJ prev = SelectObject(hdc, pen);
    MoveToEx(hdc, x1, y1, NULL); LineTo(hdc, x2, y2);
    SelectObject(hdc, prev); DeleteObject(pen);
}

static void BrushEllipse(HDC hdc, COLORREF c, int l, int t, int r, int b) {
    HBRUSH br = CreateSolidBrush(c); HGDIOBJ prev = SelectObject(hdc, br);
    Ellipse(hdc, l, t, r, b); SelectObject(hdc, prev); DeleteObject(br);
}

static void BrushPoly(HDC hdc, COLORREF c, POINT *pts, int n) {
    HBRUSH br = CreateSolidBrush(c); HGDIOBJ prev = SelectObject(hdc, br);
    Polygon(hdc, pts, n); SelectObject(hdc, prev); DeleteObject(br);
}

// Small, quick green goblin with big ears and a rusty dagger.
static void DrawGoblin(HDC hdc, int sx, int sy, int face_dir) {
    int step = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 9)) * 2);
    COLORREF skin = RGB(95, 160, 70);
    PenLine(hdc, 2, RGB(70, 110, 50), sx - 2, sy + 12, sx - 2 + step, sy + 19);
    PenLine(hdc, 2, RGB(70, 110, 50), sx + 2, sy + 12, sx + 2 - step, sy + 19);
    POINT body[] = { {sx - 5, sy + 2}, {sx + 5, sy + 2}, {sx + 6, sy + 13}, {sx - 6, sy + 13} };
    BrushPoly(hdc, RGB(110, 80, 50), body, 4);
    POINT ear_l[] = { {sx - 3, sy - 4}, {sx - 12, sy - 9}, {sx - 3, sy} };
    POINT ear_r[] = { {sx + 3, sy - 4}, {sx + 12, sy - 9}, {sx + 3, sy} };
    BrushPoly(hdc, skin, ear_l, 3); BrushPoly(hdc, skin, ear_r, 3);
    BrushEllipse(hdc, skin, sx - 5, sy - 8, sx + 5, sy + 3);
    HBRUSH eye = CreateSolidBrush(RGB(250, 220, 60));
    RECT el = { sx - 3 + face_dir, sy - 4, sx - 1 + face_dir, sy - 2 }, er = { sx + 1 + face_dir, sy - 4, sx + 3 + face_dir, sy - 2 };
    FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
    PenLine(hdc, 2, RGB(160, 150, 140), sx + face_dir * 5, sy + 7, sx + face_dir * 12, sy + 2);
}

// Pan-style satyr cultist: goat legs with hooves, horns, red cult sash and a spear.
static void DrawSatyr(HDC hdc, int sx, int sy, int face_dir) {
    int step = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 7)) * 2);
    COLORREF fur = RGB(105, 75, 50), skin = RGB(205, 160, 120);
    for (int side = -1; side <= 1; side += 2) {
        int hip = sx + side * 3, foot = hip + side * step;
        HPEN pen = CreatePen(PS_SOLID, 4, fur); HGDIOBJ prev = SelectObject(hdc, pen);
        MoveToEx(hdc, hip, sy + 6, NULL); LineTo(hdc, hip - face_dir * 3 + side * step, sy + 12); LineTo(hdc, foot, sy + 18);
        SelectObject(hdc, prev); DeleteObject(pen);
        HBRUSH hoof = CreateSolidBrush(RGB(35, 25, 20)); RECT h = { foot - 2, sy + 17, foot + 3, sy + 21 };
        FillRect(hdc, &h, hoof); DeleteObject(hoof);
    }
    BrushEllipse(hdc, fur, sx - 6, sy + 1, sx + 6, sy + 10);
    POINT torso[] = { {sx - 5, sy - 10}, {sx + 5, sy - 10}, {sx + 4, sy + 3}, {sx - 4, sy + 3} };
    BrushPoly(hdc, skin, torso, 4);
    PenLine(hdc, 2, RGB(150, 30, 40), sx - 5, sy - 9, sx + 4, sy + 2);
    BrushEllipse(hdc, skin, sx - 4, sy - 19, sx + 4, sy - 10);
    POINT beard[] = { {sx - 3, sy - 12}, {sx + 3, sy - 12}, {sx + face_dir, sy - 7} };
    BrushPoly(hdc, fur, beard, 3);
    for (int side = -1; side <= 1; side += 2) {
        HPEN horn = CreatePen(PS_SOLID, 2, RGB(225, 215, 190)); HGDIOBJ prev = SelectObject(hdc, horn);
        MoveToEx(hdc, sx + side * 3, sy - 18, NULL); LineTo(hdc, sx + side * 6, sy - 23); LineTo(hdc, sx + side * 4, sy - 26);
        SelectObject(hdc, prev); DeleteObject(horn);
    }
    int ex = sx + face_dir * 16, ey = sy - 14;
    PenLine(hdc, 2, RGB(120, 85, 50), sx - face_dir * 6, sy + 8, ex, ey);
    POINT tip[] = { {ex + face_dir * 5, ey - 5}, {ex - 2, ey - 2}, {ex + 2, ey + 2} };
    BrushPoly(hdc, RGB(170, 175, 185), tip, 3);
    PenLine(hdc, 3, skin, sx + face_dir * 4, sy - 7, sx + face_dir * 6, sy);
}

// Mythic beasts are drawn roughly twice the size of ordinary monsters.
static void DrawApeBeast(HDC hdc, int sx, int sy, int face_dir, COLORREF fur, COLORREF face) {
    int step = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 4)) * 3);
    PenLine(hdc, 7, fur, sx - 6, sy + 6, sx - 6 + step, sy + 20);
    PenLine(hdc, 7, fur, sx + 6, sy + 6, sx + 6 - step, sy + 20);
    BrushEllipse(hdc, fur, sx - 14, sy - 24, sx + 14, sy + 10);
    PenLine(hdc, 6, fur, sx - 12, sy - 16, sx - 16, sy + 6 - step);
    PenLine(hdc, 6, fur, sx + 12, sy - 16, sx + 16, sy + 6 + step);
    BrushEllipse(hdc, fur, sx - 8, sy - 38, sx + 8, sy - 20);
    BrushEllipse(hdc, face, sx - 5 + face_dir * 2, sy - 33, sx + 5 + face_dir * 2, sy - 23);
    HBRUSH eye = CreateSolidBrush(RGB(20, 20, 25));
    RECT el = { sx - 3 + face_dir * 2, sy - 30, sx - 1 + face_dir * 2, sy - 28 }, er = { sx + 1 + face_dir * 2, sy - 30, sx + 3 + face_dir * 2, sy - 28 };
    FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
}

static void DrawSphinx(HDC hdc, int sx, int sy, int face_dir) {
    COLORREF lion = RGB(200, 165, 100), skin = RGB(205, 165, 110), blue = RGB(40, 70, 160), gold = RGB(235, 195, 60);
    int step = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 4)) * 3);
    PenLine(hdc, 4, lion, sx - 12, sy + 2, sx - 12 + step, sy + 16);
    PenLine(hdc, 4, lion, sx - 6, sy + 2, sx - 6 - step, sy + 16);
    PenLine(hdc, 4, lion, sx + 6, sy + 2, sx + 6 + step, sy + 16);
    PenLine(hdc, 4, lion, sx + 12, sy + 2, sx + 12 - step, sy + 16);
    PenLine(hdc, 2, lion, sx - face_dir * 18, sy - 2, sx - face_dir * 26, sy - 12);
    BrushEllipse(hdc, lion, sx - 18, sy - 8, sx + 18, sy + 8);
    int hx = sx + face_dir * 14;
    POINT nemes[] = { {hx - 8, sy - 22}, {hx + 8, sy - 22}, {hx + 10, sy + 2}, {hx - 10, sy + 2} };
    BrushPoly(hdc, blue, nemes, 4);
    PenLine(hdc, 2, gold, hx - 9, sy - 6, hx + 9, sy - 6);
    PenLine(hdc, 2, gold, hx - 10, sy - 1, hx + 10, sy - 1);
    BrushEllipse(hdc, skin, hx - 5, sy - 20, hx + 5, sy - 8);
    HBRUSH eye = CreateSolidBrush(RGB(20, 20, 25));
    RECT el = { hx - 3 + face_dir, sy - 16, hx - 1 + face_dir, sy - 14 }, er = { hx + 1 + face_dir, sy - 16, hx + 3 + face_dir, sy - 14 };
    FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
}

static void DrawBunyip(HDC hdc, int sx, int sy, int face_dir) {
    COLORREF hide = RGB(60, 70, 45);
    int step = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 3)) * 2);
    PenLine(hdc, 5, hide, sx - 11, sy + 2, sx - 11 + step, sy + 13);
    PenLine(hdc, 5, hide, sx - 4, sy + 2, sx - 4 - step, sy + 13);
    PenLine(hdc, 5, hide, sx + 4, sy + 2, sx + 4 + step, sy + 13);
    PenLine(hdc, 5, hide, sx + 11, sy + 2, sx + 11 - step, sy + 13);
    POINT tail[] = { {sx - face_dir * 14, sy}, {sx - face_dir * 26, sy - 7}, {sx - face_dir * 26, sy + 7} };
    BrushPoly(hdc, hide, tail, 3);
    BrushEllipse(hdc, hide, sx - 18, sy - 9, sx + 18, sy + 9);
    int hx = sx + face_dir * 18;
    BrushEllipse(hdc, RGB(70, 80, 50), hx - 8, sy - 16, hx + 8, sy - 2);
    PenLine(hdc, 2, RGB(235, 230, 210), hx + face_dir * 3, sy - 5, hx + face_dir * 5, sy + 3);
    PenLine(hdc, 2, RGB(235, 230, 210), hx - face_dir, sy - 5, hx, sy + 3);
    HBRUSH eye = CreateSolidBrush(RGB(200, 240, 80));
    RECT e = { hx + face_dir * 2 - 1, sy - 12, hx + face_dir * 2 + 2, sy - 10 };
    FillRect(hdc, &e, eye); DeleteObject(eye);
}

static void DrawMythicBeast(HDC hdc, int sx, int sy, int face_dir) {
    switch (active_monster) {
        case MONSTER_YETI: DrawApeBeast(hdc, sx, sy, face_dir, RGB(235, 240, 248), RGB(120, 140, 165)); break;
        case MONSTER_BIGFOOT:
            if (werewolf_active) DrawApeBeast(hdc, sx, sy, face_dir, RGB(95, 95, 102), RGB(150, 150, 158));
            else DrawApeBeast(hdc, sx, sy, face_dir, RGB(105, 70, 40), RGB(160, 120, 85));
            break;
        case MONSTER_SPHINX: DrawSphinx(hdc, sx, sy, face_dir); break;
        default: DrawBunyip(hdc, sx, sy, face_dir); break;
    }
}

void DrawEnemiesAtTile(HDC hdc, int c, int r) {
    StoreEnemy();
    int keep = current_enemy;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (enemies[i].hearts <= FxI(0) || FxTrunc(enemies[i].x) != c || FxTrunc(enemies[i].y) != r) continue;
        SelectEnemy(i); DrawDynamicEnemy(hdc);
    }
    SelectEnemy(keep);
}

static void DrawSummonedSkeleton(HDC hdc, int sx, int sy, int face_dir);

// Scales everything drawn until EndScaledDraw by k about (sx, sy).
int BeginScaledDraw(HDC hdc, int sx, int sy, fx k) {
    int old_mode = SetGraphicsMode(hdc, GM_ADVANCED);
    XFORM sc = { FxToF(k), 0.0f, 0.0f, FxToF(k), FxToF(sx * (FxI(1) - k)), FxToF(sy * (FxI(1) - k)) }; // GDI takes FLOATs
    ModifyWorldTransform(hdc, &sc, MWT_LEFTMULTIPLY);
    return old_mode;
}

void EndScaledDraw(HDC hdc, int old_mode) {
    ModifyWorldTransform(hdc, NULL, MWT_IDENTITY);
    SetGraphicsMode(hdc, old_mode);
}

// Risen dead were once people of every race, so each one stands as tall as
// the race it was (elf, human, dwarf, halfling or gnome).
static fx UndeadRaceScale(int seed) {
    static const fx heights[5] = { FX(1.95), FX(1.82), FX(1.42), FX(1.15), FX(0.98) };
    fx k = FxDiv(heights[(unsigned int)RainHash(seed) % 5u], FX(1.82));
    return k < FX(0.55) ? FX(0.55) : k;
}

// The attacking arm: raised behind the shoulder, then brought down and
// forward, with the monster's weapon (club, sword, spear or claws) and a
// faint swoosh on the follow-through.
// step picks a skeleton's cut: 0 diagonal, 1 horizontal, 2 overhead.
static void DrawEnemySwing(HDC hdc, int sx, int sy, int dir, fx p, int step) {
    int big = IS_MYTHIC_MONSTER(active_monster) ? 2 : 1; fx a = -FxI(2) + FxMul(p, FX(2.7));
    if (active_monster == MONSTER_ZOMBIE) return; // no swipe: it lunges with both arms out to grab
    if (active_monster == MONSTER_SKELLY) a = step == 1 ? -FX(0.6) + FxMul(p, FX(0.9)) : step == 2 ? -FX(2.9) + FxMul(p, FX(3.6)) : a;
    if (active_monster == MONSTER_GOBLIN) a = -FX(2.6) + FxMul(p, FX(3.3)); // a club brought down overarm
    if (active_monster == MONSTER_BIGFOOT || active_monster == MONSTER_YETI) { // a heavy overarm swipe from the shoulder, ending in a fist
        COLORREF fur = active_monster == MONSTER_YETI ? RGB(235, 240, 248) : RGB(105, 70, 40);
        int ax = sx + dir * 12, ay = sy - 16;
        int ex = ax + FxTrunc(dir * FxCos(a) * 14), ey = ay + FxTrunc(FxSin(a) * 14);
        int fpx = ex + FxTrunc(dir * FxCos(a + FX(0.5)) * 12), fy = ey + FxTrunc(FxSin(a + FX(0.5)) * 12);
        PenLine(hdc, 7, fur, ax, ay, ex, ey); PenLine(hdc, 6, fur, ex, ey, fpx, fy);
        BrushEllipse(hdc, fur, fpx - 5, fy - 5, fpx + 5, fy + 5);
        if (p > FX(0.45) && p < FX(0.95)) PenLine(hdc, 1, RGB(230, 235, 245), ax + FxTrunc(dir * FxCos(a - FX(0.9)) * 30), ay + FxTrunc(FxSin(a - FX(0.9)) * 30), fpx, fy);
        return;
    }
    int shx = sx + dir * 3 * big, shy = sy + 2 * big - (big > 1 ? 18 : 0);
    int hx = shx + FxTrunc(dir * FxCos(a) * 9 * big), hy = shy + FxTrunc(FxSin(a) * 9 * big);
    COLORREF arm = active_monster == MONSTER_ZOMBIE ? RGB(150, 175, 135) : active_monster == MONSTER_GOBLIN ? RGB(90, 140, 60) :
                   active_monster == MONSTER_SKELLY ? RGB(225, 225, 215) : active_monster == MONSTER_SATYR ? RGB(185, 140, 100) : RGB(120, 110, 125);
    PenLine(hdc, (int)(3 * big), arm, shx, shy, hx, hy);
    int wx = hx + FxTrunc(dir * FxCos(a) * 14 * big), wy = hy + FxTrunc(FxSin(a) * 14 * big);
    if (active_monster == MONSTER_GOBLIN) { // knobbed wooden club
        int kx = hx + (wx - hx) * 4 / 5, ky = hy + (wy - hy) * 4 / 5;
        PenLine(hdc, (int)(3 * big), RGB(110, 75, 40), hx, hy, kx, ky);
        BrushEllipse(hdc, RGB(95, 65, 35), kx - 3 * big, ky - 3 * big, kx + 3 * big, ky + 3 * big);
    } else if (active_monster == MONSTER_SKELLY) { // a long notched blade with a crossguard
        int bx = hx + (wx - hx) * 4 / 3, by = hy + (wy - hy) * 4 / 3, gx = (wy - hy) / 5, gy = (hx - wx) / 5;
        PenLine(hdc, 2, RGB(200, 205, 215), hx, hy, bx, by);
        PenLine(hdc, 2, RGB(140, 120, 80), hx - gx, hy - gy, hx + gx, hy + gy);
    }
    else if (active_monster == MONSTER_SATYR) PenLine(hdc, 2, RGB(130, 95, 55), hx - (wx - hx) / 3, hy - (wy - hy) / 3, wx + (wx - hx) / 3, wy + (wy - hy) / 3);
    else for (int c = -1; c <= 1; c++) // claws
        PenLine(hdc, 1, RGB(235, 230, 210), hx, hy, hx + FxTrunc(dir * FxCos(a + c * FX(0.35)) * 6 * big), hy + FxTrunc(FxSin(a + c * FX(0.35)) * 6 * big));
    if (p > FX(0.45) && p < FX(0.95)) { // swoosh
        fx a0 = a - FX(0.9);
        int ox = shx + FxTrunc(dir * FxCos(a0) * 20 * big), oy = shy + FxTrunc(FxSin(a0) * 20 * big);
        PenLine(hdc, 1, RGB(230, 235, 245), ox, oy, wx, wy);
    }
}

void DrawDynamicEnemy(HDC hdc) {
    if (enemy_hearts <= FxI(0)) return;
    int sx, sy; GetIsoCoords(enemy_x, enemy_y, &sx, &sy);
    int px, py; GetIsoCoords(player_x, player_y, &px, &py);
    // Monsters face the way they walk, and turn to the hero only up close.
    static fx last_x[MAX_ENEMIES], last_y[MAX_ENEMIES]; static int last_dir[MAX_ENEMIES];
    int slot = current_enemy >= 0 && current_enemy < MAX_ENEMIES ? current_enemy : 0;
    fx mv = (enemy_x - last_x[slot]) - (enemy_y - last_y[slot]);
    if (FxAbs(mv) > FX(0.002) && FxAbs(mv) < FxI(2)) last_dir[slot] = mv > 0 ? 1 : -1;
    last_x[slot] = enemy_x; last_y[slot] = enemy_y;
    int face_dir = last_dir[slot] ? last_dir[slot] : (px >= sx ? 1 : -1);
    // Attack: up close the monster swings its arm and weapon in a short rhythm.
    fx attack_swing = -FxI(1);
    fx adx = player_x - enemy_x, ady = player_y - enemy_y;
    if (FxMul(adx, adx) + FxMul(ady, ady) < FX(2.6)) {
        face_dir = (px >= sx) ? 1 : -1;
    }
    // The swing follows the real blow: wind up as it nears, follow through just after it lands.
    int swing_step = 0;
    if (FxMul(adx, adx) + FxMul(ady, ady) < (active_monster == MONSTER_ZOMBIE ? FX(3.7) : FX(2.6))) {
        DWORD now = GetTickCount();
        int left = (int)(enemy_next_hit[slot] - now), since = (int)(now - enemy_hit_at[slot]);
        if (since >= 0 && since < 180) { attack_swing = FX(0.7) + FX(0.3) * since / 180; swing_step = (enemy_combo[slot] + 2) % 3; }
        else if (left >= 0 && left < ENEMY_WINDUP_MS) { attack_swing = FX(0.7) * (ENEMY_WINDUP_MS - left) / ENEMY_WINDUP_MS; swing_step = enemy_combo[slot] % 3; }
    }
    if (active_monster == MONSTER_ZOMBIE && attack_swing >= FxI(0)) sx += face_dir * FxTrunc(attack_swing * 5); // the lunge
    int sw = IS_MYTHIC_MONSTER(active_monster) ? 20 : 9;
    HGDIOBJ old = GetCurrentObject(hdc, OBJ_BRUSH); DrawSoftShadow(hdc, sx, sy + 19, sw + 2, 4, 160);
    if (active_monster == MONSTER_ZOMBIE) {
        int seed = FxTrunc(enemy_x * 13 + enemy_y * 7);
        int arms_out = ((FxMulI(world_tick, FX(0.3)) + seed) % 40) < 22; // reaches out some of the time
        int mode = BeginScaledDraw(hdc, sx, sy + 16, UndeadRaceScale(current_screen_index * 7 + current_enemy));
        DrawZombieBody(hdc, sx, sy, seed, face_dir, arms_out || attack_swing >= FxI(0), RGB(165, 185, 150));
        EndScaledDraw(hdc, mode);
    } else if (active_monster == MONSTER_GOBLIN) {
        if (bounty_hunter_active) DrawBountyHunter(hdc, sx, sy, face_dir);
        else DrawGoblin(hdc, sx, sy, face_dir);
    } else if (active_monster == MONSTER_SATYR) {
        DrawSatyr(hdc, sx, sy, face_dir);
    } else if (IS_MYTHIC_MONSTER(active_monster)) {
        DrawMythicBeast(hdc, sx, sy, face_dir);
    } else if (active_monster == MONSTER_SKELLY) {
        int mode = BeginScaledDraw(hdc, sx, sy + 16, UndeadRaceScale(current_screen_index * 7 + current_enemy));
        DrawSummonedSkeleton(hdc, sx, sy, face_dir); // skull, ribs and bony limbs
        EndScaledDraw(hdc, mode);
    } else {
        // Legs stride under the robe, then the robe and skull on top.
        int step = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 6)) * 2);
        HPEN leg_pen = CreatePen(PS_SOLID, 3, active_monster == MONSTER_SKELLY ? RGB(225, 225, 215) : RGB(35, 30, 40));
        HGDIOBJ prev_leg = SelectObject(hdc, leg_pen);
        MoveToEx(hdc, sx - 3, sy + 12, NULL); LineTo(hdc, sx - 3 + step, sy + 19);
        MoveToEx(hdc, sx + 3, sy + 12, NULL); LineTo(hdc, sx + 3 - step, sy + 19);
        SelectObject(hdc, prev_leg); DeleteObject(leg_pen);
        HBRUSH robe_b = CreateSolidBrush(active_monster == MONSTER_DRACULA ? RGB(120, 20, 30) : RGB(130, 60, 160)); HGDIOBJ prev_robe = SelectObject(hdc, robe_b);
        POINT robe[] = {{sx - 5, sy}, {sx + 5, sy}, {sx + 6, sy + 14}, {sx - 6, sy + 14}}; Polygon(hdc, robe, 4); SelectObject(hdc, prev_robe); DeleteObject(robe_b);
        HBRUSH skull_b = CreateSolidBrush(RGB(220, 220, 230)); HGDIOBJ prev_skull = SelectObject(hdc, skull_b); Ellipse(hdc, sx - 5, sy - 9, sx + 5, sy + 1); SelectObject(hdc, prev_skull); DeleteObject(skull_b);
    }
    int total_bars = FxCeil(enemy_hearts);
    int bar_y = IS_MYTHIC_MONSTER(active_monster) ? sy - 46 : sy - 30;
    for (int i = 0; i < total_bars; i++) {
        RECT r = {sx - 15 + (i * 10), bar_y, sx - 7 + (i * 10), bar_y + 7};
        HBRUSH red_b = CreateSolidBrush(RGB(255, 40, 40)); FillRect(hdc, &r, red_b); DeleteObject(red_b);
    }
    SelectObject(hdc, old);
    if (attack_swing >= FxI(0)) { // the swing shrinks or grows with the monster (dwarf skeletons swing small)
        int undead = active_monster == MONSTER_ZOMBIE || active_monster == MONSTER_SKELLY;
        int mode = undead ? BeginScaledDraw(hdc, sx, sy + 16, UndeadRaceScale(current_screen_index * 7 + current_enemy)) : 0;
        DrawEnemySwing(hdc, sx, sy, face_dir, attack_swing, swing_step);
        if (undead) EndScaledDraw(hdc, mode);
    }
}

void DrawDebrisTwigs(HDC hdc) {
    HBRUSH b = CreateSolidBrush(RGB(110, 70, 50));
    for (int i = 0; i < DEBRIS_MAX; i++) {
        if (!twigs[i].active || twigs[i].screen_id != current_screen_index) continue;
        int sx, sy; GetIsoCoords(twigs[i].x, twigs[i].y, &sx, &sy); RECT r = {sx - 2, sy - 1, sx + 2, sy + 1}; FillRect(hdc, &r, b);
    }
    DeleteObject(b);
}

void DrawMerchantStoreFront(HDC hdc) {
    if (current_biome != BIOME_CASTLE) return;
    int sx, sy; GetIsoCoords(merchant_x, merchant_y, &sx, &sy);
    HBRUSH tent_b = CreateSolidBrush(RGB(220, 50, 40)); HGDIOBJ old = SelectObject(hdc, tent_b);
    POINT tent[] = {{sx - 24, sy - 12}, {sx, sy - 36}, {sx + 24, sy - 12}, {sx, sy}}; Polygon(hdc, tent, 4); SelectObject(hdc, old); DeleteObject(tent_b);
    HBRUSH merchant_legs = CreateSolidBrush(RGB(80, 60, 45));
    RECT ml = { sx - 4, sy - 6, sx - 1, sy + 3 }, mr = { sx + 1, sy - 6, sx + 4, sy + 3 };
    FillRect(hdc, &ml, merchant_legs); FillRect(hdc, &mr, merchant_legs); DeleteObject(merchant_legs);
    HBRUSH merchant_body = CreateSolidBrush(RGB(215, 180, 45)); HGDIOBJ prev = SelectObject(hdc, merchant_body);
    Ellipse(hdc, sx - 6, sy - 18, sx + 6, sy - 6); SelectObject(hdc, prev); DeleteObject(merchant_body);
}

// A small, charming villager silhouette reminiscent of classic Zelda-style
// townsfolk: a simple tunic, belt, bare arms, round head and a cap/hair style
// that varies per NPC so each villager in the settlement reads as a distinct
// little character instead of an identical color-swapped blob.
static int villager_facing; // 0 faces the camera, -1/1 looks left/right, 2 walks away
// The tool of whatever the NPC is busy with: broom, hoe, bucket, or the
// blacksmith's anvil, hammer and quench tub.
static void DrawNpcProp(HDC hdc, int sx, int sy, int i) {
    int act = NpcActivity(i), busy = NpcAtWork(i);
    fx t = world_tick;
    COLORREF wood = RGB(120, 85, 50);
    if (FolkTorch(i)) { // a watchman's or road warden's torch
        int fl = FxTrunc(FxAbs(FxSinTurn(FxTurn64((int64_t)FxBits(t) / 2 + FxI(i)))) * 2), hr, mn;
        PenLine(hdc, 3, wood, sx - 9, sy + 2, sx - 12, sy - 20);
        HBRUSH flame = CreateSolidBrush(RGB(255, 150, 40)), core = CreateSolidBrush(RGB(255, 230, 120));
        HGDIOBJ ob = SelectObject(hdc, flame), op = SelectObject(hdc, GetStockObject(NULL_PEN));
        Ellipse(hdc, sx - 17, sy - 31 - fl, sx - 7, sy - 18); SelectObject(hdc, core); Ellipse(hdc, sx - 14, sy - 26 - fl, sx - 10, sy - 19);
        SelectObject(hdc, ob); SelectObject(hdc, op); DeleteObject(flame); DeleteObject(core);
        GetGameClock(&hr, &mn);
        if (hr >= 18 || hr < 6) InjectDynamicGlowPass(hdc, sx - 12, sy - 22, 46, RGB(255, 170, 70), 70);
    }
    if (act == NPC_SWEEP) {
        int sw = busy ? FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(t) * 3 + FxI(i))) * 6) : 0;
        PenLine(hdc, 2, wood, sx + 5, sy - 6, sx + 3 + sw, sy + 12);
        PenLine(hdc, 4, RGB(205, 175, 90), sx + sw, sy + 13, sx + 7 + sw, sy + 13);
    } else if (act == NPC_FARM) {
        int up = busy ? FxTrunc(FxAbs(FxSinTurn(FxTurn64((int64_t)FxBits(t) * 2 + FxI(i)))) * 8) : 0;
        PenLine(hdc, 2, wood, sx + 6, sy - 8 - up, sx + 10, sy + 10 - up);
        PenLine(hdc, 3, RGB(150, 150, 155), sx + 8, sy + 10 - up, sx + 14, sy + 10 - up);
    } else if (act == NPC_WATER) { // iso: +x and -y face screen-right, so the rod points the way they face
        int d = village_npcs[i].direction, s = d == FACE_RIGHT || d == FACE_UP ? 1 : -1, px = sx - s * 10;
        int fy = d == FACE_UP || d == FACE_LEFT ? -6 : 10; // the float lands on the water tile: screen-up for north and west
        HBRUSH pail = CreateSolidBrush(RGB(140, 140, 150)); RECT r = { px - 3, sy + 3, px + 4, sy + 10 }; FillRect(hdc, &r, pail); DeleteObject(pail);
        PenLine(hdc, 1, RGB(70, 70, 75), px - 3, sy + 3, px, sy - 1); PenLine(hdc, 1, RGB(70, 70, 75), px, sy - 1, px + 3, sy + 3);
        if (NpcAtWork(i)) { // fishing from the shore, the pail on the land side for the catch
            HBRUSH w = CreateSolidBrush(RGB(70, 140, 220)); RECT wr = { px - 2, sy + 3, px + 3, sy + 5 }; FillRect(hdc, &wr, w); DeleteObject(w);
            int bob = FxTrunc(FxAbs(FxSinTurn(FxTurn64((int64_t)FxBits(t) + FxI(i)))) * 2);
            PenLine(hdc, 2, wood, sx + s * 2, sy - 2, sx + s * 14, sy - 16);
            PenLine(hdc, 1, RGB(225, 225, 230), sx + s * 14, sy - 16, sx + s * 20, sy + fy + bob);
            HBRUSH fl = CreateSolidBrush(RGB(220, 40, 30)); RECT fr = { sx + s * 20 - 2, sy + fy - 1 + bob, sx + s * 20 + 2, sy + fy + 2 + bob }; FillRect(hdc, &fr, fl); DeleteObject(fl);
        }
    } else if (act == NPC_BUILD) { // a builder's mallet, knocking the frame together
        int up = busy ? FxTrunc(FxAbs(FxSinTurn(FxTurn64((int64_t)FxBits(t) * 2 + FxI(i)))) * 10) : 0;
        PenLine(hdc, 2, wood, sx + 4, sy - 2, sx + 11, sy - 12 + up);
        HBRUSH mh = CreateSolidBrush(RGB(96, 70, 46)); RECT h = { sx + 8, sy - 17 + up, sx + 15, sy - 11 + up }; FillRect(hdc, &h, mh); DeleteObject(mh);
    } else if (act == NPC_CHOP || act == NPC_MINE) { // an axe or a pick, swung at the tree or the rock
        int up = busy ? FxTrunc(FxAbs(FxSinTurn(FxTurn64((int64_t)FxBits(t) * 2 + FxI(i)))) * 10) : 0;
        PenLine(hdc, 2, wood, sx + 4, sy - 2, sx + 12, sy - 14 + up);
        if (act == NPC_CHOP) { HBRUSH ax = CreateSolidBrush(RGB(170, 170, 180)); RECT h = { sx + 10, sy - 19 + up, sx + 16, sy - 12 + up }; FillRect(hdc, &h, ax); DeleteObject(ax); }
        else PenLine(hdc, 2, RGB(150, 150, 160), sx + 6, sy - 16 + up, sx + 18, sy - 11 + up);
    } else if (act == NPC_HAMMER) {
        HBRUSH iron = CreateSolidBrush(RGB(55, 55, 62)), tub = CreateSolidBrush(RGB(60, 110, 170));
        RECT top = { sx + 10, sy + 4, sx + 24, sy + 9 }, base = { sx + 14, sy + 9, sx + 20, sy + 15 }, water = { sx + 24, sy + 8, sx + 33, sy + 15 };
        FillRect(hdc, &top, iron); FillRect(hdc, &base, iron); FillRect(hdc, &water, tub);
        fx ph = FxMod(t + FxI(i * 3), FxI(14));
        if (ph < FxI(11)) { // hammering the glowing bar
            HBRUSH hot = CreateSolidBrush(RGB(255, 140, 40)); RECT bar = { sx + 14, sy + 2, sx + 21, sy + 4 }; FillRect(hdc, &bar, hot); DeleteObject(hot);
            fx sw = FxSin(ph * 4);
            int hx = sx + 15, hy = sy - (sw > FxI(0) ? FxTrunc(sw * 10) : 0);
            PenLine(hdc, 2, wood, sx + 6, sy - 4, hx, hy);
            RECT head = { hx - 3, hy - 3, hx + 3, hy + 1 }; FillRect(hdc, &head, iron);
            if (sw < -FX(0.7)) for (int k = 0; k < 5; k++) SetPixel(hdc, sx + 17 + (k * 7 % 9) - 4, sy - 1 - (k * 5 % 6), RGB(255, 210, 80));
        } else for (int k = 0; k < 3; k++) { // quenching: steam off the tub
            int rise = FxTrunc((ph - FxI(11)) * 9) + k * 6;
            HBRUSH steam = CreateSolidBrush(RGB(225, 225, 230)); HGDIOBJ o = SelectObject(hdc, steam), op = SelectObject(hdc, GetStockObject(NULL_PEN));
            Ellipse(hdc, sx + 26 + k * 2, sy + 2 - rise, sx + 32 + k * 2, sy + 7 - rise);
            SelectObject(hdc, o); SelectObject(hdc, op); DeleteObject(steam);
        }
        DeleteObject(iron); DeleteObject(tub);
    }
}

// What marks a master out: a staff, and a hood or hat of their tradition.
static void DrawTutorGarb(HDC hdc, int sx, int sy) {
    int k = TutorKindHere();
    COLORREF wood = RGB(110, 82, 54);
    if (k != 1 && k != 5) PenLine(hdc, 2, wood, sx + 10, sy + 12, sx + 10, sy - 24); // a staff (not the dojo master or the warrior)
    HBRUSH b = 0; HGDIOBJ ob, op = SelectObject(hdc, GetStockObject(NULL_PEN));
    if (k == 0) { // necromancer: a dark hood and a skull atop the staff
        POINT h[3] = { { sx - 7, sy - 13 }, { sx, sy - 28 }, { sx + 7, sy - 13 } };
        b = CreateSolidBrush(RGB(48, 40, 54)); ob = SelectObject(hdc, b); Polygon(hdc, h, 3); SelectObject(hdc, ob); DeleteObject(b);
        b = CreateSolidBrush(RGB(225, 220, 200)); ob = SelectObject(hdc, b); Ellipse(hdc, sx + 7, sy - 30, sx + 13, sy - 24); SelectObject(hdc, ob); DeleteObject(b);
    } else if (k == 1) PenLine(hdc, 2, RGB(170, 40, 36), sx - 6, sy - 18, sx + 6, sy - 18); // dojo: a red headband
    else if (k == 3 || k == 4) { // wizard: a tall grey-blue hat with an orb on the staff; witch: a broad green one
        POINT h[3] = { { sx - (k == 4 ? 10 : 7), sy - 17 }, { sx + 1, sy - (k == 4 ? 31 : 36) }, { sx + (k == 4 ? 10 : 7), sy - 17 } };
        b = CreateSolidBrush(k == 4 ? RGB(46, 70, 44) : RGB(70, 78, 110)); ob = SelectObject(hdc, b); Polygon(hdc, h, 3); SelectObject(hdc, ob); DeleteObject(b);
        if (k == 3) { b = CreateSolidBrush(RGB(150, 200, 230)); ob = SelectObject(hdc, b); Ellipse(hdc, sx + 7, sy - 29, sx + 13, sy - 23); SelectObject(hdc, ob); DeleteObject(b); }
    } else if (k == 5) { // old warrior: an iron cap and a sword at his side
        b = CreateSolidBrush(RGB(120, 120, 126)); ob = SelectObject(hdc, b); Chord(hdc, sx - 7, sy - 24, sx + 7, sy - 12, sx + 7, sy - 18, sx - 7, sy - 18); SelectObject(hdc, ob); DeleteObject(b);
        PenLine(hdc, 2, RGB(170, 172, 180), sx - 8, sy + 2, sx - 13, sy + 16);
    } else { // hermit and elders: a long white beard
        b = CreateSolidBrush(RGB(225, 222, 214)); ob = SelectObject(hdc, b); Ellipse(hdc, sx - 4, sy - 12, sx + 4, sy - 2); SelectObject(hdc, ob); DeleteObject(b);
    }
    SelectObject(hdc, op);
}

void DrawZeldaStyleVillager(HDC hdc, int sx, int sy, int npc_index, fx scale) {
    if (village_dwarves) scale = FxMul(scale, FX(0.85)); // dwarf holds: short, stocky and bearded
    if (village_elves) scale = FxMul(scale, FX(1.08)); // elves: a little taller
#define VS(v) FxTrunc((v) * scale)
    static const COLORREF tunic_palette[] = { RGB(78, 128, 72), RGB(166, 88, 62), RGB(86, 104, 146), RGB(182, 150, 80) }; // earthy, like the reference video
    static const COLORREF hair_palette[] = { RGB(80, 55, 35), RGB(230, 210, 120), RGB(40, 40, 45), RGB(150, 70, 40) };
    COLORREF tunic = tunic_palette[npc_index % 4];
    COLORREF hair = hair_palette[(npc_index + 1) % 4];
    COLORREF skin = RGB(226, 188, 152);

    // Two legs in dark trousers with little boots under the tunic.
    HBRUSH leg_b = CreateSolidBrush(RGB(70, 60, 55));
    RECT leg_l = { sx - VS(4), sy + VS(5), sx - VS(1), sy + VS(12) };
    RECT leg_r = { sx + VS(1), sy + VS(5), sx + VS(4), sy + VS(12) };
    FillRect(hdc, &leg_l, leg_b); FillRect(hdc, &leg_r, leg_b); DeleteObject(leg_b);
    HBRUSH boot_b = CreateSolidBrush(RGB(90, 65, 45));
    RECT boot_l = { sx - VS(5), sy + VS(11), sx - VS(1), sy + VS(14) };
    RECT boot_r = { sx + VS(1), sy + VS(11), sx + VS(5), sy + VS(14) };
    FillRect(hdc, &boot_l, boot_b); FillRect(hdc, &boot_r, boot_b); DeleteObject(boot_b);

    // Simple tunic-shaped torso, slightly tapered like a classic adventure outfit.
    HBRUSH tunic_b = CreateSolidBrush(tunic); HGDIOBJ old = SelectObject(hdc, tunic_b);
    POINT body[] = { {sx - VS(6), sy + VS(6)}, {sx - VS(4), sy - VS(6)}, {sx + VS(4), sy - VS(6)}, {sx + VS(6), sy + VS(6)} };
    Polygon(hdc, body, 4);
    SelectObject(hdc, old); DeleteObject(tunic_b);
    // Two-tone shading: the side away from the light is a shade darker, like Tunic's flat-lit figures.
    HBRUSH shade_b = CreateSolidBrush(RGB(GetRValue(tunic) * 3 / 4, GetGValue(tunic) * 3 / 4, GetBValue(tunic) * 3 / 4));
    HGDIOBJ old_shade = SelectObject(hdc, shade_b), old_pen = SelectObject(hdc, GetStockObject(NULL_PEN));
    POINT half[] = { {sx + VS(1), sy - VS(6)}, {sx + VS(4), sy - VS(6)}, {sx + VS(6), sy + VS(6)}, {sx + VS(2), sy + VS(6)} };
    Polygon(hdc, half, 4);
    SelectObject(hdc, old_pen); SelectObject(hdc, old_shade); DeleteObject(shade_b);

    HBRUSH belt_b = CreateSolidBrush(RGB(90, 65, 40));
    RECT belt = { sx - VS(5), sy + VS(1), sx + VS(5), sy + VS(3) };
    FillRect(hdc, &belt, belt_b); DeleteObject(belt_b);

    // Bare arms held at the sides.
    HBRUSH skin_b = CreateSolidBrush(skin);
    RECT arm_l = { sx - VS(8), sy - VS(4), sx - VS(5), sy + VS(3) };
    RECT arm_r = { sx + VS(5), sy - VS(4), sx + VS(8), sy + VS(3) };
    FillRect(hdc, &arm_l, skin_b); FillRect(hdc, &arm_r, skin_b);

    // Round, friendly head.
    HGDIOBJ old_head = SelectObject(hdc, skin_b);
    Ellipse(hdc, sx - VS(4), sy - VS(14), sx + VS(4), sy - VS(6));
    SelectObject(hdc, old_head); DeleteObject(skin_b);

    // Hair for half the villagers, a simple pointed cap for the other half -
    // a cheap but effective way to give every NPC its own silhouette.
    HBRUSH hair_b = CreateSolidBrush(hair); old = SelectObject(hdc, hair_b);
    if (npc_index % 2 == 0) {
        POINT cap[] = { {sx - VS(5), sy - VS(11)}, {sx, sy - VS(19)}, {sx + VS(5), sy - VS(11)} };
        Polygon(hdc, cap, 3);
    } else {
        Ellipse(hdc, sx - VS(5), sy - VS(15), sx + VS(5), sy - VS(10));
    }
    if (villager_facing == 2) Ellipse(hdc, sx - VS(4), sy - VS(14), sx + VS(4), sy - VS(7)); // back of the head
    SelectObject(hdc, old); DeleteObject(hair_b);
    if (village_dwarves && villager_facing != 2) {
        HBRUSH beard = CreateSolidBrush(hair); HGDIOBJ ob = SelectObject(hdc, beard);
        POINT bd[] = { { sx - VS(4), sy - VS(9) }, { sx + VS(4), sy - VS(9) }, { sx, sy - VS(1) } };
        Polygon(hdc, bd, 3); SelectObject(hdc, ob); DeleteObject(beard);
    }
    if (villager_facing != 2) {
        HBRUSH eye = CreateSolidBrush(RGB(30, 25, 25));
        int ex = sx + villager_facing * FxTrunc(FxMul(FX(1.5), scale));
        RECT el = { ex - FxTrunc(FxMul(FX(2.5), scale)), sy - VS(10), ex - VS(1), sy - FxTrunc(FxMul(FX(8.5), scale)) }, er = { ex + VS(1), sy - VS(10), ex + FxTrunc(FxMul(FX(2.5), scale)), sy - FxTrunc(FxMul(FX(8.5), scale)) };
        FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
    }
#undef VS
}

static POINT IsoAt(fx x, fx y, int z) {
    int sx, sy; GetIsoCoords(x, y, &sx, &sy);
    POINT p = { sx, sy - z };
    return p;
}

// A village home as a solid isometric cottage: two lit walls (the gable end
// and the long front with the door), a thatched roof over a ridge, a chimney,
// and windows that glow at night. Its footprint is exactly the solid area.
static void DrawIsoHome(HDC hdc, fx cx, fx cy, int i) {
    fx x0 = cx - HOME_HALF_X, x1 = cx + HOME_HALF_X, y0 = cy - HOME_HALF_Y, y1 = cy + HOME_HALF_Y, e = FX(0.15);
    int elf = village_elves && i < 4, dwarf = village_dwarves && i < 4;
    const int H = dwarf ? 50 : 58, R = elf ? 126 : dwarf ? 88 : 104; // elven homes: steep green roofs on pale stone; dwarf homes: low slate on grey stone
    int night = FxAbs(FxSin(day_night_cycle_accumulator)) < FX(0.35);
    static const COLORREF roofs[4] = { RGB(196, 152, 74), RGB(170, 70, 50), RGB(120, 110, 100), RGB(186, 140, 70) };
    static const COLORREF elf_roofs[4] = { RGB(70, 130, 110), RGB(92, 140, 118), RGB(62, 116, 122), RGB(100, 134, 94) };
    static const COLORREF dwarf_roofs[4] = { RGB(84, 88, 98), RGB(100, 92, 86), RGB(72, 80, 90), RGB(106, 98, 86) };
    COLORREF roof = elf ? elf_roofs[i & 3] : dwarf ? dwarf_roofs[i & 3] : i < 4 ? roofs[i & 3] : HomeRoofColor(player_home[4]), roof_back = RGB(GetRValue(roof) * 4 / 5, GetGValue(roof) * 4 / 5, GetBValue(roof) * 4 / 5);
    COLORREF timber = elf ? RGB(118, 140, 112) : dwarf ? RGB(66, 54, 44) : RGB(95, 62, 36), glass = night ? RGB(255, 205, 110) : RGB(150, 185, 210);
    POINT back[] = { IsoAt(x0 - e, y0 - e, H - 6), IsoAt(x1 + e, y0 - e, H - 6), IsoAt(x1 + e, cy, R), IsoAt(x0 - e, cy, R) };
    BrushPoly(hdc, roof_back, back, 4);
    POINT chim[] = { IsoAt(x0 + FX(0.45), y0 + FX(0.3), 76), IsoAt(x0 + FX(0.75), y0 + FX(0.3), 76), IsoAt(x0 + FX(0.75), y0 + FX(0.3), 122), IsoAt(x0 + FX(0.45), y0 + FX(0.3), 122) };
    BrushPoly(hdc, RGB(125, 125, 130), chim, 4);
    POINT gable[] = { IsoAt(x1, y0, 0), IsoAt(x1, y1, 0), IsoAt(x1, y1, H), IsoAt(x1, cy, R), IsoAt(x1, y0, H) };
    BrushPoly(hdc, elf ? RGB(184, 184, 172) : dwarf ? RGB(122, 116, 108) : RGB(170, 130, 88), gable, 5);
    POINT front[] = { IsoAt(x0, y1, 0), IsoAt(x1, y1, 0), IsoAt(x1, y1, H), IsoAt(x0, y1, H) };
    BrushPoly(hdc, elf ? RGB(212, 210, 196) : dwarf ? RGB(150, 142, 130) : i < 4 ? RGB(208, 172, 122) : HomeWallColor(player_home[4]), front, 4);
    POINT a = IsoAt(x0, y1, H / 2), b = IsoAt(x1, y1, H / 2), c0 = IsoAt(x1, y1, 0), c1 = IsoAt(x1, y1, H);
    PenLine(hdc, 2, timber, a.x, a.y, b.x, b.y);
    PenLine(hdc, 3, timber, c0.x, c0.y, c1.x, c1.y);
    POINT door[] = { IsoAt(cx - FX(0.2), y1, 0), IsoAt(cx + FX(0.2), y1, 0), IsoAt(cx + FX(0.2), y1, 38), IsoAt(cx - FX(0.2), y1, 38) };
    BrushPoly(hdc, RGB(80, 52, 32), door, 4);
    POINT w1[] = { IsoAt(x0 + FX(0.25), y1, 34), IsoAt(x0 + FX(0.6), y1, 34), IsoAt(x0 + FX(0.6), y1, 50), IsoAt(x0 + FX(0.25), y1, 50) };
    POINT w2[] = { IsoAt(x1, cy - FX(0.22), 26), IsoAt(x1, cy + FX(0.22), 26), IsoAt(x1, cy + FX(0.22), 44), IsoAt(x1, cy - FX(0.22), 44) };
    BrushPoly(hdc, glass, w1, 4); BrushPoly(hdc, glass, w2, 4);
    POINT fr[] = { IsoAt(x0 - e, y1 + e, H - 6), IsoAt(x1 + e, y1 + e, H - 6), IsoAt(x1 + e, cy, R), IsoAt(x0 - e, cy, R) };
    BrushPoly(hdc, roof, fr, 4);
    PenLine(hdc, 2, roof_back, fr[3].x, fr[3].y, fr[2].x, fr[2].y);
}

// A bobbing gold "!" over someone with urgent news or a job to hand in.
static void DrawUrgentMark(HDC hdc, int x, int y) {
    int t = (int)(GetTickCount() / 70 % 16); y -= (t < 8 ? t : 16 - t) / 2;
    HPEN ink = CreatePen(PS_SOLID, 1, RGB(40, 24, 8)); HBRUSH gold = CreateSolidBrush(RGB(255, 214, 60));
    HGDIOBJ op = SelectObject(hdc, ink), ob = SelectObject(hdc, gold);
    POINT bar[4] = { { x - 4, y - 18 }, { x + 4, y - 18 }, { x + 2, y - 6 }, { x - 2, y - 6 } };
    Polygon(hdc, bar, 4);
    Ellipse(hdc, x - 3, y - 4, x + 3, y + 2);
    SelectObject(hdc, op); SelectObject(hdc, ob); DeleteObject(ink); DeleteObject(gold);
}

// A home the hero is behind leaves a hole round them (a VDP1 window on the
// Saturn), so they show through, and is drawn whole again once they step out.
static void DrawHomeCut(HDC hdc, fx cx, fx cy, int i) {
    fx hfx = player_x + HOME_FEET_OFFSET, fy = player_y + HOME_FEET_OFFSET;
    int behind = hfx + fy <= cx + cy + FX(0.3) && hfx + fy > cx + cy - FxI(5) && FxAbs((hfx - fy) - (cx - cy)) < HOME_HALF_X + HOME_HALF_Y + FX(0.7);
    if (!behind || AfkViewActive()) { DrawIsoHome(hdc, cx, cy, i); return; }
    int hx, hy; GetIsoCoords(player_x, player_y, &hx, &hy);
    HRGN keep = CreateRectRgn(0, 0, WINDOW_WIDTH, WINDOW_HEIGHT), hole = CreateEllipticRgn(hx - 22, hy - 64, hx + 22, hy + 8);
    CombineRgn(keep, keep, hole, RGN_DIFF);
    int saved = SaveDC(hdc);
    SelectClipRgn(hdc, keep);
    DrawIsoHome(hdc, cx, cy, i);
    RestoreDC(hdc, saved);
    DeleteObject(keep); DeleteObject(hole);
}

void DrawVillage(HDC hdc) {
    fx hcx, hcy;
    UpdatePlayerHome();
    DrawVillageGrowth(hdc);
    if (VillageHomeCentre(4, &hcx, &hcy)) {
        DrawHomeCut(hdc, hcx, hcy, 4);
        fx hfx = player_x + HOME_FEET_OFFSET, fy = player_y + HOME_FEET_OFFSET;
        if (hfx + fy > hcx + hcy + FX(0.3) && FxAbs((hfx - fy) - (hcx - hcy)) < HOME_HALF_X + HOME_HALF_Y + FX(0.7)) DrawHeroAsset(hdc);
    }
    if (VillageHomeCentre(0, &hcx, &hcy)) {
        for (int i = 0; i < 4; i++) if (VillageHomeCentre(i, &hcx, &hcy)) DrawHomeCut(hdc, hcx, hcy, i);
        // The hero is drawn again when standing in front of a home.
        fx hfx = player_x + HOME_FEET_OFFSET, fy = player_y + HOME_FEET_OFFSET;
        for (int i = 0; i < 4; i++)
            if (VillageHomeCentre(i, &hcx, &hcy) && hfx + fy > hcx + hcy + FX(0.3) && FxAbs((hfx - fy) - (hcx - hcy)) < HOME_HALF_X + HOME_HALF_Y + FX(0.7)) { DrawHeroAsset(hdc); break; }
    } else if (current_biome == BIOME_CASTLE || VillageStageHere() == 0) {
        int sx, sy; GetIsoCoords(FxI(11 + MAP_MID), FxI(14 + MAP_MID), &sx, &sy);
        HBRUSH stall = CreateSolidBrush(RGB(170, 115, 65));
        RECT stall_body = { sx - 18, sy - 8, sx + 18, sy + 5 }; FillRect(hdc, &stall_body, stall); DeleteObject(stall);
        HBRUSH canopy = CreateSolidBrush(RGB(70, 115, 155)); HGDIOBJ old = SelectObject(hdc, canopy);
        POINT roof[] = { {sx - 22, sy - 8}, {sx - 17, sy - 20}, {sx + 17, sy - 20}, {sx + 22, sy - 8} };
        Polygon(hdc, roof, 4); SelectObject(hdc, old); DeleteObject(canopy);
    }
    // Every NPC (village and castle) uses the detailed villager figure at the
    // hero's scale. Their lines go to the action log in the upper left; only a
    // "..." bubble is drawn over the head of an NPC close enough to talk to.
    DrawWishingWell(hdc);
    const fx NPC_SCALE = FX(1.2);
    for (int i = 0; i < village_npc_count; i++) {
        if (village_npcs[i].type == NPC_GONE) continue;
        int sx, sy; GetIsoCoords(village_npcs[i].x, village_npcs[i].y, &sx, &sy);
        int look = i;
        if (village_npcs[i].type == 1) look = 3;          // merchant: gold tunic
        else if (village_npcs[i].type == 2) look = 2 + 4 * i; // guards: blue tunic
        else if (village_npcs[i].type >= 6) look = village_npcs[i].type; // king, beggar, banker
        if (village_npcs[i].type == 8) DrawAltar(hdc, sx, sy, TownDeity());
        else {
            int d = village_npcs[i].direction; // iso: +y walks screen-left, +x screen-right; up/left turn their backs
            villager_facing = d == FACE_DOWN ? -1 : d == FACE_RIGHT ? 1 : 2;
            DrawZeldaStyleVillager(hdc, sx, sy, look, i == StoryKidNpc() ? FX(0.85) : NPC_SCALE); // little Pip is a child
            villager_facing = 0;
            DrawNpcProp(hdc, sx, sy, i);
            if (village_npcs[i].type == TUTOR_NPC) DrawTutorGarb(hdc, sx, sy);
        }
        if (village_npcs[i].type == 6) DrawCrown(hdc, sx, sy - FxTrunc(19 * NPC_SCALE) - 2, 6);
        int near_talk = IsNearPoint(village_npcs[i].x, village_npcs[i].y, FxI(2));
        if (!near_talk && (StoryNpcUrgent(i) || QuestUrgentFor(i))) DrawUrgentMark(hdc, sx, sy - FxTrunc(19 * NPC_SCALE) - 10);
        if (near_talk) {
            int top = sy - FxTrunc(19 * NPC_SCALE) - 20;
            HBRUSH white = CreateSolidBrush(RGB(245, 240, 215)); HGDIOBJ old_b = SelectObject(hdc, white);
            HPEN edge = CreatePen(PS_SOLID, 1, RGB(60, 55, 45)); HGDIOBJ old_p = SelectObject(hdc, edge);
            RoundRect(hdc, sx - 14, top, sx + 14, top + 14, 6, 6);
            SelectObject(hdc, old_p); DeleteObject(edge); SelectObject(hdc, old_b); DeleteObject(white);
            RECT bubble = { sx - 14, top - 3, sx + 14, top + 14 };
            SetBkMode(hdc, TRANSPARENT); SetTextColor(hdc, RGB(25, 25, 25));
            DrawText(hdc, "...", 3, &bubble, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        }
    }
}

static void DrawSummonedSkeleton(HDC hdc, int sx, int sy, int face_dir) {
    COLORREF bone = RGB(230, 228, 215);
    int step = FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 6)) * 2);
    PenLine(hdc, 2, bone, sx - 3, sy + 8, sx - 3 + step, sy + 19);
    PenLine(hdc, 2, bone, sx + 3, sy + 8, sx + 3 - step, sy + 19);
    PenLine(hdc, 2, bone, sx, sy - 2, sx, sy + 9);
    for (int r = 0; r < 3; r++) PenLine(hdc, 1, bone, sx - 5, sy + r * 3, sx + 5, sy + r * 3);
    PenLine(hdc, 2, bone, sx, sy + 1, sx + face_dir * 9, sy + 4);
    PenLine(hdc, 2, RGB(170, 175, 185), sx + face_dir * 9, sy + 4, sx + face_dir * 15, sy - 6);
    BrushEllipse(hdc, bone, sx - 5, sy - 11, sx + 5, sy - 1);
    HBRUSH eye = CreateSolidBrush(RGB(30, 25, 35));
    RECT el = { sx - 3 + face_dir, sy - 8, sx - 1 + face_dir, sy - 6 }, er = { sx + 1 + face_dir, sy - 8, sx + 3 + face_dir, sy - 6 };
    FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
}

static void DrawGhostShape(HDC hdc, int sx, int sy, int face_dir) {
    sy += FxTrunc(FxSinTurn(FxTurn64((int64_t)FxBits(world_tick) * 3)) * 3) - 4;
    COLORREF mist = RGB(200, 225, 240);
    BrushEllipse(hdc, mist, sx - 8, sy - 12, sx + 8, sy + 6);
    POINT tail[] = { {sx - 8, sy}, {sx + 8, sy}, {sx + 6, sy + 14}, {sx + 2, sy + 9}, {sx - 2, sy + 15}, {sx - 6, sy + 9} };
    BrushPoly(hdc, mist, tail, 6);
    HBRUSH eye = CreateSolidBrush(RGB(40, 50, 70));
    RECT el = { sx - 4 + face_dir * 2, sy - 6, sx - 1 + face_dir * 2, sy - 2 }, er = { sx + 1 + face_dir * 2, sy - 6, sx + 4 + face_dir * 2, sy - 2 };
    FillRect(hdc, &el, eye); FillRect(hdc, &er, eye); DeleteObject(eye);
}

// The ghost is drawn onto a copy of the background, then blended back at
// about 40% so the scene clearly shows through it.
static void DrawSummonedGhost(HDC hdc, int sx, int sy, int face_dir) {
    const int W = 32, H = 40, ox = sx - 16, oy = sy - 22;
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, W, H);
    HGDIOBJ old_bmp = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, W, H, hdc, ox, oy, SRCCOPY);
    DrawGhostShape(mem, 16, 22, face_dir);
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 105, 0 };
    AlphaBlend(hdc, ox, oy, W, H, mem, 0, 0, W, H, bf);
    SelectObject(mem, old_bmp); DeleteObject(bmp); DeleteDC(mem);
}

void DrawSummonedZombie(HDC hdc) {
    if (!summoned_zombie.active) return;
    int sx, sy; GetIsoCoords(summoned_zombie.x, summoned_zombie.y, &sx, &sy);
    int rise = (summoned_zombie.raise_frame < 6) ? 12 - summoned_zombie.raise_frame * 2 : 0;
    sy += rise;
    // The summoned minion always walks with its arms held straight out,
    // reaching toward the enemy it is hunting (or ahead, if there is none).
    int face_dir = 1;
    if (enemy_hearts > FxI(0)) { int ex, ey; GetIsoCoords(enemy_x, enemy_y, &ex, &ey); face_dir = (ex >= sx) ? 1 : -1; }
    // Attack lunge for the first few frames after each blow it lands.
    int full = summoned_zombie.type == SUMMON_GHOST ? 24 : 30, since = full - summoned_zombie.attack_cooldown;
    if (summoned_zombie.attack_cooldown > 0 && since < 8) sx += face_dir * (since < 4 ? since : 8 - since) * 3;
    // Summons stand as tall as the hero's race (gnome dead are small, elves tall).
    fx k = FxDiv(player_height_m, FX(1.82)); if (k < FX(0.55)) k = FX(0.55);
    int old_mode = BeginScaledDraw(hdc, sx, sy + 16, k);
    if (summoned_zombie.type == SUMMON_SKELETON) DrawSummonedSkeleton(hdc, sx, sy, face_dir);
    else if (summoned_zombie.type == SUMMON_GHOST) DrawSummonedGhost(hdc, sx, sy, face_dir);
    else DrawZombieBody(hdc, sx, sy, FxTrunc(summoned_zombie.x * 11 + summoned_zombie.y * 5), face_dir, 1, RGB(150, 170, 130));
    EndScaledDraw(hdc, old_mode);
}
