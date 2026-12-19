#!/usr/bin/env python3
"""
tools/pack_player_pack.py -- Unified Custom Player Sprite Pack & Skateboard
Asset Packer (`pokebw_player_sprites.bwpp`).

Converts PNG sheets (no external Pillow dependency required) and/or raw Nitro
`.btx0`, `.ncgr`, `.ncbr`, `.nclr` files into a compact `BWPP` v1 pack ready for
`sdk/pokebw_player_pack.c`.

Supported input files in `--input` directory:
  Overworld BTX0 sheets (32x32 frame strips, e.g. 32x1024, 32x512, 64x256):
    0:  hero_walk.png / .btx0
    1:  hero_bike.png / .btx0
    2:  hero_skateboard.png / .btx0
    3:  hero_surf.png / .btx0
    4:  hero_action_4.png / .btx0
    5:  hero_action_5.png / .btx0
    6:  hero_action_6.png / .btx0
    7:  hero_action_7.png / .btx0
    8:  hero_action_8.png / .btx0
    9:  hero_action_9.png / .btx0
    10: vanilla_hero_skateboard.png / .btx0
    11: vanilla_heroine_skateboard.png / .btx0

  Battle & UI G2D sprites (PNG encodes matching NCGR + NCBR + NCLR together):
    hero_battle_back.png   -> slots 12 (NCGR), 13 (NCBR), 14 (NCLR)
    hero_battle_front.png  -> slots 15 (NCGR), 16 (NCBR), 17 (NCLR)
    hero_title.png         -> slots 18 (NCGR), 19 (NCLR)
    skateboard_icon.png    -> slots 20 (NCGR), 21 (NCLR)  [24x24 or 32x32]
    hero_xtrans.png        -> slots 22 (LZ10 8bpp NCGR), 23 (256-entry NCLR) [128x192]
    hero_vs.png            -> slots 24 (LZ10 4bpp NCGR), 25 (256-entry NCLR) [128x128]
    hero_fly.png / .btx0   -> slot  26 (4bpp BTX0) [32x128, 4 frames]

  Or pre-encoded raw Nitro files for slots 12..25:
    hero_battle_back.ncgr/.ncbr/.nclr, hero_battle_front.ncgr/.ncbr/.nclr,
    hero_title.ncgr/.nclr, skateboard_icon.ncgr/.nclr, hero_xtrans.ncgr/.nclr,
    hero_vs.ncgr/.nclr

Usage:
  python3 tools/pack_player_pack.py pack --input ./player_pack_src --output pokebw_player_sprites.bwpp
  python3 tools/pack_player_pack.py pack --template my_template.png --output my_player.bwpp
  python3 tools/pack_player_pack.py inspect pokebw_player_sprites.bwpp
  python3 tools/pack_player_pack.py --selftest
"""

from __future__ import annotations

import argparse
import pathlib
import struct
import sys
import tempfile
import zlib
from typing import Dict, List, Optional, Tuple

BWPP_MAGIC = b"BWPP"
BWPP_VERSION = 1

SLOT_NAMES = {
    0: "hero_walk.btx0",
    1: "hero_bike.btx0",
    2: "hero_skateboard.btx0",
    3: "hero_surf.btx0",
    4: "hero_action_4.btx0",
    5: "hero_action_5.btx0",
    6: "hero_action_6.btx0",
    7: "hero_action_7.btx0",
    8: "hero_action_8.btx0",
    9: "hero_action_9.btx0",
    10: "vanilla_hero_skateboard.btx0",
    11: "vanilla_heroine_skateboard.btx0",
    12: "hero_battle_back.ncgr",
    13: "hero_battle_back.ncbr",
    14: "hero_battle_back.nclr",
    15: "hero_battle_front.ncgr",
    16: "hero_battle_front.ncbr",
    17: "hero_battle_front.nclr",
    18: "hero_title.ncgr",
    19: "hero_title.nclr",
    20: "skateboard_icon.ncgr",
    21: "skateboard_icon.nclr",
    22: "hero_xtrans.ncgr",
    23: "hero_xtrans.nclr",
    24: "hero_vs.ncgr",
    25: "hero_vs.nclr",
    26: "hero_fly.btx0",
}

OW_STEMS = {
    0: "hero_walk",
    1: "hero_bike",
    2: "hero_skateboard",
    3: "hero_surf",
    4: "hero_action_4",
    5: "hero_action_5",
    6: "hero_action_6",
    7: "hero_action_7",
    8: "hero_action_8",
    9: "hero_action_9",
    10: "vanilla_hero_skateboard",
    11: "vanilla_heroine_skateboard",
}


def _log2_size_code(px: int) -> int:
    mapping = {8: 0, 16: 1, 32: 2, 64: 3, 128: 4, 256: 5, 512: 6, 1024: 7}
    if px not in mapping:
        raise ValueError(f"Unsupported DS texture dimension {px} (must be power of 2 in 8..1024)")
    return mapping[px]


def rgba_to_bgr555(r: int, g: int, b: int) -> int:
    return ((r >> 3) & 31) | (((g >> 3) & 31) << 5) | (((b >> 3) & 31) << 10)


