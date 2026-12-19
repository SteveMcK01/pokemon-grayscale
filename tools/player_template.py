#!/usr/bin/env python3
"""
tools/player_template.py -- Master Custom Player Sprite Sheet Template (v1, 1024x704)
Generator, Filler, Slicer, Packer, Inspector, and Self-Test.

Pure Python (no Pillow dependency). Cell coordinates MUST stay in sync with
`android/app/src/main/java/org/projectholon/eidos/PlayerSpritePackImporter.java`.

Usage:
  python3 tools/player_template.py generate-blank -o templates/pokebw_player_template_blank.png
  python3 tools/player_template.py fill --input ./player_pack_src_v2 -o templates/pokebw_player_template_custom_v2.png
  python3 tools/player_template.py pack --input templates/pokebw_player_template_custom_v2.png --output my_player.bwpp
  python3 tools/player_template.py inspect my_player.bwpp
  python3 tools/player_template.py --selftest
"""

from __future__ import annotations

import argparse
import pathlib
import sys
import tempfile
from typing import Dict, List, Optional, Sequence, Tuple

_HERE = pathlib.Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

from pack_player_pack import (  # noqa: E402
    build_ncgr_4bpp,
    build_ncgr_8bpp,
    build_nclr_16,
    build_nclr_256,
    build_single_btx0,
    cmd_inspect,
    compress_lz10,
    decompress_lz10,
    load_png_rgba,
    quantize_palette_16,
    quantize_palette_8bpp,
    write_bwpp,
    write_png_rgba,
)

RGBA = Tuple[int, int, int, int]

SHEET_W = 1024
SHEET_H = 704


