# Custom Player Sprite Sheet Template (`1024 × 704` PNG)

Draw your own playable character at native 1:1 Nintendo DS resolution and import it directly inside **Pokémon Grayscale** on Android (`MENU → Gameplay → Player Appearance & Vehicle → Import .png / .bwpp / .zip...`) or pack it on desktop with `tools/player_template.py`.

## Files
- **`pokebw_player_template_blank.png`** — Blank master template with 100% pure transparent drawable cell interiors (`alpha = 0`).
- **`pokebw_player_template_custom_v2.png`** — Complete reference & ready-to-test upload sheet filled with **Custom Boy (v2 Classic)**.

## Drawing Rules
1. Keep every sprite cell background **transparent** (`alpha = 0`).
2. Draw strictly **inside** the colored 1px borders — do not paint on or outside them.
3. Palette limits per section (Nintendo DS BGR555, index `0` = transparent):
   - Overworld sheets (`WALK`/`RUN`, `BIKE`, `SKATEBOARD`, `SURF`, `HM FLY`, `ACTIONS`, `FISHING`), `BAG ICON`, `BATTLE BACK`, `BATTLE FRONT`, and `VS CUT-IN`: up to **15 opaque colors** each.
   - `XTRANSCEIVER` bust portrait (`128×192`): **8bpp**, up to **63 opaque colors**.
4. **Optional cells & automatic fallbacks:** Leaving cells blank is safe!
   - `RUN` → copies `WALK`
   - `BICYCLE` → copies `SKATEBOARD` or `WALK`
   - `SKATEBOARD` → copies `WALK`
   - `SURF` / `HM FLY` / `FISHING` → falls back to `WALK` Stand poses (`SURF / DIVE` draws the seated rider sitting atop the game's built-in 3D classic Surf Blob `FLDEFF_NAMIPOKE`)
   - `ITEM GET` (`ACT 4`) / `SAVE/RPT` (`ACT 5`) / `ACTION 6` / `ACTION 7` / `HM/SCENT` (`ACT 9`) → falls back to `ITEM GET` or `WALK` Down
   - `WALK TURNS`, `BIKE TURNS`, `SKATE TURNS` → copy Stand/Idle poses
5. **Screens automatically built for you:**
   - From `WALK`: Main Menu `CONTINUE` card, DS Start Menu & GTS, Name Entry, One-Screen UI & Tracker.
   - From `BATTLE FRONT` (`80×80`): Trainer Card, Hall of Fame, Wi-Fi Club, Prof. Juniper New Game Intro.

## Upload on Android (Recommended)
1. Tap **Export Templates** inside **MENU → Gameplay → Player Appearance & Vehicle** to copy both `pokebw_player_template_blank.png` and `pokebw_player_template_custom_v2.png` directly into `<save_dir>/player_sprites/`.
2. Save your finished `1024×704` PNG (or pick `pokebw_player_template_custom_v2.png` to test!).
3. Open **Pokémon Grayscale → MENU → Gameplay → Player Appearance & Vehicle**.
4. Tap **`Import .png / .bwpp / .zip...`** and pick your PNG (or `.bwpp` / `.zip`).
5. The app slices, quantizes, compresses (DS LZ10), saves `<save_dir>/player_sprites/<name>.bwpp`, selects it, and reloads your character live on the overworld!

## Desktop CLI
```bash
python3 tools/player_template.py generate-blank -o templates/pokebw_player_template_blank.png
python3 tools/player_template.py fill --input ./player_pack_src_v2 -o templates/pokebw_player_template_custom_v2.png
python3 tools/player_template.py pack --input my_player.png --output my_player.bwpp
python3 tools/pack_player_pack.py pack --template my_player.png --output my_player.bwpp
python3 tools/player_template.py inspect my_player.bwpp
```
