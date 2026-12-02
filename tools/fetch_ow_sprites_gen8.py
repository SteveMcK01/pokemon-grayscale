#!/usr/bin/env python3
"""
tools/fetch_ow_sprites_gen8.py -- Fetch and pack 649-species Modern Gen 8 Box
sprites from msikma/pokesprite (MIT License) into pokebw_ow_sprites_gen8.bwsp.

Uses a sparse shallow clone of msikma/pokesprite (data/pokemon.json,
pokemon-gen8/regular, pokemon-gen8/shiny), maps #001-#649 + shiny + Gen 5
alternate forms, constructs 4-direction 2-frame bounce strips in Gen 5 animId=14
order, auto-scales 32x32 / 64x64 billboards based on sprite bounds, and writes
pokebw_ow_sprites_gen8.bwsp.

Usage:
  python3 tools/fetch_ow_sprites_gen8.py [--cache DIR] [--output PATH] [--force]
  python3 tools/fetch_ow_sprites_gen8.py --self-test
"""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
from typing import Dict, List, Optional, Tuple

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import pack_ow_sprites as packer  # noqa: E402

REPO = "https://github.com/msikma/pokesprite.git"
PACK_REV = "v1"
PACK_NAME = f"pokebw_ow_sprites_gen8-{PACK_REV}.bwsp"
MAX_SLOTS = 2048

# Map (dex_num, pokesprite_form_key) -> Gen 5 form_idx matching a/0/1/6
GEN5_FORM_MAP: Dict[Tuple[int, str], int] = {
    **{(201, chr(ord("b") + i)): i + 1 for i in range(25)},
    (201, "exclamation"): 26,
    (201, "question"): 27,
    (351, "sunny"): 1,
    (351, "rainy"): 2,
    (351, "snowy"): 3,
    (386, "attack"): 1,
    (386, "defense"): 2,
    (386, "speed"): 3,
    (412, "sandy"): 1,
    (412, "trash"): 2,
    (413, "sandy"): 1,
    (413, "trash"): 2,
    (421, "sunshine"): 1,
    (422, "east"): 1,
    (423, "east"): 1,
    (479, "heat"): 1,
    (479, "wash"): 2,
    (479, "frost"): 3,
    (479, "fan"): 4,
    (479, "mow"): 5,
    (487, "origin"): 1,
    (492, "sky"): 1,
    (493, "fighting"): 1,
    (493, "flying"): 2,
    (493, "poison"): 3,
    (493, "ground"): 4,
    (493, "rock"): 5,
    (493, "bug"): 6,
    (493, "ghost"): 7,
    (493, "steel"): 8,
    (493, "fire"): 9,
    (493, "water"): 10,
    (493, "grass"): 11,
    (493, "electric"): 12,
    (493, "psychic"): 13,
    (493, "ice"): 14,
    (493, "dragon"): 15,
    (493, "dark"): 16,
    (550, "blue-striped"): 1,
    (555, "zen"): 1,
    (585, "summer"): 1,
    (585, "autumn"): 2,
    (585, "winter"): 3,
    (586, "summer"): 1,
    (586, "autumn"): 2,
    (586, "winter"): 3,
    (641, "therian"): 1,
    (642, "therian"): 1,
    (645, "therian"): 1,
    (646, "white"): 1,
    (646, "black"): 2,
    (647, "resolute"): 1,
    (648, "pirouette"): 1,
    (649, "burn"): 3,
    (649, "chill"): 4,
    (649, "douse"): 1,
    (649, "shock"): 2,
}


def default_cache_dir() -> pathlib.Path:
    env = os.environ.get("EIDOS_OW_SPRITES_CACHE")
    if env:
        return pathlib.Path(env)
    if os.name == "nt":
        base = pathlib.Path(os.environ.get("LOCALAPPDATA") or os.path.expanduser("~"))
        return base / "eidos" / "ow_sprites"
    if sys.platform == "darwin":
        return pathlib.Path.home() / "Library" / "Caches" / "eidos" / "ow_sprites"
    base = pathlib.Path(os.environ.get("XDG_CACHE_HOME") or os.path.expanduser("~/.cache"))
    return base / "eidos" / "ow_sprites"


def run_git(args: List[str], cwd: Optional[pathlib.Path] = None) -> None:
    cmd = ["git"] + args
    res = subprocess.run(cmd, cwd=str(cwd) if cwd else None, check=False, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd)} failed ({res.returncode}):\n{res.stderr.strip()}")


