#!/usr/bin/env python3
"""
tools/fetch_ow_sprites_pmd.py -- Fetch and pack 649-species Pokémon Mystery
Dungeon (PMD) overworld/follower sprites from PMDCollab/SpriteCollab
(CC BY-NC 4.0) into pokebw_ow_sprites_pmd.bwsp.

Downloads tracker.json and only the needed Walk-Anim.png / Idle-Anim.png and
AnimData.xml files for National Dex #001-#649 (plus shiny and Gen 5 forms) via
raw.githubusercontent.com so CI never has to clone the full multi-GB repo.

Usage:
  python3 tools/fetch_ow_sprites_pmd.py [--cache DIR] [--output PATH] [--ref master] [--force]
  python3 tools/fetch_ow_sprites_pmd.py --self-test
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import pathlib
import shutil
import sys
import tempfile
import time
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET
from typing import Dict, List, Optional, Tuple

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import pack_ow_sprites as packer  # noqa: E402

DEFAULT_REF = "master"
RAW_BASE = "https://raw.githubusercontent.com/PMDCollab/SpriteCollab"
PACK_REV = "v1"
PACK_NAME = f"pokebw_ow_sprites_pmd-{PACK_REV}.bwsp"
MAX_SLOTS = 2048

# Gen 5 form index mapping matched to a/0/1/6 and tools/fetch_ow_sprites.py.
# Keyed by (dex_num, normalized_pmd_subgroup_name) -> Gen 5 form index.
PMD_FORM_MAP: Dict[Tuple[int, str], int] = {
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
    (550, "blue"): 1,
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
    (649, "douse"): 1,
    (649, "shock"): 2,
    (649, "burn"): 3,
    (649, "chill"): 4,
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


def _download_bytes(url: str, retries: int = 4) -> Optional[bytes]:
    last_err: Optional[Exception] = None
    for attempt in range(retries):
        req = urllib.request.Request(
            url,
            headers={"User-Agent": "pokemon-grayscale-bwsp/1.0"},
        )
        try:
            with urllib.request.urlopen(req, timeout=25) as resp:
                return resp.read()
        except urllib.error.HTTPError as e:
            if e.code == 404:
                return None
            last_err = e
        except Exception as e:
            last_err = e
        if attempt + 1 < retries:
            time.sleep(0.35 * (attempt + 1))
    if last_err is not None:
        raise last_err
    return None


def ensure_cached_file(url: str, dst: pathlib.Path, force: bool = False) -> bool:
    if dst.is_file() and dst.stat().st_size > 0 and not force:
        return True
    data = _download_bytes(url)
    if data is None or len(data) == 0:
        return False
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(dst.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, dst)
    return True


def parse_pmd_anim_data(
    xml_bytes: bytes, preferred_anim: str = "Walk"
) -> Tuple[str, int, int, int]:
    """
    Parse PMDCollab AnimData.xml and return:
      (resolved_png_prefix, frame_w, frame_h, shadow_size)
    Follows <CopyOf> links when Walk aliases Idle or another anim.
    """
    root = ET.fromstring(xml_bytes.decode("utf-8", errors="replace"))
    shadow_el = root.find("ShadowSize")
    shadow_size = 1
    if shadow_el is not None and shadow_el.text:
        try:
            sh_val = int(shadow_el.text.strip())
            shadow_size = 0 if sh_val <= 0 else (2 if sh_val >= 2 else 1)
        except ValueError:
            shadow_size = 1

    anims: Dict[str, ET.Element] = {}
    anims_root = root.find("Anims")
    if anims_root is not None:
        for anim_el in anims_root.findall("Anim"):
            name_el = anim_el.find("Name")
            if name_el is not None and name_el.text:
                anims[name_el.text.strip()] = anim_el

    target_name = preferred_anim if preferred_anim in anims else ("Idle" if "Idle" in anims else "")
    seen = set()
    while target_name and target_name in anims and target_name not in seen:
        seen.add(target_name)
        el = anims[target_name]
        copy_of = el.find("CopyOf")
        if copy_of is not None and copy_of.text and copy_of.text.strip() in anims:
            target_name = copy_of.text.strip()
            continue
        fw_el = el.find("FrameWidth")
        fh_el = el.find("FrameHeight")
        if fw_el is not None and fh_el is not None and fw_el.text and fh_el.text:
            return target_name, int(fw_el.text.strip()), int(fh_el.text.strip()), shadow_size
        break

    return preferred_anim, 0, 0, shadow_size


def _shift_frame_up_1px(
    fw: int, fh: int, px: List[Tuple[int, int, int, int]]
) -> List[Tuple[int, int, int, int]]:
    row0 = (0, 0, 0, 0)
    if fh <= 1:
        return px
    return px[fw:] + [row0] * fw


def encode_pmd_walk_sheet(
    png_path: pathlib.Path,
    xml_path: Optional[pathlib.Path],
    preferred_anim: str = "Walk",
) -> Tuple[bytes, int, int]:
    """
    Convert a PMDCollab Walk-Anim.png / Idle-Anim.png sheet + AnimData.xml into
    a Gen 5 animId=14 BTX0 texture + (mdl_size, shadow_size).
    """
    fw = fh = 0
    shadow_size = 1
    if xml_path is not None and xml_path.is_file():
        _, fw, fh, shadow_size = parse_pmd_anim_data(xml_path.read_bytes(), preferred_anim)

    w, h, pixels = packer.load_rgba(png_path)
    if fh <= 0 or h % fh != 0:
        if h % 8 == 0:
            fh = h // 8
        elif h % 4 == 0:
            fh = h // 4
        else:
            fh = h
    if fw <= 0 or w % fw != 0:
        fw = fh if (fh > 0 and w % fh == 0) else w

    nd = max(1, h // fh)
    nf = max(1, w // fw)

    # Native PMDCollab CCW direction layout starting from South/Down:
    # 8-dir: 0=Down, 1=SE, 2=Right, 3=NE, 4=Up, 5=NW, 6=Left, 7=SW
    # 4-dir: 0=Down, 1=Right, 2=Up, 3=Left
    if nd >= 8:
        dir_rows = (4, 0, 6, 2)  # Up, Down, Left, Right
    elif nd >= 4:
        dir_rows = (2, 0, 3, 1)  # Up, Down, Left, Right
    else:
        dir_rows = (0, 0, 0, 0)

    if nf >= 4:
        f0, f1 = 0, nf // 2
    elif nf >= 2:
        f0, f1 = 0, 1
    else:
        f0, f1 = 0, -1

    frames: List[Tuple[int, int, List[Tuple[int, int, int, int]]]] = []
    for row in dir_rows:
        row_clamped = min(row, nd - 1)
        fr0 = packer._crop_cell(pixels, w, h, f0, row_clamped, fw, fh)
        if f1 >= 0:
            fr1 = packer._crop_cell(pixels, w, h, f1, row_clamped, fw, fh)
        else:
            fr1 = _shift_frame_up_1px(fw, fh, fr0)  # type: ignore[arg-type]
        frames.append((fw, fh, fr0))  # type: ignore[arg-type]
        frames.append((fw, fh, fr1))  # type: ignore[arg-type]

    btx, mdl_size = packer.encode_rgba_frames_to_btx0(frames)
    return btx, mdl_size, shadow_size


def _pick_anim_source(sprite_files: dict) -> Optional[str]:
    if not isinstance(sprite_files, dict):
        return None
    if "Walk" in sprite_files:
        return "Walk"
    if "Idle" in sprite_files:
        return "Idle"
    return None


def _collect_targets(tracker: dict) -> List[Tuple[int, int, int, str, str]]:
    """
    Build ordered list of (dex, form_idx, shiny, repo_subpath, preferred_anim)
    entries up to #649. Base normal + base shiny + alt normal + alt shiny.
    """
    base_entries: List[Tuple[int, int, int, str, str]] = []
    alt_normal: List[Tuple[int, int, int, str, str]] = []
    alt_shiny: List[Tuple[int, int, int, str, str]] = []

    for sp in range(1, 650):
        k = f"{sp:04d}"
        entry = tracker.get(k)
        if not isinstance(entry, dict):
            continue

        anim = _pick_anim_source(entry.get("sprite_files", {}))
        if anim is not None:
            base_entries.append((sp, 0, 0, f"sprite/{k}", anim))

        subgroups = entry.get("subgroups", {})
        if isinstance(subgroups, dict):
            sub0 = subgroups.get("0000", {})
            sh_sub = sub0.get("subgroups", {}).get("0001", {}) if isinstance(sub0, dict) else {}
            sh_anim = _pick_anim_source(sh_sub.get("sprite_files", {}) if isinstance(sh_sub, dict) else {})
            if sh_anim is not None:
                base_entries.append((sp, 0, 1, f"sprite/{k}/0000/0001", sh_anim))

            for sub_id, sub_val in sorted(subgroups.items()):
                if sub_id == "0000" or not isinstance(sub_val, dict):
                    continue
                sub_name = str(sub_val.get("name", "")).strip().lower()
                form_idx = PMD_FORM_MAP.get((sp, sub_name))
                if form_idx is None:
                    continue
                f_anim = _pick_anim_source(sub_val.get("sprite_files", {}))
                if f_anim is not None:
                    alt_normal.append((sp, form_idx, 0, f"sprite/{k}/{sub_id}", f_anim))
                f_sub0 = sub_val.get("subgroups", {}).get("0000", {})
                f_sh = f_sub0.get("subgroups", {}).get("0001", {}) if isinstance(f_sub0, dict) else {}
                f_sh_anim = _pick_anim_source(f_sh.get("sprite_files", {}) if isinstance(f_sh, dict) else {})
                if f_sh_anim is not None:
                    alt_shiny.append((sp, form_idx, 1, f"sprite/{k}/{sub_id}/0000/0001", f_sh_anim))

    combined = base_entries + alt_normal + alt_shiny
    dedup: Dict[Tuple[int, int, int], Tuple[int, int, int, str, str]] = {}
    for item in combined:
        key = (item[0], item[1], item[2])
        if key not in dedup and len(dedup) < MAX_SLOTS:
            dedup[key] = item
    return list(dedup.values())


def build_pack_from_tracker(
    cache_dir: pathlib.Path, out_bwsp: pathlib.Path, ref: str, force: bool
) -> Tuple[int, int, int, int]:
    src_cache = cache_dir / f"pmd-{ref.replace('/', '_')}"
    tracker_path = src_cache / "tracker.json"
    if not ensure_cached_file(f"{RAW_BASE}/{ref}/tracker.json", tracker_path, force=force):
        raise RuntimeError(f"Failed to download PMDCollab tracker.json from ref={ref}")

    tracker = json.loads(tracker_path.read_text(encoding="utf-8"))
    targets = _collect_targets(tracker)
    print(f"fetch_ow_sprites_pmd: resolving {len(targets)} sprite targets (ref={ref})")

    def fetch_and_encode(
        item: Tuple[int, int, int, str, str],
    ) -> Optional[Tuple[int, int, int, bytes, int, int, int, int, int, int]]:
        sp, fm, sh, sub_path, pref_anim = item
        xml_rel = f"{sub_path}/AnimData.xml"
        xml_local = src_cache / xml_rel
        ensure_cached_file(f"{RAW_BASE}/{ref}/{xml_rel}", xml_local, force=force)

        resolved_anim = pref_anim
        if xml_local.is_file():
            try:
                resolved_anim, _, _, _ = parse_pmd_anim_data(xml_local.read_bytes(), pref_anim)
            except Exception:
                resolved_anim = pref_anim

        png_rel = f"{sub_path}/{resolved_anim}-Anim.png"
        png_local = src_cache / png_rel
        ok = ensure_cached_file(f"{RAW_BASE}/{ref}/{png_rel}", png_local, force=force)
        if not ok and resolved_anim != "Idle":
            resolved_anim = "Idle"
            png_rel = f"{sub_path}/Idle-Anim.png"
            png_local = src_cache / png_rel
            ok = ensure_cached_file(f"{RAW_BASE}/{ref}/{png_rel}", png_local, force=force)
        if not ok:
            return None

        btx, mdl_size, shadow_size = encode_pmd_walk_sheet(
            png_local, xml_local if xml_local.is_file() else None, resolved_anim
        )
        return (sp, fm, sh, btx, mdl_size, packer.ANIM_ID_DEFAULT, 0, 0, 0, shadow_size)

    entries: List[Tuple[int, int, int, bytes, int, int, int, int, int, int]] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=16) as pool:
        for res in pool.map(fetch_and_encode, targets):
            if res is not None:
                entries.append(res)

    packer.write_bwsp(entries, out_bwsp)
    count, normal, shiny, forms = packer.inspect_bwsp(out_bwsp)
    if normal < 600 or shiny < 550:
        raise RuntimeError(f"Incomplete PMD pack: normal={normal}, shiny={shiny}")
    return count, normal, shiny, forms


def run_self_test() -> int:
    """Offline self-test verifying AnimData.xml CopyOf resolution & 8-dir PMD slicing."""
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

    xml_copy = b"""<?xml version="1.0"?>