def _group4x3(ox: int, oy: int) -> List[Tuple[int, int, int, int]]:
    return [(ox + (i // 3) * 120 + (i % 3) * 36, oy, 32, 32) for i in range(12)]


# Exact 1024x704 rectangles synced 1:1 with PlayerSpritePackImporter.java
WALK_CELLS = _group4x3(16, 66)
RUN_CELLS = _group4x3(516, 66)
BIKE_CELLS = _group4x3(16, 132)
SKATE_CELLS = _group4x3(516, 132)

SURF_CELLS = [(x, 198, 32, 32) for x in (16, 52, 88, 124, 176, 212, 248, 284)]
FLY_CELLS = [(340 + i * 36, 198, 32, 32) for i in range(4)]

ACT4_CELLS = [(516, 198, 32, 32), (552, 198, 32, 32)]
ACT5_CELLS = [(600, 198, 32, 32), (636, 198, 32, 32)]
ACT6_CELLS = [(684, 198, 32, 32), (720, 198, 32, 32)]
ACT7_CELLS = [(768, 198, 32, 32), (804, 198, 32, 32)]
ACT9_CELLS = [(852, 198, 32, 32), (888, 198, 32, 32)]
BAG_ICON_RECT = (948, 202, 24, 24)

FISH_CELLS = [(x, 264, 64, 64) for x in (16, 84, 164, 232, 312, 380, 460, 528)]

BATTLE_BACK_RECT = (16, 376, 256, 128)
BATTLE_FRONT_RECT = (300, 376, 80, 80)
VS_RECT = (412, 376, 128, 128)
XTRANS_RECT = (572, 376, 128, 192)

WALK_TURN_CELLS = [(16 + i * 36, 626, 32, 32) for i in range(8)]
BIKE_TURN_CELLS = [(336 + i * 36, 626, 32, 32) for i in range(4)]
SKATE_TURN_CELLS = [(516 + i * 36, 626, 32, 32) for i in range(4)]

ALL_DRAW_BOXES: List[Tuple[int, int, int, int]] = (
    WALK_CELLS
    + RUN_CELLS
    + BIKE_CELLS
    + SKATE_CELLS
    + SURF_CELLS
    + FLY_CELLS
    + ACT4_CELLS
    + ACT5_CELLS
    + ACT6_CELLS
    + ACT7_CELLS
    + ACT9_CELLS
    + [BAG_ICON_RECT]
    + FISH_CELLS
    + [BATTLE_BACK_RECT, BATTLE_FRONT_RECT, VS_RECT, XTRANS_RECT]
    + WALK_TURN_CELLS
    + BIKE_TURN_CELLS
    + SKATE_TURN_CELLS
)


def _crop_rect(w: int, h: int, px: Sequence[RGBA], rx: int, ry: int, rw: int, rh: int) -> List[RGBA]:
    out: List[RGBA] = [(0, 0, 0, 0)] * (rw * rh)
    for y in range(rh):
        sy = ry + y
        if 0 <= sy < h:
            s_off = sy * w
            d_off = y * rw
            for x in range(rw):
                sx = rx + x
                if 0 <= sx < w:
                    out[d_off + x] = px[s_off + sx]
    return out


def _blit(dst: List[RGBA], dw: int, dh: int, src: Sequence[RGBA], sw: int, sh: int, dx: int, dy: int) -> None:
    for y in range(sh):
        ty = dy + y
        if 0 <= ty < dh:
            d_off = ty * dw
            s_off = y * sw
            for x in range(sw):
                tx = dx + x
                if 0 <= tx < dw:
                    p = src[s_off + x]
                    if p[3] >= 128:
                        dst[d_off + tx] = (p[0], p[1], p[2], 255)


def _is_non_empty(cell: Sequence[RGBA]) -> bool:
    for p in cell:
        if p[3] >= 128:
            return True
    return False


def _stack_vertical(cells: Sequence[Sequence[RGBA]], w: int, h: int) -> List[RGBA]:
    out: List[RGBA] = []
    for c in cells:
        if len(c) != w * h:
            raise ValueError(f"Expected {w}x{h} cell")
        out.extend(c)
    return out


def _split_vertical(w: int, h: int, px: Sequence[RGBA], cw: int, ch: int, count: int) -> List[List[RGBA]]:
    out: List[List[RGBA]] = []
    for i in range(count):
        if (i + 1) * ch <= h and cw <= w:
            out.append(_crop_rect(w, h, px, 0, i * ch, cw, ch))
        else:
            out.append([(0, 0, 0, 0)] * (cw * ch))
    return out


def _verify_blank_transparent(path: pathlib.Path) -> None:
    w, h, px = load_png_rgba(path)
    if w != SHEET_W or h != SHEET_H:
        raise ValueError(f"{path}: expected {SHEET_W}x{SHEET_H}, got {w}x{h}")
    for rx, ry, rw, rh in ALL_DRAW_BOXES:
        for y in range(ry, ry + rh):
            row = y * w
            for x in range(rx, rx + rw):
                if px[row + x][3] != 0:
                    raise AssertionError(
                        f"{path}: non-transparent pixel inside box ({rx},{ry},{rw},{rh}) at ({x},{y})"
                    )


def slice_template_to_slots(template_png: pathlib.Path) -> Dict[int, bytes]:
    """Slice a 1024x704 master template PNG into BWPP slot bytes (matches PlayerSpritePackImporter.java)."""
    w, h, px = load_png_rgba(template_png)
    if w != SHEET_W or h != SHEET_H:
        raise ValueError(f"{template_png}: expected {SHEET_W}x{SHEET_H} template PNG (got {w}x{h})")

    slots: Dict[int, bytes] = {}

    def grab(rect: Tuple[int, int, int, int]) -> List[RGBA]:
        return _crop_rect(w, h, px, *rect)

    # 1. Walk (0..11) + Run (12..23) + Turns (24..31)
    walk = [grab(r) for r in WALK_CELLS]
    if not any(_is_non_empty(c) for c in walk):
        raise ValueError("Template WALK section is empty — draw at least the Walk frames.")
    su = walk[0] if _is_non_empty(walk[0]) else walk[3]
    sd = walk[3] if _is_non_empty(walk[3]) else su
    sl = walk[6] if _is_non_empty(walk[6]) else sd
    sr = walk[9] if _is_non_empty(walk[9]) else sl
    stand_dirs = [su, sd, sl, sr]
    for g in range(4):
        for f in range(3):
            idx = g * 3 + f
            if not _is_non_empty(walk[idx]):
                walk[idx] = list(stand_dirs[g])

    run = []
    for i, r in enumerate(RUN_CELLS):
        c = grab(r)
        run.append(c if _is_non_empty(c) else list(walk[i]))

    def_turns = [su, su, sd, sd, sl, sl, sr, sr]
    turns = []
    for i, r in enumerate(WALK_TURN_CELLS):
        c = grab(r)
        turns.append(c if _is_non_empty(c) else list(def_turns[i]))

    walk_all = _stack_vertical(walk + run + turns, 32, 32)
    pal, idx = quantize_palette_16(walk_all)
    slots[0] = build_single_btx0(32, 1024, idx, pal)

    # 2. Skateboard (slot 2)
    skate = [grab(r) for r in SKATE_CELLS]
    has_skate = any(_is_non_empty(c) for c in skate)
    if has_skate:
        for i in range(12):
            if not _is_non_empty(skate[i]):
                skate[i] = list(walk[i])
        s_def = [skate[0], skate[3], skate[6], skate[9]]
        s_turns = []
        for i, r in enumerate(SKATE_TURN_CELLS):
            c = grab(r)
            s_turns.append(c if _is_non_empty(c) else list(s_def[i]))
        sk_px = _stack_vertical(skate + s_turns, 32, 32)
        pal, idx = quantize_palette_16(sk_px)
        slots[2] = build_single_btx0(32, 512, idx, pal)

    # 3. Bicycle (slot 1)
    bike = [grab(r) for r in BIKE_CELLS]
    if any(_is_non_empty(c) for c in bike):
        for i in range(12):
            if not _is_non_empty(bike[i]):
                bike[i] = list(skate[i] if has_skate else walk[i])
        b_def = [bike[0], bike[3], bike[6], bike[9]]
        b_turns = []
        for i, r in enumerate(BIKE_TURN_CELLS):
            c = grab(r)
            b_turns.append(c if _is_non_empty(c) else list(b_def[i]))
        bk_px = _stack_vertical(bike + b_turns, 32, 32)
        pal, idx = quantize_palette_16(bk_px)
        slots[1] = build_single_btx0(32, 512, idx, pal)

    # 4. Surf (slot 3)
    surf = [grab(r) for r in SURF_CELLS]
    if any(_is_non_empty(c) for c in surf):
        for i in range(4):
            if not _is_non_empty(surf[i]):
                surf[i] = list(stand_dirs[i])
        for i in range(4, 8):
            if not _is_non_empty(surf[i]):
                surf[i] = list(surf[i - 4])
        sf_px = _stack_vertical(surf, 32, 32)
        pal, idx = quantize_palette_16(sf_px)
        slots[3] = build_single_btx0(32, 256, idx, pal)

    # 5. HM Fly (slot 26)
    fly = [grab(r) for r in FLY_CELLS]
    if any(_is_non_empty(c) for c in fly):
        for i in range(4):
            if not _is_non_empty(fly[i]):
                fly[i] = list(sd)
        fl_px = _stack_vertical(fly, 32, 32)
        pal, idx = quantize_palette_16(fl_px)
        slots[26] = build_single_btx0(32, 128, idx, pal)

    # 6. Action 4 (Item Get) & Actions 5, 6, 7, 9
    a4c0, a4c1 = grab(ACT4_CELLS[0]), grab(ACT4_CELLS[1])
    a4_hold = a4c0 if _is_non_empty(a4c0) else sd
    a4_bob = a4c1 if _is_non_empty(a4c1) else a4_hold
    a4_px = _stack_vertical([a4_hold, sd, su, sl, sr, a4_hold, a4_bob, sd], 32, 32)
    pal, idx = quantize_palette_16(a4_px)
    slots[4] = build_single_btx0(32, 256, idx, pal)

    for sid, rects in ((5, ACT5_CELLS), (6, ACT6_CELLS), (7, ACT7_CELLS), (9, ACT9_CELLS)):
        c0, c1 = grab(rects[0]), grab(rects[1])
        has_c0 = _is_non_empty(c0)
        pose = c0 if has_c0 else a4_hold
        bob = c1 if _is_non_empty(c1) else (pose if has_c0 else a4_bob)
        apx = _stack_vertical([su, sd, sl, sr, pose, bob, sd, sd], 32, 32)
        pal, idx = quantize_palette_16(apx)
        slots[sid] = build_single_btx0(32, 256, idx, pal)

    # 7. Fishing (slot 8, 64x64 x 8)
    fish = [grab(r) for r in FISH_CELLS]
    if any(_is_non_empty(c) for c in fish):
        for d in range(4):
            for f in range(2):
                i = d * 2 + f
                if not _is_non_empty(fish[i]):
                    if f == 1 and _is_non_empty(fish[i - 1]):
                        fish[i] = list(fish[i - 1])
                    else:
                        c64: List[RGBA] = [(0, 0, 0, 0)] * (64 * 64)
                        _blit(c64, 64, 64, stand_dirs[d], 32, 32, 16, 16)
                        fish[i] = c64
        fi_px = _stack_vertical(fish, 64, 64)
        pal, idx = quantize_palette_16(fi_px)
        slots[8] = build_single_btx0(64, 512, idx, pal)

    # 8. Bag Skateboard Icon (24x24 -> padded 32x32)
    ic24 = grab(BAG_ICON_RECT)
    if _is_non_empty(ic24):
        padded: List[RGBA] = [(0, 0, 0, 0)] * (32 * 32)
        _blit(padded, 32, 32, ic24, 24, 24, 0, 0)
        pal, idx = quantize_palette_16(padded)
        slots[20] = build_ncgr_4bpp(32, 32, idx, linear=False)
        slots[21] = build_nclr_16(pal)

    # 9. Battle Back (256x128)
    bb = grab(BATTLE_BACK_RECT)
    if _is_non_empty(bb):
        pal, idx = quantize_palette_16(bb)
        slots[12] = compress_lz10(build_ncgr_4bpp(256, 128, idx, linear=False))
        slots[13] = compress_lz10(build_ncgr_4bpp(256, 128, idx, linear=True))
        slots[14] = build_nclr_16(pal)

    # 10. Battle Front (80x80 -> top-left of 256x128)
    bf80 = grab(BATTLE_FRONT_RECT)
    if _is_non_empty(bf80):
        bf256: List[RGBA] = [(0, 0, 0, 0)] * (256 * 128)
        _blit(bf256, 256, 128, bf80, 80, 80, 0, 0)
        pal, idx = quantize_palette_16(bf256)
        slots[15] = compress_lz10(build_ncgr_4bpp(256, 128, idx, linear=False))
        slots[16] = compress_lz10(build_ncgr_4bpp(256, 128, idx, linear=True))
        slots[17] = build_nclr_16(pal)

    # 11. VS Mugshot (128x128, 4bpp + 256-entry NCLR)
    vs = grab(VS_RECT)
    if _is_non_empty(vs):
        pal16, idx = quantize_palette_16(vs)
        slots[24] = compress_lz10(build_ncgr_4bpp(128, 128, idx, linear=False))
        slots[25] = build_nclr_256(pal16 + [0] * (256 - len(pal16)))

    # 12. Xtransceiver Portrait (128x192, 8bpp up to 63 colors + 256-entry NCLR)
    xt = grab(XTRANS_RECT)
    if _is_non_empty(xt):
        pal256, idx = quantize_palette_8bpp(xt, max_colors=64)
        slots[22] = compress_lz10(build_ncgr_8bpp(128, 192, idx))
        slots[23] = build_nclr_256(pal256)

    return slots


# Alias used by tools/pack_player_pack.py --template
pack_template_to_slots = slice_template_to_slots


def fill_template_from_src_dir(blank_png: pathlib.Path, src_dir: pathlib.Path, out_path: pathlib.Path) -> None:
    bw, bh, base = load_png_rgba(blank_png)
    if bw != SHEET_W or bh != SHEET_H:
        raise ValueError(f"{blank_png}: expected {SHEET_W}x{SHEET_H}")
    canvas = list(base)

    def blit_frames(filename: str, cells: Sequence[Tuple[int, int, int, int]], start_frame: int = 0) -> None:
        p = src_dir / filename
        if not p.is_file():
            return
        w, h, px = load_png_rgba(p)
        cw, ch = cells[0][2], cells[0][3]
        frames = _split_vertical(w, h, px, cw, ch, start_frame + len(cells))
        for (rx, ry, rw, rh), frame in zip(cells, frames[start_frame:]):
            _blit(canvas, SHEET_W, SHEET_H, frame, rw, rh, rx, ry)

    blit_frames("hero_walk.png", WALK_CELLS, 0)
    blit_frames("hero_walk.png", RUN_CELLS, 12)
    blit_frames("hero_walk.png", WALK_TURN_CELLS, 24)
    blit_frames("hero_bike.png", BIKE_CELLS, 0)
    blit_frames("hero_bike.png", BIKE_TURN_CELLS, 12)
    blit_frames("hero_skateboard.png", SKATE_CELLS, 0)
    blit_frames("hero_skateboard.png", SKATE_TURN_CELLS, 12)
    blit_frames("hero_surf.png", SURF_CELLS, 0)
    blit_frames("hero_fly.png", FLY_CELLS, 0)
    blit_frames("hero_action_8.png", FISH_CELLS, 0)

    for fn, rects in (
        ("hero_action_4.png", ACT4_CELLS),
        ("hero_action_5.png", ACT5_CELLS),
        ("hero_action_6.png", ACT6_CELLS),
        ("hero_action_7.png", ACT7_CELLS),
        ("hero_action_9.png", ACT9_CELLS),
    ):
        p = src_dir / fn
        if p.is_file():
            w, h, px = load_png_rgba(p)
            frames = _split_vertical(w, h, px, 32, 32, 8)
            f0 = frames[0] if fn == "hero_action_4.png" else frames[4]
            f1 = frames[6] if fn == "hero_action_4.png" else frames[5]
            _blit(canvas, SHEET_W, SHEET_H, f0, 32, 32, rects[0][0], rects[0][1])
            _blit(canvas, SHEET_W, SHEET_H, f1, 32, 32, rects[1][0], rects[1][1])

    for fn, rect in (
        ("skateboard_icon.png", BAG_ICON_RECT),
        ("hero_battle_back.png", BATTLE_BACK_RECT),
        ("hero_battle_front.png", BATTLE_FRONT_RECT),
        ("hero_vs.png", VS_RECT),
        ("hero_xtrans.png", XTRANS_RECT),
    ):
        p = src_dir / fn
        if p.is_file():
            w, h, px = load_png_rgba(p)
            _blit(canvas, SHEET_W, SHEET_H, _crop_rect(w, h, px, 0, 0, rect[2], rect[3]), rect[2], rect[3], rect[0], rect[1])

    out_path.parent.mkdir(parents=True, exist_ok=True)
    write_png_rgba(out_path, SHEET_W, SHEET_H, canvas)


_FONT_3X5: Dict[str, Tuple[str, ...]] = {
    "A": ("010", "101", "111", "101", "101"),
    "B": ("110", "101", "110", "101", "110"),
    "C": ("011", "100", "100", "100", "011"),
    "D": ("110", "101", "101", "101", "110"),
    "E": ("111", "100", "110", "100", "111"),
    "F": ("111", "100", "110", "100", "100"),
    "G": ("011", "100", "101", "101", "011"),
    "H": ("101", "101", "111", "101", "101"),
    "I": ("111", "010", "010", "010", "111"),
    "J": ("001", "001", "001", "101", "010"),
    "K": ("101", "101", "110", "101", "101"),
    "L": ("100", "100", "100", "100", "111"),
    "M": ("101", "111", "111", "101", "101"),
    "N": ("111", "101", "101", "101", "101"),
    "O": ("010", "101", "101", "101", "010"),
    "P": ("110", "101", "110", "100", "100"),
    "Q": ("010", "101", "101", "011", "001"),
    "R": ("110", "101", "110", "101", "101"),
    "S": ("011", "100", "010", "001", "110"),
    "T": ("111", "010", "010", "010", "010"),
    "U": ("101", "101", "101", "101", "111"),
    "V": ("101", "101", "101", "101", "010"),
    "W": ("101", "101", "111", "111", "101"),
    "X": ("101", "101", "010", "101", "101"),
    "Y": ("101", "101", "010", "010", "010"),
    "Z": ("111", "001", "010", "100", "111"),
    "0": ("111", "101", "101", "101", "111"),
    "1": ("010", "110", "010", "010", "111"),
    "2": ("111", "001", "111", "100", "111"),
    "3": ("111", "001", "111", "001", "111"),
    "4": ("101", "101", "111", "001", "001"),
    "5": ("111", "100", "111", "001", "111"),
    "6": ("111", "100", "111", "101", "111"),
    "7": ("111", "001", "010", "010", "010"),
    "8": ("111", "101", "111", "101", "111"),
    "9": ("111", "101", "111", "001", "111"),
    ":": ("000", "010", "000", "010", "000"),
    ".": ("000", "000", "000", "000", "010"),
    ",": ("000", "000", "000", "010", "100"),
    "-": ("000", "000", "111", "000", "000"),
    "+": ("000", "010", "111", "010", "000"),
    "/": ("001", "001", "010", "100", "100"),
    "(": ("010", "100", "100", "100", "010"),
    ")": ("010", "001", "001", "001", "010"),
    "[": ("110", "100", "100", "100", "110"),
    "]": ("011", "001", "001", "001", "011"),
    "_": ("000", "000", "000", "000", "111"),
    "=": ("000", "111", "000", "111", "000"),
    "|": ("010", "010", "010", "010", "010"),
    "&": ("010", "101", "010", "101", "011"),
    ">": ("100", "010", "001", "010", "100"),
    " ": ("000", "000", "000", "000", "000"),
}


def build_blank_template() -> List[RGBA]:
    BG = (18, 22, 32, 255)
    TITLE_BG = (12, 16, 24, 255)
    CARD = (26, 32, 46, 255)
    LINE = (72, 92, 128, 255)
    TXT = (232, 238, 248, 255)
    DIM = (156, 172, 200, 255)
    ACC = (118, 232, 168, 255)
    C_WALK = (64, 204, 184, 255)
    C_RUN = (72, 172, 232, 255)
    C_BIKE = (242, 196, 72, 255)
    C_SKATE = (244, 148, 64, 255)
    C_SURF = (72, 136, 244, 255)
    C_FLY = (96, 220, 124, 255)
    C_ACT = (224, 108, 164, 255)
    C_FISH = (88, 212, 232, 255)
    C_BTB = (244, 132, 124, 255)
    C_BTF = (244, 208, 88, 255)
    C_VS = (244, 112, 140, 255)
    C_XT = (108, 176, 244, 255)
    C_TURN = (168, 178, 204, 255)

    px: List[RGBA] = [BG] * (SHEET_W * SHEET_H)

    def put_px(x: int, y: int, c: RGBA) -> None:
        if 0 <= x < SHEET_W and 0 <= y < SHEET_H:
            px[y * SHEET_W + x] = c

    def fill(x: int, y: int, w: int, h: int, c: RGBA) -> None:
        for yy in range(max(0, y), min(SHEET_H, y + h)):
            off = yy * SHEET_W
            for xx in range(max(0, x), min(SHEET_W, x + w)):
                px[off + xx] = c

    def draw_box(x: int, y: int, w: int, h: int, border: RGBA) -> None:
        fill(x, y, w, h, (0, 0, 0, 0))
        for xx in range(x - 1, x + w + 1):
            put_px(xx, y - 1, border)
            put_px(xx, y + h, border)
        for yy in range(y - 1, y + h + 1):
            put_px(x - 1, yy, border)
            put_px(x + w, yy, border)

    def text(x: int, y: int, s: str, c: RGBA, scale: int = 1) -> None:
        cx = x
        for ch in s.upper():
            g = _FONT_3X5.get(ch, _FONT_3X5[" "])
            for ry, row in enumerate(g):
                for rx, bit in enumerate(row):
                    if bit == "1":
                        if scale == 1:
                            put_px(cx + rx, y + ry, c)
                        else:
                            fill(cx + rx * scale, y + ry * scale, scale, scale, c)
            cx += 4 * scale

    # Title banner
    fill(0, 0, SHEET_W, 42, TITLE_BG)
    fill(0, 42, SHEET_W, 1, LINE)
    text(16, 7, "POKEMON GRAYSCALE - CUSTOM PLAYER SPRITE SHEET TEMPLATE (V1)", ACC, scale=2)
    text(16, 26, "1:1 DS PIXELS | DRAW INSIDE BORDERS (TRANSPARENT BG) | 15 COLORS/SHEET (XTRANS: 63) | BLANK = AUTO-FALLBACK", DIM)

    # Walk (0..11) & Run (12..23)
    text(16, 50, "WALK  (32X32 | HERO_WALK 0..11 | 15 COLORS)", C_WALK)
    walk_lbl = ["UPS", "UPA", "UPB", "DNS", "DNA", "DNB", "LTS", "LTA", "LTB", "RTS", "RTA", "RTB"]
    for i, (rx, ry, rw, rh) in enumerate(WALK_CELLS):
        draw_box(rx, ry, rw, rh, C_WALK)
        text(rx, ry - 7, walk_lbl[i], TXT)

    text(516, 50, "RUN  (32X32 | HERO_WALK 12..23 | BLANK=WALK)", C_RUN)
    run_lbl = ["UPM", "UPA", "UPB", "DNM", "DNA", "DNB", "LTM", "LTA", "LTB", "RTM", "RTA", "RTB"]
    for i, (rx, ry, rw, rh) in enumerate(RUN_CELLS):
        draw_box(rx, ry, rw, rh, C_RUN)
        text(rx, ry - 7, run_lbl[i], TXT)

    # Bicycle (0..11) & Skateboard (0..11)
    text(16, 116, "BICYCLE  (32X32 | HERO_BIKE 0..11 | BLANK=SKATE/WALK)", C_BIKE)
    bk_lbl = ["UP0", "UP1", "UP2", "DN0", "DN1", "DN2", "LT0", "LT1", "LT2", "RT0", "RT1", "RT2"]
    for i, (rx, ry, rw, rh) in enumerate(BIKE_CELLS):
        draw_box(rx, ry, rw, rh, C_BIKE)
        text(rx, ry - 7, bk_lbl[i], TXT)

    text(516, 116, "SKATEBOARD  (32X32 | HERO_SKATE 0..11 | BLANK=WALK)", C_SKATE)
    sk_lbl = ["UPC", "UPP", "UPB", "DNC", "DNP", "DNB", "LTC", "LTP", "LTB", "RTC", "RTP", "RTB"]
    for i, (rx, ry, rw, rh) in enumerate(SKATE_CELLS):
        draw_box(rx, ry, rw, rh, C_SKATE)
        text(rx, ry - 7, sk_lbl[i], TXT)

    # Surf, HM Fly, Actions, Bag Icon
    text(16, 182, "SURF / DIVE  (BASE 0..3 | BOB 4..7)", C_SURF)
    sf_lbl = ["UP", "DN", "LT", "RT", "UB", "DB", "LB", "RB"]
    for i, (rx, ry, rw, rh) in enumerate(SURF_CELLS):
        draw_box(rx, ry, rw, rh, C_SURF)
        text(rx, ry - 7, sf_lbl[i], TXT)

    text(340, 182, "HM FLY  (4 POSES)", C_FLY)
    fl_lbl = ["RDY", "LEP", "SOR", "LND"]
    for i, (rx, ry, rw, rh) in enumerate(FLY_CELLS):
        draw_box(rx, ry, rw, rh, C_FLY)
        text(rx, ry - 7, fl_lbl[i], TXT)

    for title, rects, col in (
        ("ITEM GET", ACT4_CELLS, C_ACT),
        ("SAVE/RPT", ACT5_CELLS, C_ACT),
        ("ACTION 6", ACT6_CELLS, C_ACT),
        ("ACTION 7", ACT7_CELLS, C_ACT),
        ("HM/SCENT", ACT9_CELLS, C_ACT),
    ):
        text(rects[0][0], 182, title, col)
        for j, (rx, ry, rw, rh) in enumerate(rects):
            draw_box(rx, ry, rw, rh, col)
            text(rx, ry - 7, "HLD" if (title == "ITEM GET" and j == 0) else ("POS" if j == 0 else "BOB"), TXT)

    text(944, 182, "BAG ICON", C_ACT)
    text(944, 191, "24X24", DIM)
    draw_box(*BAG_ICON_RECT, C_ACT)

    # Fishing (64x64 x 8)
    text(16, 246, "FISHING  (64X64 | HERO_ACTION_8 | BLANK=WALK)", C_FISH)
    fi_lbl = ["UP CAST", "UP BOB", "DN CAST", "DN BOB", "LT CAST", "LT BOB", "RT CAST", "RT BOB"]
    for i, (rx, ry, rw, rh) in enumerate(FISH_CELLS):
        draw_box(rx, ry, rw, rh, C_FISH)
        text(rx, ry - 7, fi_lbl[i], TXT)

    # Quick guide card
    fill(616, 250, 392, 82, CARD)
    for xx in range(616, 1008):
        put_px(xx, 250, LINE)
        put_px(xx, 331, LINE)
    for yy in range(250, 332):
        put_px(616, yy, LINE)
        put_px(1007, yy, LINE)
    text(628, 258, "QUICK GUIDE & COLOR LIMITS", C_BIKE)
    text(628, 270, "1. KEEP BACKGROUND TRANSPARENT (ALPHA=0).", TXT)
    text(628, 279, "2. DO NOT PAINT ON OR OUTSIDE COLORED BORDERS.", TXT)
    text(628, 288, "3. MAX 15 OPAQUE COLORS PER SECTION (15+TRANS=16).", TXT)
    text(628, 297, "4. XTRANSCEIVER PORTRAIT SUPPORTS 63 COLORS (8BPP).", TXT)
    text(628, 306, "5. LEAVE ANY OPTIONAL CELL BLANK TO AUTO-FALLBACK.", TXT)
    text(628, 315, "6. IMPORT IN APP: SETTINGS -> GAMEPLAY -> PLAYER PACK.", ACC)

    # Battle Back
    bx, by, bw, bh = BATTLE_BACK_RECT
    text(bx, 356, "BATTLE BACK  (256X128 | 15 COLORS)", C_BTB)
    text(bx, 367, "POSE 1", DIM)
    text(bx + 68, 367, "POSE 2", DIM)
    text(bx + 132, 367, "POSE 3", DIM)
    text(bx + 196, 367, "ARMS (64X64)", DIM)
    draw_box(bx, by, bw, bh, C_BTB)
    for tx in (bx + 64, bx + 128, bx + 192):
        fill(tx, by - 4, 1, 3, C_BIKE)
        fill(tx, by + bh + 1, 1, 3, C_BIKE)
    fill(bx + bw + 1, by + 64, 4, 1, C_BIKE)
    text(bx, 512, "3X (64X128) THROW + 2X (64X64) ARM @ X=192", DIM)

    # Battle Front
    fx, fy, fw, fh = BATTLE_FRONT_RECT
    text(fx, 356, "BATTLE FRONT", C_BTF)
    text(fx, 367, "80X80 | 15 COL", DIM)
    draw_box(fx, fy, fw, fh, C_BTF)
    text(fx, 466, "ALSO USED FOR:", C_BTF)
    text(fx, 476, "- TRAINER CARD", DIM)
    text(fx, 485, "- HALL OF FAME", DIM)
    text(fx, 494, "- WI-FI CLUB", DIM)
    text(fx, 503, "- NEW GAME INTRO", DIM)

    # VS Cut-In
    vx, vy, vw, vh = VS_RECT
    text(vx, 356, "VS CUT-IN  (128X128)", C_VS)
    text(vx, 367, "15 COLORS | SHIFT LEFT", DIM)
    draw_box(vx, vy, vw, vh, C_VS)
    text(vx, 512, "VS LOGO COVERS RIGHT", DIM)

    # Xtransceiver
    xx, xy, xw, xh = XTRANS_RECT
    text(xx, 356, "XTRANSCEIVER  (128X192)", C_XT)
    text(xx, 367, "8BPP | UP TO 63 COLORS", DIM)
    draw_box(xx, xy, xw, xh, C_XT)
    fill(xx - 4, xy + 96, 3, 1, C_BIKE)
    fill(xx + xw + 1, xy + 96, 3, 1, C_BIKE)
    text(xx, 576, "2- & 4-CALLER BUST ART", DIM)

    # Right info card
    fill(728, 376, 280, 192, CARD)
    for cx in range(728, 1008):
        put_px(cx, 376, LINE)
        put_px(cx, 567, LINE)
    for cy in range(376, 568):
        put_px(728, cy, LINE)
        put_px(1007, cy, LINE)
    text(742, 388, "AUTO-GENERATED SCREENS", ACC)
    text(742, 404, "FROM WALK SHEET:", C_WALK)
    text(742, 414, "- MAIN MENU CONTINUE CARD", TXT)
    text(742, 423, "- DS START MENU & GTS", TXT)
    text(742, 432, "- NAME ENTRY SCREEN", TXT)
    text(742, 441, "- ONE-SCREEN UI & TRACKER", TXT)
    text(742, 450, "- FALLBACK FOR RUN/FLY/BIKE", TXT)
    text(742, 466, "FROM BATTLE FRONT:", C_BTF)
    text(742, 476, "- TRAINER CARD PORTRAIT", TXT)
    text(742, 485, "- HALL OF FAME & WI-FI", TXT)
    text(742, 494, "- PROF. JUNIPER INTRO", TXT)
    text(742, 503, "- FALLBACK FOR VS / XTRANS", TXT)
    text(742, 519, "AUTO-FALLBACKS IF BLANK:", C_BIKE)
    text(742, 529, "- ACT 5/6/7/9 -> ITEM GET", TXT)
    text(742, 538, "- FISHING -> WALK STAND", TXT)
    text(742, 547, "- TURNS -> STAND/IDLE POSES", TXT)
    text(742, 557, "TEMPLATE: 1024 X 704 PNG", ACC)

    # Bottom optional turn/idle frames
    fill(16, 600, 992, 1, LINE)
    text(16, 606, "OPTIONAL TURN / IDLE FRAMES  (LEAVE BLANK TO AUTO-COPY STAND / IDLE FRAMES)", C_TURN)
    text(16, 616, "WALK TURNS (HERO_WALK 24..31)", DIM)
    wt_lbl = ["U0", "U1", "D0", "D1", "L0", "L1", "R0", "R1"]
    for i, (rx, ry, rw, rh) in enumerate(WALK_TURN_CELLS):
        draw_box(rx, ry, rw, rh, C_TURN)
        text(rx + 8, ry + rh + 4, wt_lbl[i], DIM)

    text(336, 616, "BIKE TURNS (12..15)", DIM)
    dir_lbl = ["UP", "DN", "LT", "RT"]
    for i, (rx, ry, rw, rh) in enumerate(BIKE_TURN_CELLS):
        draw_box(rx, ry, rw, rh, C_TURN)
        text(rx + 8, ry + rh + 4, dir_lbl[i], DIM)

    text(516, 616, "SKATE TURNS (12..15)", DIM)
    for i, (rx, ry, rw, rh) in enumerate(SKATE_TURN_CELLS):
        draw_box(rx, ry, rw, rh, C_TURN)
        text(rx + 8, ry + rh + 4, dir_lbl[i], DIM)

    fill(692, 622, 316, 56, CARD)
    for cx in range(692, 1008):
        put_px(cx, 622, LINE)
        put_px(cx, 677, LINE)
    for cy in range(622, 678):
        put_px(692, cy, LINE)
        put_px(1007, cy, LINE)
    text(704, 632, "UPLOAD ON ANDROID OR CLI:", ACC)
    text(704, 645, "APP: IMPORT .PNG / .BWPP / .ZIP...", TXT)
    text(704, 656, "CLI: TOOLS/PLAYER_TEMPLATE.PY PACK", DIM)

    return px


def _selftest() -> None:
    repo_blank = _HERE.parent / "templates" / "pokebw_player_template_blank.png"
    repo_filled = _HERE.parent / "templates" / "pokebw_player_template_custom_v2.png"
    if repo_blank.is_file():
        _verify_blank_transparent(repo_blank)
        try:
            slice_template_to_slots(repo_blank)
        except ValueError:
            pass
        else:
            raise AssertionError("Expected blank template to reject empty WALK section")

    if repo_filled.is_file():
        slots = slice_template_to_slots(repo_filled)
        expected = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 17, 20, 21, 22, 23, 24, 25, 26]
        assert sorted(slots.keys()) == expected, f"Got {sorted(slots.keys())}"
        assert slots[0][:4] == b"BTX0" and slots[26][:4] == b"BTX0"
        assert slots[12][0] == 0x10 and decompress_lz10(slots[12])[:4] == b"RGCN"
        assert slots[13][0] == 0x10 and decompress_lz10(slots[13])[:4] == b"RGCN"
        assert slots[14][:4] == b"RLCN" and len(slots[14]) == 72
        assert slots[20][:4] == b"RGCN" and slots[21][:4] == b"RLCN"
        assert slots[22][0] == 0x10 and decompress_lz10(slots[22])[:4] == b"RGCN"
        assert slots[23][:4] == b"RLCN" and len(slots[23]) == 552
        assert slots[24][0] == 0x10 and decompress_lz10(slots[24])[:4] == b"RGCN"
        assert slots[25][:4] == b"RLCN" and len(slots[25]) == 552
        with tempfile.TemporaryDirectory() as td:
            out_bwpp = pathlib.Path(td) / "v2_from_template.bwpp"
            write_bwpp(slots, out_bwpp)
            cmd_inspect(out_bwpp)
    else:
        with tempfile.TemporaryDirectory() as td:
            p = pathlib.Path(td) / "syn.png"
            px: List[RGBA] = [(22, 26, 36, 255)] * (SHEET_W * SHEET_H)
            for rx, ry, rw, rh in ALL_DRAW_BOXES:
                for y in range(ry, ry + rh):
                    for x in range(rx, rx + rw):
                        px[y * SHEET_W + x] = (0, 0, 0, 0)
            for rx, ry, rw, rh in WALK_CELLS + SKATE_CELLS + BIKE_CELLS + SURF_CELLS + FLY_CELLS + FISH_CELLS:
                for y in range(ry + 2, ry + 10):
                    for x in range(rx + 2, rx + 10):
                        px[y * SHEET_W + x] = (48, 160, 96, 255)
            for rx, ry, rw, rh in (BAG_ICON_RECT, BATTLE_BACK_RECT, BATTLE_FRONT_RECT, VS_RECT, XTRANS_RECT):
                for y in range(ry + 2, ry + 10):
                    for x in range(rx + 2, rx + 10):
                        px[y * SHEET_W + x] = (200, 80, 60, 255)
            write_png_rgba(p, SHEET_W, SHEET_H, px)
            slots = slice_template_to_slots(p)
            assert len(slots) == 23
    print("player_template.py: self-test OK")


def main(argv: List[str]) -> int:
    if "--selftest" in argv or "self-test" in argv:
        _selftest()
        return 0
    ap = argparse.ArgumentParser(description="Pokemon Grayscale 1024x704 Custom Player Sprite Template Tool")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_gen = sub.add_parser("generate-blank", help="Generate the blank 1024x704 template PNG")
    p_gen.add_argument("-o", "--output", type=pathlib.Path, required=True)

    p_pack = sub.add_parser("pack", help="Slice & pack a 1024x704 template PNG into a .bwpp file")
    p_pack.add_argument("--input", "-i", type=pathlib.Path, required=True)
    p_pack.add_argument("--output", "-o", type=pathlib.Path, required=True)

    p_fill = sub.add_parser("fill", help="Fill the blank 1024x704 template PNG from a PNG folder")
    p_fill.add_argument("--blank", type=pathlib.Path, default=_HERE.parent / "templates" / "pokebw_player_template_blank.png")
    p_fill.add_argument("--input", "-i", type=pathlib.Path, required=True)
    p_fill.add_argument("--output", "-o", type=pathlib.Path, required=True)

    p_insp = sub.add_parser("inspect", help="Inspect a .bwpp file")
    p_insp.add_argument("file", type=pathlib.Path)

    p_ver = sub.add_parser("verify-blank", help="Verify blank template has pure transparent drawable interiors")
    p_ver.add_argument("file", type=pathlib.Path)

    ns = ap.parse_args(argv)
    if ns.cmd == "generate-blank":
        px = build_blank_template()
        ns.output.parent.mkdir(parents=True, exist_ok=True)
        write_png_rgba(ns.output, SHEET_W, SHEET_H, px)
        _verify_blank_transparent(ns.output)
        print(f"Wrote blank template: {ns.output} ({SHEET_W}x{SHEET_H})")
    elif ns.cmd == "pack":
        slots = slice_template_to_slots(ns.input)
        write_bwpp(slots, ns.output)
        print(f"Packed {len(slots)} slot(s) from {ns.input} into {ns.output} ({ns.output.stat().st_size} bytes)")
        cmd_inspect(ns.output)
    elif ns.cmd == "fill":
        fill_template_from_src_dir(ns.blank, ns.input, ns.output)
        print(f"Wrote filled template: {ns.output}")
    elif ns.cmd == "inspect":
        cmd_inspect(ns.file)
    elif ns.cmd == "verify-blank":
        _verify_blank_transparent(ns.file)
        print(f"{ns.file}: all {len(ALL_DRAW_BOXES)} drawable cells are 100% transparent")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
