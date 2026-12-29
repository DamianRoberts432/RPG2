"""Turn the pine artwork in art/ into the game's 4bpp pine sprites (pine_sprites.c).

Each of the 15 pines is cut from the rendered sheet (art/pines_rendered.png),
stood upright (the scan has the tips pointing right), and given a little of the
hand-drawn sheet's pencil texture (art/pines_hand.png). Short stray needles
poke past the outline at the tier tips. Each sprite is quantised to 15 colours
plus transparent: one Saturn VDP1 16-colour CLUT sprite, palette in RGB555.
Run from the repo root:  python tools/pine_sprites.py [preview.png]
"""
import sys
from PIL import Image, ImageFilter

SPRITE_H = 56  # drawn at this height for a full-grown pine; giants are scaled up
SMOOTH = 7  # median size that irons the render's crayon strokes into flat, computer-shaded facets

def is_bg(p):
    r, g, b = p[:3]
    if lum(p) > 185 and g - r < 30: return True  # paper, and the render's pale smudges past the outline
    return min(r, g, b) > 205 and max(r, g, b) - min(r, g, b) < 28

def components(img, step=4):
    """Bounding boxes of the trees, found on a 1/step grid of the sheet."""
    w, h = img.size[0] // step, img.size[1] // step
    small = img.resize((w, h))
    px = small.load()
    seen = bytearray(w * h)
    boxes = []
    for y in range(h):
        for x in range(w):
            if seen[y * w + x] or is_bg(px[x, y]): continue
            stack = [(x, y)]; seen[y * w + x] = 1
            x0 = x1 = x; y0 = y1 = y; n = 0
            while stack:
                cx, cy = stack.pop(); n += 1
                x0, x1, y0, y1 = min(x0, cx), max(x1, cx), min(y0, cy), max(y1, cy)
                for nx, ny in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                    if 0 <= nx < w and 0 <= ny < h and not seen[ny * w + nx] and not is_bg(px[nx, ny]):
                        seen[ny * w + nx] = 1; stack.append((nx, ny))
            if n > 60:
                boxes.append(((x0 - 2) * step, (y0 - 2) * step, (x1 + 3) * step, (y1 + 3) * step))
    # reading order: by column (left to right), then down the page
    boxes.sort(key=lambda b: (b[0] // 300, b[1]))
    return boxes

def lum(p): return (p[0] * 77 + p[1] * 150 + p[2] * 29) >> 8

def tree_rgba(rendered, hand, box):
    """The tree upright, as RGBA: rendered colour, hand pencil grain, hand lines past the outline."""
    r = rendered.crop(box).rotate(90, expand=True)
    h = hand.crop(box).rotate(90, expand=True)
    hb = h.filter(ImageFilter.GaussianBlur(5))
    out = Image.new('RGBA', r.size, (0, 0, 0, 0))
    rp, hp, bp, op = r.load(), h.load(), hb.load(), out.load()
    W, H = r.size
    inside = [[not is_bg(rp[x, y]) for x in range(W)] for y in range(H)]
    cells = [rp[x, y] for y in range(0, H, 3) for x in range(0, W, 3) if inside[y][x]]
    if cells and sum(c[1] - c[0] for c in cells) / len(cells) < 25:  # the render came out grey-olive: keep the sketch's greens
        rp = hp; r = h
        inside = [[inside[y][x] and not is_bg(hp[x, y]) for x in range(W)] for y in range(H)]
    cp = r.filter(ImageFilter.MedianFilter(SMOOTH)).load()  # smooth the colour into clean facets, keeping the tier edges
    for y in range(H):
        for x in range(W):
            if inside[y][x]:
                grain = (lum(hp[x, y]) - lum(bp[x, y])) * 2 // 10  # a faint trace of the pencil strokes, not the sketch's colours
                c = rp[x, y] if lum(rp[x, y]) < lum(cp[x, y]) - 45 else cp[x, y]  # the dark tier lines stay crisp
                op[x, y] = (max(0, min(255, c[0] + grain)), max(0, min(255, c[1] + grain)), max(0, min(255, c[2] + grain)), 255)
            elif not is_bg(hp[x, y]) and lum(hp[x, y]) < 90:  # a pencil line past the rendered edge: keep it if it is near
                near = any(inside[yy][xx] for yy in range(max(0, y - 2), min(H, y + 3)) for xx in range(max(0, x - 2), min(W, x + 3)))
                if near:
                    c = hp[x, y]; op[x, y] = (c[0] * 6 // 10, c[1] * 7 // 10, c[2] * 6 // 10, 255)
    bb = out.getbbox()
    return out.crop(bb) if bb else out

def shrink(tree):
    w = max(8, round(tree.size[0] * SPRITE_H / tree.size[1]))
    s = tree.convert('RGBa').resize((w, SPRITE_H), Image.LANCZOS).convert('RGBA')
    pad = Image.new('RGBA', (w + 6, SPRITE_H), (0, 0, 0, 0)); pad.paste(s, (3, 0))  # room for stray needles
    px = pad.load()
    for y in range(SPRITE_H):
        for x in range(pad.size[0]):
            r, g, b, a = px[x, y]
            px[x, y] = (r, g, b, 255) if a >= 110 else (0, 0, 0, 0)
    return pad

def stray_needles(spr, seed):
    """A few one-pixel needles poking out and down from the tier tips, like the sketch's stray lines."""
    px = spr.load(); W, H = spr.size
    def edges(y):
        xs = [x for x in range(W) if px[x, y][3]]
        return (xs[0], xs[-1]) if xs else None
    rows = [edges(y) for y in range(H)]
    width = [e[1] - e[0] if e else -1 for e in rows]
    for y in range(H // 5, H - 6):
        if not rows[y] or width[y] < max(width[max(0, y - 2):y + 3]): continue
        k = (seed * 31 + y * 7) % 5
        if (seed + y) % 3: continue  # only now and then
        for side in (-1, 1):
            x = rows[y][0] if side < 0 else rows[y][1]
            c = px[x, y]; c = (c[0] * 7 // 10, c[1] * 7 // 10, c[2] * 7 // 10, 255)
            length = 1 + (k + (side > 0)) % 2
            for i in range(1, length + 1):
                nx, ny = x + side * i, y + (i + 1) // 2
                if 0 <= nx < W and ny < H and not px[nx, ny][3]: px[nx, ny] = c

def quantise(spr):
    W, H = spr.size; W8 = (W + 7) // 8 * 8  # VDP1 sprites are a multiple of 8 pixels wide
    px = spr.load()
    def trunk(x, y): c = px[x, y]; return y >= H - 9 and c[0] > c[1] + 4
    opaque = [px[x, y][:3] for y in range(H) for x in range(W) if px[x, y][3] and not trunk(x, y)]
    flat = Image.new('RGB', (len(opaque), 1)); flat.putdata(opaque)
    q = flat.quantize(14, method=Image.MEDIANCUT)  # 14 greens, the last entry is the trunk's brown
    pal = q.getpalette()[:42]; idx = list(q.get_flattened_data() if hasattr(q, 'get_flattened_data') else q.getdata())
    def needles(x, y): return 0 <= x < W and 0 <= y < H and px[x, y][3] and not trunk(x, y)
    cols = [tuple(pal[i * 3:i * 3 + 3]) for i in range(14)]
    grid, k = {}, 0
    for y in range(H):
        for x in range(W):
            if needles(x, y): grid[x, y] = idx[k]; k += 1
    def l(i): return lum(cols[i])
    def darker(i):  # the palette entry nearest this green at 62% brightness: a facet crease
        t = [v * 62 // 100 for v in cols[i]]
        return min(range(14), key=lambda j: sum((a - b) ** 2 for a, b in zip(cols[j], t)))
    out = []
    for y in range(H):
        for x in range(W8):
            if (x, y) not in grid: out.append(0); continue  # the trunk is drawn in game as a polygon stump
            if not all(needles(x + dx, y + dy) for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))): out.append(15); continue  # near-black outline
            if not needles(x + 2, y) or not needles(x, y + 2): out.append(darker(darker(grid[x, y])) + 1); continue  # a second, softer ring on the shaded side
            i = grid[x, y]; below = grid.get((x, y + 1)); right = grid.get((x + 1, y))
            crease = (below is not None and l(i) - l(below) > 26) or (right is not None and l(i) - l(right) > 36)
            out.append((darker(i) if crease else i) + 1)  # a dark seam where a lit facet meets a shaded one
    cols = cols + [(16, 20, 14)]
    trunk_w = sum(1 for x in range(W) if px[x, H - 1][3] and trunk(x, H - 1))
    return W8, H, out, cols, trunk_w

def anchor(spr):
    px = spr.load(); W, H = spr.size
    xs = [x for y in range(H - 8, H) for x in range(W) if px[x, y][3] and px[x, y][0] > px[x, y][1] + 8]
    return round(sum(xs) / len(xs)) if xs else W // 2

def rgb555(c): return 0x8000 | (c[2] >> 3) << 10 | (c[1] >> 3) << 5 | (c[0] >> 3)

def main():
    rendered = Image.open('art/pines_rendered.png').convert('RGB')
    hand = Image.open('art/pines_hand.png').convert('RGB')
    boxes = components(rendered)
    sprites = []
    for i, box in enumerate(boxes):
        spr = shrink(tree_rgba(rendered, hand, box)); stray_needles(spr, i)
        sprites.append((anchor(spr),) + quantise(spr))
    lines = ['// Generated by tools/pine_sprites.py from art/pines_rendered.png and art/pines_hand.png. Do not edit.',
             '// 4bpp sprites, two pixels per byte (left pixel in the high nibble), index 0 transparent;',
             '// palettes are Saturn RGB555 (0x8000 | b<<10 | g<<5 | r), one 16-colour CLUT per sprite.',
             '#include "pine_sprites.h"', '']
    total = 0
    for i, (ox, w, h, idx, cols, tw) in enumerate(sprites):
        data = [idx[j] << 4 | idx[j + 1] for j in range(0, len(idx), 2)]; total += len(data) + 32
        lines.append('static const uint16_t pine%d_pal[16] = { 0x0000, %s };' % (i, ', '.join('0x%04X' % rgb555(c) for c in cols)))
        lines.append('static const uint8_t pine%d_px[%d] = {' % (i, len(data)))
        for j in range(0, len(data), 24): lines.append('    ' + ', '.join('0x%02X' % v for v in data[j:j + 24]) + ',')
        lines.append('};')
    lines.append('const PineSprite pine_sprites[PINE_SPRITE_N] = {')
    for i, (ox, w, h, idx, cols, tw) in enumerate(sprites): lines.append('    { %d, %d, %d, %d, pine%d_pal, pine%d_px },' % (w, h, ox, tw, i, i))
    lines.append('};'); lines.append('// %d sprites, %d bytes of sprite data and palettes' % (len(sprites), total))
    open('pine_sprites.c', 'w', newline='\n').write('\n'.join(lines) + '\n')
    print(len(boxes), 'trees,', total, 'bytes')
    if len(sys.argv) > 1:  # a preview sheet at 4x on drab grass
        sheet = Image.new('RGB', (len(sprites) * 34 * 4, (SPRITE_H + 4) * 4), (92, 110, 62))
        for i, (ox, w, h, idx, cols, tw) in enumerate(sprites):
            im = Image.new('RGBA', (w, h), (0, 0, 0, 0)); p = im.load()
            for j, v in enumerate(idx):
                if v: p[j % w, j // w] = cols[v - 1] + (255,)
            im = im.resize((w * 4, h * 4), Image.NEAREST); sheet.paste(im, (i * 34 * 4, 8), im)
        sheet.save(sys.argv[1])

if __name__ == '__main__':
    main()