<AnimData>
  <ShadowSize>2</ShadowSize>
  <Anims>
    <Anim><Name>Walk</Name><CopyOf>Idle</CopyOf></Anim>
    <Anim><Name>Idle</Name><Index>7</Index><FrameWidth>24</FrameWidth><FrameHeight>24</FrameHeight></Anim>
  </Anims>
</AnimData>"""
    anim_name, fw, fh, shadow = parse_pmd_anim_data(xml_copy, "Walk")
    assert (anim_name, fw, fh, shadow) == ("Idle", 24, 24, 2), (anim_name, fw, fh, shadow)

    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        xml_p = tmp / "AnimData.xml"
        xml_p.write_text(
            "<AnimData><ShadowSize>1</ShadowSize><Anims><Anim><Name>Walk</Name>"
            "<FrameWidth>24</FrameWidth><FrameHeight>24</FrameHeight></Anim></Anims></AnimData>",
            encoding="utf-8",
        )
        # Build 4-frame x 8-direction (96x192) sheet with unique colors per cardinal row:
        # Row 0 (Down)=Green, Row 2 (Right)=Blue, Row 4 (Up)=Red, Row 6 (Left)=Yellow
        w, h = 96, 192
        rgba = [(0, 0, 0, 0)] * (w * h)
        row_colors = {
            0: (40, 200, 40, 255),
            2: (40, 80, 230, 255),
            4: (230, 40, 40, 255),
            6: (230, 220, 40, 255),
        }
        for dr, col in row_colors.items():
            for fx in (0, 2):
                x0 = fx * 24 + 4
                y0 = dr * 24 + 4
                for yy in range(16):
                    for xx in range(16):
                        rgba[(y0 + yy) * w + (x0 + xx)] = col

        png_p = tmp / "Walk-Anim.png"
        write_rgba_png(png_p, w, h, rgba)
        btx, mdl, sh = encode_pmd_walk_sheet(png_p, xml_p, "Walk")
        assert mdl == 0 and sh == 1
        assert packer.validate_btx0(btx) == (32, 256, 3)

        # Verify BWSP round-trip
        bwsp_p = tmp / "test_pmd.bwsp"
        packer.write_bwsp([(25, 0, 0, btx, mdl, packer.ANIM_ID_DEFAULT, 0, 0, 0, sh)], bwsp_p)
        assert packer.inspect_bwsp(bwsp_p) == (1, 1, 0, 0)

    print("fetch_ow_sprites_pmd.py self-test OK (CopyOf XML, 8-dir PMD Walk slicing, BTX0/BWSP verified)")
    return 0


def main(argv: List[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cache", type=pathlib.Path, default=None)
    ap.add_argument("--output", type=pathlib.Path, default=None)
    ap.add_argument("--ref", default=DEFAULT_REF)
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args(argv)

    if args.self_test:
        return run_self_test()

    cache = args.cache if args.cache is not None else default_cache_dir()
    cache.mkdir(parents=True, exist_ok=True)
    cached_pack = cache / PACK_NAME

    need_build = args.force or not cached_pack.is_file()
    if not need_build:
        try:
            count, normal, shiny, _ = packer.inspect_bwsp(cached_pack)
            if normal < 600 or shiny < 550 or count > MAX_SLOTS:
                need_build = True
        except Exception:
            need_build = True

    if need_build:
        build_pack_from_tracker(cache, cached_pack, args.ref, args.force)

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