def ensure_sparse_checkout(src_dir: pathlib.Path, force: bool) -> None:
    sentinel = src_dir / "data" / "pokemon.json"
    if sentinel.is_file() and not force:
        return
    if src_dir.exists():
        shutil.rmtree(src_dir)
    src_dir.parent.mkdir(parents=True, exist_ok=True)
    print(f"fetch_ow_sprites_gen8: cloning sparse checkout {REPO}")
    run_git(["clone", "--depth", "1", "--filter=blob:none", "--no-checkout", REPO, str(src_dir)])
    run_git(["sparse-checkout", "init", "--no-cone"], cwd=src_dir)
    run_git(
        [
            "sparse-checkout",
            "set",
            "/data/pokemon.json",
            "/pokemon-gen8/regular",
            "/pokemon-gen8/shiny",
        ],
        cwd=src_dir,
    )
    run_git(["checkout"], cwd=src_dir)


def _hflip_rgba(w: int, h: int, px: List[Tuple[int, int, int, int]]) -> List[Tuple[int, int, int, int]]:
    out: List[Tuple[int, int, int, int]] = []
    for y in range(h):
        row = px[y * w : (y + 1) * w]
        out.extend(row[::-1])
    return out


def _shift_up_1px(w: int, h: int, px: List[Tuple[int, int, int, int]]) -> List[Tuple[int, int, int, int]]:
    if h <= 1:
        return px
    return px[w:] + [(0, 0, 0, 0)] * w


def encode_box_icon_to_btx0(png_path: pathlib.Path) -> Tuple[bytes, int]:
    """
    Convert a single Gen 8 box sprite PNG (default facing left) into an 8-frame
    [Up0, Up1, Down0, Down1, Left0, Left1, Right0, Right1] Gen 5 BTX0 billboard
    with subtle 1px walk bounce and left/right mirroring.
    """
    w, h, px = packer.load_rgba(png_path)
    px_flip = _hflip_rgba(w, h, px)
    px_bounce = _shift_up_1px(w, h, px)
    px_flip_bounce = _shift_up_1px(w, h, px_flip)

    frames = [
        (w, h, px_flip),        # Up0
        (w, h, px_flip_bounce), # Up1
        (w, h, px),             # Down0
        (w, h, px_bounce),      # Down1
        (w, h, px),             # Left0
        (w, h, px_bounce),      # Left1
        (w, h, px_flip),        # Right0
        (w, h, px_flip_bounce), # Right1
    ]
    return packer.encode_rgba_frames_to_btx0(frames)


def _resolve_form_png(folder: pathlib.Path, slug: str, form_key: str) -> Optional[pathlib.Path]:
    candidates = [
        folder / f"{slug}.png" if form_key == "$" else folder / f"{slug}-{form_key}.png",
    ]
    if form_key == "a" or form_key == "normal" or form_key == "plant" or form_key == "land":
        candidates.append(folder / f"{slug}.png")
    for p in candidates:
        if p.is_file():
            return p
    return None


def build_pack_from_checkout(src_dir: pathlib.Path, out_bwsp: pathlib.Path) -> Tuple[int, int, int, int]:
    meta_path = src_dir / "data" / "pokemon.json"
    meta = json.loads(meta_path.read_text(encoding="utf-8"))

    reg_dir = src_dir / "pokemon-gen8" / "regular"
    shy_dir = src_dir / "pokemon-gen8" / "shiny"

    entries: Dict[Tuple[int, int, int], Tuple[int, int, int, bytes, int, int, int, int, int, int]] = {}
    for sp in range(1, 650):
        info = meta.get(f"{sp:03d}")
        if not info:
            continue
        slug = info["slug"]["eng"]
        forms = info.get("gen-8", {}).get("forms", {"$": {}})

        for shiny_flag, root_dir in ((0, reg_dir), (1, shy_dir)):
            base_png = _resolve_form_png(root_dir, slug, "$")
            if base_png is not None:
                btx, mdl_size = encode_box_icon_to_btx0(base_png)
                entries[(sp, 0, shiny_flag)] = (
                    sp, 0, shiny_flag, btx, mdl_size, packer.ANIM_ID_DEFAULT, 0, 0, 0, 1
                )

            for fkey, fmeta in forms.items():
                if fkey == "$":
                    continue
                if isinstance(fmeta, dict) and fmeta.get("is_alias_of") == "$":
                    continue
                fidx = GEN5_FORM_MAP.get((sp, fkey))
                if fidx is None:
                    continue
                fpng = _resolve_form_png(root_dir, slug, fkey)
                if fpng is None or (sp, fidx, shiny_flag) in entries:
                    continue
                if len(entries) >= MAX_SLOTS:
                    continue
                btx, mdl_size = encode_box_icon_to_btx0(fpng)
                entries[(sp, fidx, shiny_flag)] = (
                    sp, fidx, shiny_flag, btx, mdl_size, packer.ANIM_ID_DEFAULT, 0, 0, 0, 1
                )

    packer.write_bwsp(list(entries.values()), out_bwsp)
    count, normal, shiny, forms_cnt = packer.inspect_bwsp(out_bwsp)
    if normal < 649 or shiny < 649:
        raise RuntimeError(f"Incomplete Gen8 PokéSprite pack: normal={normal}, shiny={shiny}")
    return count, normal, shiny, forms_cnt