def _rank_bgr555_palette(
    pixels: List[Tuple[int, int, int, int]], max_colors: int
) -> Tuple[List[int], List[int]]:
    """Frequency-first minimum-distance BGR555 palette (index 0 = transparent)."""
    opaque: Dict[int, int] = {}
    bgr_pixels: List[int] = []
    for r, g, b, a in pixels:
        if a < 128:
            bgr_pixels.append(-1)
        else:
            c = rgba_to_bgr555(r, g, b)
            bgr_pixels.append(c)
            opaque[c] = opaque.get(c, 0) + 1

    limit = max(1, max_colors - 1)
    ranked = sorted(opaque.items(), key=lambda kv: (-kv[1], kv[0]))
    if len(ranked) <= limit:
        pal_bgr = [0] + [c for c, _ in ranked]
    else:
        chosen: List[int] = []
        chosen_set = set()
        for min_d2 in (24, 16, 8, 4, 1, 0):
            for c, _ in ranked:
                if len(chosen) >= limit:
                    break
                if c in chosen_set:
                    continue
                r0, g0, b0 = c & 31, (c >> 5) & 31, (c >> 10) & 31
                if all(
                    ((r0 - (p & 31)) ** 2 + (g0 - ((p >> 5) & 31)) ** 2 + (b0 - ((p >> 10) & 31)) ** 2) >= min_d2
                    for p in chosen
                ):
                    chosen.append(c)
                    chosen_set.add(c)
            if len(chosen) >= limit:
                break
        pal_bgr = [0] + chosen[:limit]

    n_used = len(pal_bgr)
    pal_rgb = [(c & 31, (c >> 5) & 31, (c >> 10) & 31) for c in pal_bgr]
    cache: Dict[int, int] = {}
    indices: List[int] = []
    for c in bgr_pixels:
        if c < 0:
            indices.append(0)
            continue
        idx = cache.get(c)
        if idx is None:
            r0, g0, b0 = c & 31, (c >> 5) & 31, (c >> 10) & 31
            best_i = 1
            best_d = 1 << 30
            for pi in range(1, n_used):
                pr, pg, pb = pal_rgb[pi]
                d = (r0 - pr) * (r0 - pr) + (g0 - pg) * (g0 - pg) + (b0 - pb) * (b0 - pb)
                if d < best_d:
                    best_d = d
                    best_i = pi
                    if d == 0:
                        break
            idx = best_i
            cache[c] = idx
        indices.append(idx)

    return pal_bgr, indices


def quantize_palette_16(pixels: List[Tuple[int, int, int, int]]) -> Tuple[List[int], List[int]]:
    """Quantize RGBA pixels into 16 BGR555 colors (index 0 = transparent) + 4bpp indices."""
    pal_bgr, indices = _rank_bgr555_palette(pixels, 16)
    while len(pal_bgr) < 16:
        pal_bgr.append(0)
    return pal_bgr, indices


def quantize_palette_8bpp(
    pixels: List[Tuple[int, int, int, int]], max_colors: int = 64
) -> Tuple[List[int], List[int]]:
    """Quantize RGBA pixels into up to 256 BGR555 colors (index 0 = transparent) + 8bpp indices."""
    pal_bgr, indices = _rank_bgr555_palette(pixels, max(2, min(256, max_colors)))
    while len(pal_bgr) < 256:
        pal_bgr.append(0)
    return pal_bgr, indices


def _unfilter_scanlines(
    decomp: bytes, w: int, h: int, stride: int, bpp_filter: int, path: pathlib.Path
) -> List[bytes]:
    rows: List[bytes] = []
    prev = bytearray(stride)
    idx = 0
    for _ in range(h):
        flt = decomp[idx]
        idx += 1
        row = bytearray(decomp[idx : idx + stride])
        idx += stride
        if flt == 1:
            for x in range(bpp_filter, stride):
                row[x] = (row[x] + row[x - bpp_filter]) & 0xFF
        elif flt == 2:
            for x in range(stride):
                row[x] = (row[x] + prev[x]) & 0xFF
        elif flt == 3:
            for x in range(stride):
                a = row[x - bpp_filter] if x >= bpp_filter else 0
                row[x] = (row[x] + ((a + prev[x]) >> 1)) & 0xFF
        elif flt == 4:
            for x in range(stride):
                a = row[x - bpp_filter] if x >= bpp_filter else 0
                b = prev[x]
                c = prev[x - bpp_filter] if x >= bpp_filter else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[x] = (row[x] + pr) & 0xFF
        elif flt != 0:
            raise ValueError(f"{path}: unsupported PNG filter {flt}")
        rows.append(bytes(row))
        prev = row
    return rows


def load_png_rgba(path: pathlib.Path) -> Tuple[int, int, List[Tuple[int, int, int, int]]]:
    raw = path.read_bytes()
    if raw[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG file")
    pos = 8
    w = h = bit_depth = color_type = interlace = 0
    idat = bytearray()
    plte = b""
    trns = b""
    while pos + 8 <= len(raw):
        clen = struct.unpack_from(">I", raw, pos)[0]
        ctype = raw[pos + 4 : pos + 8]
        cdata = raw[pos + 8 : pos + 8 + clen]
        pos += 12 + clen
        if ctype == b"IHDR":
            w, h, bit_depth, color_type, _, _, interlace = struct.unpack_from(">IIBBBBB", cdata, 0)
        elif ctype == b"PLTE":
            plte = cdata
        elif ctype == b"tRNS":
            trns = cdata
        elif ctype == b"IDAT":
            idat += cdata
        elif ctype == b"IEND":
            break
    if interlace != 0:
        raise ValueError(f"{path}: interlaced PNG not supported")
    if color_type == 3:
        stride = (w * bit_depth + 7) // 8
        bpp_filter = 1
    elif bit_depth == 8 and color_type in (2, 6):
        bpp_filter = 4 if color_type == 6 else 3
        stride = w * bpp_filter
    else:
        raise ValueError(f"{path}: unsupported PNG bit_depth={bit_depth} color_type={color_type}")

    decomp = zlib.decompress(bytes(idat))
    rows = _unfilter_scanlines(decomp, w, h, stride, bpp_filter, path)
    pal_rgba: List[Tuple[int, int, int, int]] = []
    for i in range(0, len(plte) - 2, 3):
        idx_c = i // 3
        alpha = trns[idx_c] if idx_c < len(trns) else 255
        pal_rgba.append((plte[i], plte[i + 1], plte[i + 2], alpha))

    pixels: List[Tuple[int, int, int, int]] = []
    if color_type == 3:
        mask = (1 << bit_depth) - 1
        ppb = 8 // bit_depth
        for row in rows:
            for x in range(w):
                b = row[(x * bit_depth) // 8]
                shift = (ppb - 1 - (x % ppb)) * bit_depth
                pi = (b >> shift) & mask
                pixels.append(pal_rgba[pi] if pi < len(pal_rgba) else (0, 0, 0, 0))
    elif color_type == 2:
        for row in rows:
            for x in range(w):
                o = x * 3
                pixels.append((row[o], row[o + 1], row[o + 2], 255))
    else:
        for row in rows:
            for x in range(w):
                o = x * 4
                pixels.append((row[o], row[o + 1], row[o + 2], row[o + 3]))
    return w, h, pixels


def write_png_rgba(path: pathlib.Path, w: int, h: int, pixels: List[Tuple[int, int, int, int]]) -> None:
    def chunk(ctype: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(ctype + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + ctype + data + struct.pack(">I", crc)

    raw_rows = bytearray()
    for y in range(h):
        raw_rows.append(0)
        row = pixels[y * w : (y + 1) * w]
        for r, g, b, a in row:
            raw_rows.extend((r & 0xFF, g & 0xFF, b & 0xFF, a & 0xFF))
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    png = bytearray(b"\x89PNG\r\n\x1a\n")
    png += chunk(b"IHDR", ihdr)
    png += chunk(b"IDAT", zlib.compress(bytes(raw_rows)))
    png += chunk(b"IEND", b"")
    path.write_bytes(bytes(png))


def build_single_btx0(width: int, height: int, indices: List[int], pal_bgr: List[int]) -> bytes:
    if width * height != len(indices) or len(pal_bgr) != 16:
        raise ValueError("Invalid pixel or palette size for BTX0")
    s_code = _log2_size_code(width)
    t_code = _log2_size_code(height)
    texel_bytes = (width * height) // 2
    pal_bytes = 32

    tex_dict_size = 44
    pal_dict_size = 40
    tex0_hdr_size = 0x3C
    ofs_tex = tex0_hdr_size + tex_dict_size + pal_dict_size
    ofs_pal = ofs_tex + texel_bytes
    tex0_size = ofs_pal + pal_bytes
    file_size = 0x14 + tex0_size

    buf = bytearray()
    buf += struct.pack("<4sHHIHHI", b"BTX0", 0xFEFF, 1, file_size, 0x10, 1, 0x14)

    tex0_hdr = bytearray(0x3C)
    struct.pack_into("<4sI", tex0_hdr, 0x00, b"TEX0", tex0_size)
    struct.pack_into("<HHHH", tex0_hdr, 0x0C, texel_bytes >> 3, 0x3C, 0, 0)
    struct.pack_into("<I", tex0_hdr, 0x14, ofs_tex)
    struct.pack_into("<HHHH", tex0_hdr, 0x1C, 0, 0x3C, 0, 0)
    struct.pack_into("<II", tex0_hdr, 0x24, ofs_pal, ofs_pal)
    struct.pack_into("<HHHH", tex0_hdr, 0x30, 4, 0, 0x3C + tex_dict_size, 0)
    struct.pack_into("<I", tex0_hdr, 0x38, ofs_pal)
    buf += tex0_hdr

    params = (s_code << 4) | (t_code << 7) | (3 << 10) | (1 << 13)
    extra = (width & 0x7FF) | ((height & 0x7FF) << 11) | (1 << 31)
    tex_dict = bytearray()
    tex_dict += struct.pack("<BBHHH", 0, 1, tex_dict_size, 8, 16)
    tex_dict += struct.pack("<BBBB", 0x7F, 1, 0, 0)
    tex_dict += struct.pack("<BBBB", 0x00, 1, 0, 0)
    tex_dict += struct.pack("<HH", 8, 28)
    tex_dict += struct.pack("<HHI", 0, params, extra)
    tex_dict += b"pl_ow".ljust(16, b"\x00")
    buf += tex_dict

    pal_dict = bytearray()
    pal_dict += struct.pack("<BBHHH", 0, 1, pal_dict_size, 8, 16)
    pal_dict += struct.pack("<BBBB", 0x7F, 1, 0, 0)
    pal_dict += struct.pack("<BBBB", 0x00, 1, 0, 0)
    pal_dict += struct.pack("<HH", 4, 24)
    pal_dict += struct.pack("<HH", 0, 0)
    pal_dict += b"pl_ow_pl".ljust(16, b"\x00")
    buf += pal_dict

    texels = bytearray(texel_bytes)
    for i in range(0, len(indices), 2):
        texels[i // 2] = (indices[i] & 0xF) | ((indices[i + 1] & 0xF) << 4)
    buf += texels
    for c in pal_bgr:
        buf += struct.pack("<H", c & 0x7FFF)
    return bytes(buf)


def build_nclr_16(pal_bgr: List[int]) -> bytes:
    """Build 72-byte 16-color BGR555 Nitro NCLR (`RLCN` + `TTLP`)."""
    if len(pal_bgr) != 16:
        raise ValueError("NCLR requires 16 colors")
    pal_bytes = b"".join(struct.pack("<H", c & 0x7FFF) for c in pal_bgr)
    ttlp_size = 0x18 + len(pal_bytes)  # 0x38
    file_size = 0x10 + ttlp_size       # 0x48 (72 bytes)
    hdr = struct.pack("<4sHHIHH", b"RLCN", 0xFEFF, 0x0100, file_size, 0x0010, 1)
    ttlp = struct.pack("<4sIIIII", b"TTLP", ttlp_size, 3, 0, len(pal_bytes), 0x10)
    return hdr + ttlp + pal_bytes


def build_ncgr_4bpp(w: int, h: int, indices: List[int], linear: bool = False) -> bytes:
    """Build 4bpp Nitro NCGR (tiled, linear=False) or NCBR (linear=True)."""
    if w % 8 != 0 or h % 8 != 0 or len(indices) != w * h:
        raise ValueError(f"NCGR dimensions must be multiples of 8 (got {w}x{h})")
    tiles_w = w // 8
    tiles_h = h // 8
    data_size = (w * h) // 2
    px = bytearray(data_size)

    if linear:
        for i in range(0, len(indices), 2):
            px[i // 2] = (indices[i] & 0xF) | ((indices[i + 1] & 0xF) << 4)
    else:
        for ty in range(tiles_h):
            for tx in range(tiles_w):
                tile_idx = ty * tiles_w + tx
                base = tile_idx * 32
                for py in range(8):
                    y = ty * 8 + py
                    for px_i in range(0, 8, 2):
                        x = tx * 8 + px_i
                        p0 = indices[y * w + x] & 0xF
                        p1 = indices[y * w + x + 1] & 0xF
                        px[base + py * 4 + (px_i // 2)] = p0 | (p1 << 4)

    rahc_size = 0x20 + data_size
    file_size = 0x10 + rahc_size
    rgcn = struct.pack("<4sHHIHH", b"RGCN", 0xFEFF, 0x0100, file_size, 0x0010, 1)
    # RAHC chunk header is exact 0x20 bytes:
    # u16 tilesY (+0x08), u16 tilesX (+0x0A), u32 fmt (+0x0C),
    # u32 unk (+0x10), u32 linear (+0x14),
    # u32 dataSize (+0x18), u32 dataOffFromBody (+0x1C)
    rahc = struct.pack(
        "<4sIHHIIIII",
        b"RAHC",
        rahc_size,
        tiles_h,
        tiles_w,
        3,
        0,
        1 if linear else 0,
        data_size,
        0x18,
    )
    assert len(rgcn) + len(rahc) == 0x30
    return rgcn + rahc + bytes(px)


def encode_ow_png(path: pathlib.Path) -> bytes:
    w, h, px = load_png_rgba(path)
    pal, idx = quantize_palette_16(px)
    return build_single_btx0(w, h, idx, pal)


def encode_g2d_png(
    path: pathlib.Path, pad_to: Optional[Tuple[int, int]] = None, make_linear: bool = False
) -> Tuple[bytes, Optional[bytes], bytes]:
    w, h, px = load_png_rgba(path)
    if pad_to is not None:
        tw, th = pad_to
        if w > tw or h > th:
            raise ValueError(f"{path}: {w}x{h} exceeds target {tw}x{th}")
        padded: List[Tuple[int, int, int, int]] = [(0, 0, 0, 0)] * (tw * th)
        for y in range(h):
            for x in range(w):
                padded[y * tw + x] = px[y * w + x]
        w, h, px = tw, th, padded
    pal, idx = quantize_palette_16(px)
    ncgr = build_ncgr_4bpp(w, h, idx, linear=False)
    ncbr = build_ncgr_4bpp(w, h, idx, linear=True) if make_linear else None
    nclr = build_nclr_16(pal)
    return ncgr, ncbr, nclr


def build_nclr_256(pal_bgr: List[int]) -> bytes:
    """Build 536-byte 256-color BGR555 Nitro NCLR (`RLCN` + `TTLP`, fmt=4)."""
    if len(pal_bgr) != 256:
        raise ValueError("256-color NCLR requires 256 colors")
    pal_bytes = b"".join(struct.pack("<H", c & 0x7FFF) for c in pal_bgr)
    ttlp_size = 0x18 + len(pal_bytes)  # 0x218
    file_size = 0x10 + ttlp_size       # 0x228 (552 bytes)
    hdr = struct.pack("<4sHHIHH", b"RLCN", 0xFEFF, 0x0100, file_size, 0x0010, 1)
    ttlp = struct.pack("<4sIIIII", b"TTLP", ttlp_size, 4, 0, len(pal_bytes), 0x10)
    return hdr + ttlp + pal_bytes


def build_ncgr_8bpp(w: int, h: int, indices: List[int]) -> bytes:
    """Build 8bpp tiled Nitro NCGR (`RGCN` + `RAHC`, fmt=4)."""
    if w % 8 != 0 or h % 8 != 0 or len(indices) != w * h:
        raise ValueError(f"NCGR dimensions must be multiples of 8 (got {w}x{h})")
    tiles_w = w // 8
    tiles_h = h // 8
    data_size = w * h
    px = bytearray(data_size)

    for ty in range(tiles_h):
        for tx in range(tiles_w):
            tile_idx = ty * tiles_w + tx
            base = tile_idx * 64
            for py in range(8):
                y = ty * 8 + py
                row_off = y * w + tx * 8
                for px_i in range(8):
                    px[base + py * 8 + px_i] = indices[row_off + px_i] & 0xFF

    rahc_size = 0x20 + data_size
    file_size = 0x10 + rahc_size
    rgcn = struct.pack("<4sHHIHH", b"RGCN", 0xFEFF, 0x0100, file_size, 0x0010, 1)
    rahc = struct.pack(
        "<4sIHHIIIII",
        b"RAHC",
        rahc_size,
        tiles_h,
        tiles_w,
        4,
        0,
        0,
        data_size,
        0x18,
    )
    assert len(rgcn) + len(rahc) == 0x30
    return rgcn + rahc + bytes(px)


def encode_xtrans_png(path: pathlib.Path) -> Tuple[bytes, bytes]:
    w, h, px = load_png_rgba(path)
    if w != 128 or h != 192:
        raise ValueError(f"{path}: Xtransceiver portrait must be 128x192 (got {w}x{h})")
    pal, idx = quantize_palette_8bpp(px, max_colors=64)
    ncgr = build_ncgr_8bpp(w, h, idx)
    nclr = build_nclr_256(pal)
    return ncgr, nclr


def encode_vs_png(path: pathlib.Path) -> Tuple[bytes, bytes]:
    """Encode 128x128 VS cut-in portrait as 4bpp tiled NCGR + 256-entry NCLR (a/1/8/0)."""
    w, h, px = load_png_rgba(path)
    if w != 128 or h != 128:
        raise ValueError(f"{path}: VS portrait must be 128x128 (got {w}x{h})")
    pal16, idx = quantize_palette_16(px)
    ncgr = build_ncgr_4bpp(w, h, idx, linear=False)
    nclr = build_nclr_256(pal16 + [0] * (256 - len(pal16)))
    return ncgr, nclr


def compress_lz10(data: bytes) -> bytes:
    """Compress raw bytes into Nintendo DS LZ10 (`0x10` header + flag blocks)."""
    n = len(data)
    if n >= (1 << 24):
        raise ValueError("Data too large for DS LZ10 header")
    out = bytearray(struct.pack("<I", 0x10 | (n << 8)))
    last_positions: Dict[bytes, List[int]] = {}
    i = 0

    while i < n:
        flag_pos = len(out)
        out.append(0)
        flags = 0
        for bit in range(8):
            if i >= n:
                break
            best_len = 0
            best_disp = 0
            if i + 3 <= n:
                key = data[i : i + 3]
                cands = last_positions.get(key)
                if cands:
                    max_len = min(18, n - i)
                    for pos in reversed(cands):
                        disp = i - pos
                        if disp > 4096:
                            break
                        if disp < 1:
                            continue
                        ml = 3
                        while ml < max_len and data[pos + ml] == data[i + ml]:
                            ml += 1
                        if ml > best_len:
                            best_len = ml
                            best_disp = disp
                            if best_len == 18:
                                break
            if best_len >= 3:
                flags |= (1 << (7 - bit))
                enc_disp = best_disp - 1
                enc_len = best_len - 3
                out.append(((enc_len & 0x0F) << 4) | ((enc_disp >> 8) & 0x0F))
                out.append(enc_disp & 0xFF)
                for k in range(i, min(i + best_len, n - 2)):
                    tk = data[k : k + 3]
                    lst = last_positions.setdefault(tk, [])
                    lst.append(k)
                    if len(lst) > 32:
                        del lst[0]
                i += best_len
            else:
                out.append(data[i])
                if i + 3 <= n:
                    tk = data[i : i + 3]
                    lst = last_positions.setdefault(tk, [])
                    lst.append(i)
                    if len(lst) > 32:
                        del lst[0]
                i += 1
        out[flag_pos] = flags
    return bytes(out)


def decompress_lz10(blob: bytes) -> bytes:
    """Exact Nintendo DS LZ10 (`0x10`) decoder matching MI_UncompressLZ8."""
    if len(blob) < 4 or (blob[0] & 0x0F) != 0:
        raise ValueError("Not a plain DS LZ10 stream")
    size = struct.unpack_from("<I", blob, 0)[0] >> 8
    src = 4
    dst = bytearray()
    while len(dst) < size:
        if src >= len(blob):
            raise ValueError("Truncated LZ10 stream")
        flags = blob[src]
        src += 1
        for _ in range(8):
            if len(dst) >= size:
                break
            if (flags & 0x80) == 0:
                if src >= len(blob):
                    raise ValueError("Truncated LZ10 literal")
                dst.append(blob[src])
                src += 1
            else:
                if src + 1 >= len(blob):
                    raise ValueError("Truncated LZ10 match")
                b0 = blob[src]
                b1 = blob[src + 1]
                src += 2
                length = (b0 >> 4) + 3
                disp = (((b0 & 0x0F) << 8) | b1) + 1
                for _ in range(length):
                    dst.append(dst[-disp])
                    if len(dst) >= size:
                        break
            flags = (flags << 1) & 0xFF
    return bytes(dst[:size])


def ensure_lz10_ncgr(blob: bytes) -> bytes:
    """Wrap uncompressed RGCN character data in DS LZ10 compression for MCSS."""
    if len(blob) >= 4 and blob[:4] == b"RGCN":
        return compress_lz10(blob)
    return blob


def write_bwpp(entries: Dict[int, bytes], out_path: pathlib.Path) -> None:
    items = sorted(entries.items())
    count = len(items)
    header_total = 16 + count * 12
    cur_off = header_total
    table = bytearray()
    payload = bytearray()
    for slot_id, blob in items:
        table += struct.pack("<HHII", slot_id, 0, cur_off, len(blob))
        payload += blob
        cur_off += len(blob)
        pad = (-len(blob)) & 3
        if pad:
            payload += b"\x00" * pad
            cur_off += pad
    hdr = struct.pack("<4sHHII", BWPP_MAGIC, BWPP_VERSION, count, 0, 0)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(hdr + bytes(table) + bytes(payload))


def cmd_pack(inp_dir: pathlib.Path, out_path: pathlib.Path) -> None:
    if not inp_dir.is_dir():
        raise FileNotFoundError(f"Input directory not found: {inp_dir}")

    slots: Dict[int, bytes] = {}

    # 1. Overworld BTX0 slots (0..11)
    for slot_id, stem in OW_STEMS.items():
        btx = inp_dir / f"{stem}.btx0"
        nsb = inp_dir / f"{stem}.nsbtx"
        png = inp_dir / f"{stem}.png"
        if btx.is_file():
            slots[slot_id] = btx.read_bytes()
        elif nsb.is_file():
            slots[slot_id] = nsb.read_bytes()
        elif png.is_file():
            slots[slot_id] = encode_ow_png(png)

    # 2. Battle Back (12=NCGR, 13=NCBR, 14=NCLR) -- NCGR/NCBR must be DS LZ10 compressed for MCSS
    bb_png = inp_dir / "hero_battle_back.png"
    if bb_png.is_file():
        slots[12], slots[13], slots[14] = encode_g2d_png(bb_png, make_linear=True)
    for sid, fn in ((12, "hero_battle_back.ncgr"), (13, "hero_battle_back.ncbr"), (14, "hero_battle_back.nclr")):
        p = inp_dir / fn
        if p.is_file():
            slots[sid] = p.read_bytes()
    if 12 in slots:
        slots[12] = ensure_lz10_ncgr(slots[12])
    if 13 in slots:
        slots[13] = ensure_lz10_ncgr(slots[13])

    # 3. Battle Front / Trainer Card (15=NCGR, 16=NCBR, 17=NCLR) -- NCGR/NCBR must be DS LZ10 compressed
    bf_png = inp_dir / "hero_battle_front.png"
    if bf_png.is_file():
        slots[15], slots[16], slots[17] = encode_g2d_png(bf_png, make_linear=True)
    for sid, fn in ((15, "hero_battle_front.ncgr"), (16, "hero_battle_front.ncbr"), (17, "hero_battle_front.nclr")):
        p = inp_dir / fn
        if p.is_file():
            slots[sid] = p.read_bytes()
    if 15 in slots:
        slots[15] = ensure_lz10_ncgr(slots[15])
    if 16 in slots:
        slots[16] = ensure_lz10_ncgr(slots[16])

    # 4. Title / X-Menu character sprite (18=NCGR, 19=NCLR)
    ht_png = inp_dir / "hero_title.png"
    if ht_png.is_file():
        ncgr, _, nclr = encode_g2d_png(ht_png, make_linear=False)
        slots[18] = ncgr
        slots[19] = nclr
    for sid, fn in ((18, "hero_title.ncgr"), (19, "hero_title.nclr")):
        p = inp_dir / fn
        if p.is_file():
            slots[sid] = p.read_bytes()

    # 5. Bag Skateboard Icon (20=NCGR, 21=NCLR)
    ic_png = inp_dir / "skateboard_icon.png"
    if ic_png.is_file():
        ncgr, _, nclr = encode_g2d_png(ic_png, pad_to=(32, 32), make_linear=False)
        slots[20] = ncgr
        slots[21] = nclr
    for sid, fn in ((20, "skateboard_icon.ncgr"), (21, "skateboard_icon.nclr")):
        p = inp_dir / fn
        if p.is_file():
            slots[sid] = p.read_bytes()

    # 6. Xtransceiver Portrait (22=8bpp LZ10 NCGR, 23=256-entry NCLR)
    xt_png = inp_dir / "hero_xtrans.png"
    if xt_png.is_file():
        ncgr, nclr = encode_xtrans_png(xt_png)
        slots[22] = ensure_lz10_ncgr(ncgr)
        slots[23] = nclr
    for sid, fn in ((22, "hero_xtrans.ncgr"), (23, "hero_xtrans.nclr")):
        p = inp_dir / fn
        if p.is_file():
            slots[sid] = p.read_bytes()
    if 22 in slots:
        slots[22] = ensure_lz10_ncgr(slots[22])

    # 7. Overworld VS Cut-In Mugshot (24=4bpp LZ10 NCGR, 25=256-entry NCLR)
    vs_png = inp_dir / "hero_vs.png"
    if vs_png.is_file():
        ncgr, nclr = encode_vs_png(vs_png)
        slots[24] = ensure_lz10_ncgr(ncgr)
        slots[25] = nclr
    for sid, fn in ((24, "hero_vs.ncgr"), (25, "hero_vs.nclr")):
        p = inp_dir / fn
        if p.is_file():
            slots[sid] = p.read_bytes()
    if 24 in slots:
        slots[24] = ensure_lz10_ncgr(slots[24])

    # 8. Fly Animation Overworld BTX0 sheet (26=hero_fly.btx0, 32x128 4-frame strip)
    fly_btx = inp_dir / "hero_fly.btx0"
    fly_nsb = inp_dir / "hero_fly.nsbtx"
    fly_png = inp_dir / "hero_fly.png"
    if fly_btx.is_file():
        slots[26] = fly_btx.read_bytes()
    elif fly_nsb.is_file():
        slots[26] = fly_nsb.read_bytes()
    elif fly_png.is_file():
        slots[26] = encode_ow_png(fly_png)

    if not slots:
        raise RuntimeError(f"No recognized player pack assets found in {inp_dir}")

    write_bwpp(slots, out_path)
    print(f"Packed {len(slots)} slot(s) into {out_path} ({out_path.stat().st_size} bytes)")
    for sid in sorted(slots):
        print(f"  slot {sid:2d} ({SLOT_NAMES[sid]}): {len(slots[sid])} bytes")


def cmd_inspect(path: pathlib.Path) -> Dict[int, bytes]:
    raw = path.read_bytes()
    if len(raw) < 16 or raw[:4] != BWPP_MAGIC:
        raise ValueError(f"{path}: invalid BWPP magic")
    ver, cnt, _, _ = struct.unpack_from("<HHII", raw, 4)
    if ver != BWPP_VERSION or 16 + cnt * 12 > len(raw):
        raise ValueError(f"{path}: invalid BWPP header")
    out: Dict[int, bytes] = {}
    print(f"{path}: BWPP v{ver}, {cnt} entries, {len(raw)} bytes")
    for i in range(cnt):
        sid, _, doff, dsz = struct.unpack_from("<HHII", raw, 16 + i * 12)
        blob = raw[doff : doff + dsz]
        if len(blob) != dsz:
            raise ValueError(f"Truncated slot {sid}")
        out[sid] = blob
        print(f"  [{i:2d}] slot={sid:2d} name={SLOT_NAMES.get(sid, '?')} size={dsz} hdr={blob[:4]!r}")
    return out


def selftest() -> None:
    with tempfile.TemporaryDirectory() as td:
        d = pathlib.Path(td)
        # Synthesize 32x1024 OW sheet, 256x128 battle sheet, 24x24 icon
        ow_px = [(0, 0, 0, 0)] * (32 * 1024)
        for i in range(32 * 32):
            ow_px[i] = (40, 140, 60, 255) if (i % 3 == 0) else (25, 25, 30, 255)
        write_png_rgba(d / "hero_walk.png", 32, 1024, ow_px)
        write_png_rgba(d / "hero_skateboard.png", 32, 1024, ow_px)
        write_png_rgba(d / "vanilla_hero_skateboard.png", 32, 1024, ow_px)

        btl_px = [(20, 40, 90, 255) if (i % 5) else (0, 0, 0, 0) for i in range(256 * 128)]
        write_png_rgba(d / "hero_battle_back.png", 256, 128, btl_px)

        icon_px = [(220, 60, 40, 255) if (i % 2) else (0, 0, 0, 0) for i in range(24 * 24)]
        write_png_rgba(d / "skateboard_icon.png", 24, 24, icon_px)

        xt_px = [(40, 120, 80, 255) if (y >= 48) else (0, 0, 0, 0) for y in range(192) for _x in range(128)]
        write_png_rgba(d / "hero_xtrans.png", 128, 192, xt_px)

        vs_px = [(200, 40, 40, 255) if (16 <= y < 112) else (0, 0, 0, 0) for y in range(128) for _x in range(128)]
        write_png_rgba(d / "hero_vs.png", 128, 128, vs_px)

        fly_px = [(40, 140, 60, 255) if (i % 3 == 0) else (25, 25, 30, 255) for i in range(32 * 128)]
        write_png_rgba(d / "hero_fly.png", 32, 128, fly_px)

        out = d / "test.bwpp"
        cmd_pack(d, out)
        parsed = cmd_inspect(out)
        assert sorted(parsed.keys()) == [0, 2, 10, 12, 13, 14, 20, 21, 22, 23, 24, 25, 26]
        assert parsed[26][:4] == b"BTX0" and len(parsed[26]) == 20 + 0x90 + 2048 + 32
        assert parsed[0][:4] == b"BTX0" and len(parsed[0]) == 20 + 0x90 + 16384 + 32
        assert parsed[12][0] == 0x10 and parsed[13][0] == 0x10
        dec12 = decompress_lz10(parsed[12])
        dec13 = decompress_lz10(parsed[13])
        assert dec12[:4] == b"RGCN" and dec12[0x10:0x14] == b"RAHC"
        assert dec13[:4] == b"RGCN" and dec13[0x10:0x14] == b"RAHC"
        assert struct.unpack_from("<I", dec12, 0x24)[0] == 0
        assert struct.unpack_from("<I", dec13, 0x24)[0] == 1
        assert parsed[14][:4] == b"RLCN" and len(parsed[14]) == 72
        assert parsed[20][:4] == b"RGCN" and len(parsed[20]) == 0x30 + 512
        assert parsed[21][:4] == b"RLCN" and len(parsed[21]) == 72
        dec22 = decompress_lz10(parsed[22])
        assert dec22[:4] == b"RGCN" and len(dec22) == 0x30 + 0x6000
        assert struct.unpack_from("<I", dec22, 0x1C)[0] == 4
        assert parsed[23][:4] == b"RLCN" and len(parsed[23]) == 552
        dec24 = decompress_lz10(parsed[24])
        assert dec24[:4] == b"RGCN" and len(dec24) == 0x30 + 0x2000
        assert struct.unpack_from("<I", dec24, 0x1C)[0] == 3
        assert parsed[25][:4] == b"RLCN" and len(parsed[25]) == 552
    print("pack_player_pack.py: self-test OK")


def main(argv: List[str]) -> int:
    if "--selftest" in argv or "self-test" in argv:
        selftest()
        return 0
    ap = argparse.ArgumentParser(description="Pokemon Grayscale Player Sprite & Skateboard Packer")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p_pack = sub.add_parser("pack", help="Pack PNG / Nitro assets or a 1024x704 master template PNG into a .bwpp file")
    src_g = p_pack.add_mutually_exclusive_group(required=True)
    src_g.add_argument("--input", "-i", type=pathlib.Path)
    src_g.add_argument("--template", "-t", type=pathlib.Path)
    p_pack.add_argument("--output", "-o", type=pathlib.Path, required=True)
    p_insp = sub.add_parser("inspect", help="Inspect a .bwpp file")
    p_insp.add_argument("file", type=pathlib.Path)
    ns = ap.parse_args(argv)
    if ns.cmd == "pack":
        if ns.template is not None:
            _here = pathlib.Path(__file__).resolve().parent
            if str(_here) not in sys.path:
                sys.path.insert(0, str(_here))
            from player_template import slice_template_to_slots

            slots = slice_template_to_slots(ns.template)
            if not slots:
                raise RuntimeError(f"No drawn sprites found in template {ns.template}")
            write_bwpp(slots, ns.output)
            print(f"Packed {len(slots)} slot(s) from template {ns.template} into {ns.output} ({ns.output.stat().st_size} bytes)")
            for sid in sorted(slots):
                print(f"  slot {sid:2d} ({SLOT_NAMES[sid]}): {len(slots[sid])} bytes")
        else:
            cmd_pack(ns.input, ns.output)
    elif ns.cmd == "inspect":
        cmd_inspect(ns.file)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