def run_self_test() -> int:
    import struct
    import zlib

    def write_rgba_png(path: pathlib.Path, w: int, h: int, rgba: List[Tuple[int, int, int, int]]) -> None:
        def chunk(ctype: bytes, data: bytes) -> bytes:
            crc = zlib.crc32(ctype + data) & 0xFFFFFFFF
            return struct.pack(">I", len(data)) + ctype + data + struct.pack(">I", crc)

        ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
        raw_rows = bytearray()
        for y in range(h):
            raw_rows.append(0)
            for x in range(w):
                raw_rows.extend(rgba[y * w + x])
        path.write_bytes(
            b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(bytes(raw_rows)))
            + chunk(b"IEND", b"")
        )

    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        # Small 68x56 box icon (opaque box 20x18 -> should pack to 32x256 mdl_size=0)
        px_sm = [(0, 0, 0, 0)] * (68 * 56)
        for y in range(28, 46):
            for x in range(24, 44):
                px_sm[y * 68 + x] = (90, 190, 90, 255)
        p_sm = tmp / "snivy.png"
        write_rgba_png(p_sm, 68, 56, px_sm)
        btx_sm, mdl_sm = encode_box_icon_to_btx0(p_sm)
        assert mdl_sm == 0 and packer.validate_btx0(btx_sm) == (32, 256, 3)

        # Large 68x56 box icon (opaque box 50x40 -> should pack to 64x512 mdl_size=2)
        px_lg = [(0, 0, 0, 0)] * (68 * 56)
        for y in range(10, 50):
            for x in range(8, 58):
                px_lg[y * 68 + x] = (230, 230, 240, 255)
        p_lg = tmp / "reshiram.png"
        write_rgba_png(p_lg, 68, 56, px_lg)
        btx_lg, mdl_lg = encode_box_icon_to_btx0(p_lg)
        assert mdl_lg == 2 and packer.validate_btx0(btx_lg) == (64, 512, 3)

        bwsp_p = tmp / "test_gen8.bwsp"
        packer.write_bwsp(
            [
                (495, 0, 0, btx_sm, mdl_sm, packer.ANIM_ID_DEFAULT, 0, 0, 0, 1),
                (643, 0, 0, btx_lg, mdl_lg, packer.ANIM_ID_DEFAULT, 0, 0, 0, 2),
            ],
            bwsp_p,
        )
        assert packer.inspect_bwsp(bwsp_p) == (2, 2, 0, 0)

    print("fetch_ow_sprites_gen8.py self-test OK (68x56 PokéSprite slicing, 32x32/64x64 auto-scale, BWSP verified)")
    return 0


def main(argv: List[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cache", type=pathlib.Path, default=None)
    ap.add_argument("--output", type=pathlib.Path, default=None)
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args(argv)

    if args.self_test:
        return run_self_test()

    cache = args.cache if args.cache is not None else default_cache_dir()
    cache.mkdir(parents=True, exist_ok=True)
    cached_pack = cache / PACK_NAME
    src_dir = cache / "pokesprite-master"

    need_build = args.force or not cached_pack.is_file()
    if not need_build:
        try:
            count, normal, shiny, _ = packer.inspect_bwsp(cached_pack)
            if normal < 649 or shiny < 649 or count > MAX_SLOTS:
                need_build = True
        except Exception:
            need_build = True

    if need_build:
        ensure_sparse_checkout(src_dir, force=args.force)
        build_pack_from_checkout(src_dir, cached_pack)

    if args.output is not None:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(cached_pack, args.output)
        out_path = args.output
    else:
        out_path = cached_pack

    print(str(out_path).replace("\\", "/"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
