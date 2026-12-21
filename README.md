<h1><img src="docs/banner.png" alt="Pokémon Grayscale / eidos"></h1>

# Pokémon Grayscale (`bw-fold`)

**Pokémon Grayscale** is an Android (`arm64-v8a`) native port and feature-expanded edition of *Pokémon Black* and *Pokémon White*, optimized for Samsung Galaxy Z Fold devices and modern Android phones. Built on top of [Project Holon's **eidos**](https://github.com/Project-Holon/eidos) engine and the [**aletheia**](https://github.com/Project-Holon/aletheia) decompilation, it compiles decompiled Gen 5 C code directly to native ARM64 machine code (`wasm32` → `wasm2c` → `arm64-v8a`) and reads assets at runtime from your own legally obtained Nintendo DS ROM.

[![Android Latest Build](https://img.shields.io/badge/Android%20APK-Download%20Latest-3DDC84?style=for-the-badge&logo=android&logoColor=white)](https://github.com/SteveMcK01/pokemon-grayscale/releases/tag/bw-fold-android-latest)

> **Disclaimer:** Pokémon Grayscale (`eidos`) is an unofficial fan project and is not affiliated with or endorsed by Nintendo, Creatures Inc., or GAME FREAK inc. This repository contains no copyrighted ROMs, game assets, or decompiled Nintendo DS game source—you must supply your own legally obtained copy of *Pokémon Black* or *Pokémon White*.

---

## Table of Contents

- [Credits & Acknowledgments](#credits--acknowledgments)
- [What Is Pokémon Grayscale?](#what-is-pokémon-grayscale)
- [Download & Android Setup](#download--android-setup)
- [Features & Changes Over Upstream `eidos`](#features--changes-over-upstream-eidos)
  - [Gen 1 Kanto Pokédex UI Overhaul & Touch Controls](#gen-1-kanto-pokédex-ui-overhaul--touch-controls)
  - [Overworld Living World & Player Customization](#overworld-living-world--player-customization)
  - [Gameplay Quality-of-Life & Cheats](#gameplay-quality-of-life--cheats)
  - [Gen 5 Battle HUD Enhancements](#gen-5-battle-hud-enhancements)
  - [Companion Gear Suite](#companion-gear-suite)
  - [Save Flexibility, Stability & Diagnostics](#save-flexibility-stability--diagnostics)
- [Gotta Catch 'Em All! & Unova Events Guide](#gotta-catch-em-all--unova-events-guide)
  - [How the Mode Works](#how-the-mode-works)
  - [Unova Events & Mystery Gifts](#unova-events--mystery-gifts)
  - [Post–Elite Four Unova Starters & Opposite Box Dragon](#postelite-four-unova-starters--opposite-box-dragon)
  - [Complete Location-by-Location Encounter Table](#complete-location-by-location-encounter-table)
- [Building & CI](#building--ci)
- [Documentation & Legal](#documentation--legal)

---

## Credits & Acknowledgments

Pokémon Grayscale stands on the shoulders of extraordinary reverse-engineering, preservation, and open-source software work:

- **[Project Holon — `eidos`](https://github.com/Project-Holon/eidos)** by **Oukil Ilias** ([MIT License](LICENSE)) — Created the native engine, Nintendo DS 2D/3D/audio hardware shims, One-Screen widescreen mode (`One screen` + 15 UI recipes), Remaster Battles (real-map 3D battle backdrops), WebAssembly runtime pipeline, mod loader, and Android platform foundation that make running Gen 5 natively without a traditional DS emulator possible.
- **[Project Holon — `aletheia`](https://github.com/Project-Holon/aletheia)** and all decompilation contributors — Provided the Pokémon Black & White C decompilation compiled alongside this repository (paired via `SteveMcK01/aletheia`).
- **[RH-Hideout — `pokeemerald-expansion`](https://github.com/rh-hideout/pokeemerald-expansion)** (`expansion/1.17.2`) — Source for the default 649-species HGSS/DS 4-direction Pokémon overworld sprites (normal, shiny, and Gen 5 alternate forms) bundled into `pokebw_ow_sprites.bwsp` during Android CI.
- **[PMDCollab — `SpriteCollab`](https://github.com/PMDCollab/SpriteCollab)** ([sprites.pmdcollab.org](https://sprites.pmdcollab.org/), [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/)) and all community pixel artists — Source for the optional **Mystery Dungeon (PMD)** animated overworld & follower sprite pack (`pokebw_ow_sprites_pmd.bwsp`, converted to Nitro `BTX0` billboards).
- **[Michiel Sikma — `pokesprite`](https://github.com/msikma/pokesprite)** (MIT License) — Source for the optional **Modern Gen 8 Box (PokéSprite)** crisp scaled overworld & follower sprite pack (`pokebw_ow_sprites_gen8.bwsp`).
- **Core Open-Source Libraries & Toolchains:**
  - **[Dear ImGui](https://github.com/ocornut/imgui)** (`v1.93.0`, Omar Cornut) — Powers the touch-scaled Companion settings menu, PiP HUD, Pokédex Lookup, and Overhead Item Map.
  - **[SDL3](https://github.com/libsdl-org/SDL)** (`libsdl-org`) — Windowing, multi-touch input, audio, and OpenGL ES 3.0 swap hooks.
  - **[WAMR](https://github.com/bytecodealliance/wasm-micro-runtime)** (`v2.2.0`) — WebAssembly Micro Runtime for WASM code mods.
  - **[wasi-sdk](https://github.com/WebAssembly/wasi-sdk)** (`25`), **[Binaryen](https://github.com/WebAssembly/binaryen)** (`123`), and **[WABT / `wasm2c`](https://github.com/WebAssembly/wabt)** (`1.0.37`) — Two-stage `wasm32` → native `arm64-v8a` compilation pipeline.
  - **[Mbed TLS](https://github.com/Mbed-TLS/mbedtls)** (`3.6.7`) — TLS support for relay features.

For full community links and upstream engine discussions, check out the [Project Holon Discord](https://discord.gg/Fpyemx4qp).

---

## What Is Pokémon Grayscale?

Upstream `eidos` brings *Pokémon Black* and *Pokémon White* to native platforms with high-resolution 3D rendering and a widescreen **One Screen** layout. **Pokémon Grayscale (`bw-fold`)** builds on that foundation specifically for Android (`arm64-v8a` phones and foldables), turning it into a complete Gen 5 handheld experience:

- **Tailored for Touch & Foldables:** Custom GLES 3.0 virtual DS controller with simultaneous DS stylus touch, dynamic UI avoidance insets, and a **Gen 1 Kanto Pokédex** hardware aesthetic across controls, overlays, and the collapsible top-left PiP HUD.
- **A Living Overworld:** Walk alongside any of the 649 Pokémon with your lead party follower, spot roaming wild Pokémon in tall grass/caves/water, and skate across Unova on a skateboard with custom player sprites.
- **Full Gen 5 QoL & Companion Suite:** Built-in Trade Evolution fixes, Modern Gen 6+ EXP Share, Badge Level Caps, HM Freedom, Portable PC Box access, Fast-Forward (with 1× audio pitch), Shiny Odds Multiplier, Battle Effectiveness Pills, Poké Ball Quick-Throw Carousel, ROM-driven Pokédex Lookup, Day Care/Egg Predictor, Save Backups, and **Gotta Catch 'Em All!** mode.

---

## Download & Android Setup

1. Download **`pokemon-grayscale.apk`** from the rolling prerelease: **[Pokémon Grayscale Android build (latest)](https://github.com/SteveMcK01/pokemon-grayscale/releases/tag/bw-fold-android-latest)**.
   - Release APKs are persistently signed in CI so updates can be installed in-place over previous versions without losing data (`applicationId` remains `org.projectholon.eidos` for save continuity).
2. Install the APK on Android 8.0+ (`arm64-v8a` device).
3. Launch **Pokémon Grayscale** and select a legally obtained **Pokémon Black** or **Pokémon White** `.nds` ROM (English, French, German, Italian, or Spanish). On first launch, `eidos` verifies the ROM and extracts the required data.
4. *(Optional)* Open the **DEX / MENU** pill → **Controls & Save** → **Choose Save Folder...** to store standard 512 KiB `pokeblack.sav` files in a user-accessible folder (compatible with save editors such as PKForge).

---

## Features & Changes Over Upstream `eidos`

### Gen 1 Kanto Pokédex UI Overhaul & Touch Controls

- **Gen 1 Pokédex Theme (`Gen 1 Pokedex` default + live `Classic Slate` toggle):**
  - Styled after the classic Kanto Pokédex hardware: crimson outer shell, right-side cylindrical hinge chrome, glowing blue camera lens, Red/Yellow/Green status LEDs, and silver-framed dark charcoal-teal LCD display.
  - Switch live at any time via **Overlay UI Theme** in the **Display & Audio** tab (`host/pokebw_settings.{h,c}`, `host/imgui_overlay.cpp`).
- **GLES 3.0 Virtual DS Controller (`host/touch_controls.c`):**
  - Multi-touch D-Pad, `A/B/X/Y`, `L/R`, `SEL`, `STA`, `PAD` (visibility toggle with status LED), `PIP` (hide/show top-left PiP HUD with Day Care Egg alert LED), `FF` (Fast-Forward), and `DEX` / `MENU` pill.
  - In **Gen 1 Pokedex** mode, renders a crimson D-pad dish with recessed thumb dimple, subtle color-coded Poké Ball split-ring face buttons, and a crimson `DEX` menu pill with a glowing cyan lens.
  - Supports **simultaneous stylus touch** alongside held controller buttons and feeds live `touch_insets` to `eidos` so One-Screen Battle and X-Menu UI elements automatically dodge the virtual buttons.
- **Hideable Top-Left 3-Screen PiP HUD (`host/imgui_overlay.cpp`):**
  - Toggled cleanly from the bottom-row `PIP` button (so nothing obstructs top-left gameplay when hidden) and resizable (`60%–180%` scale) with zero-bleed touch capture (`FINGER_ROLE_PIP`), cycling live between:
    1. **Route Tracker:** Active zone wild species, encounter method, spawn %, and `[C]`/`[S]`/`[N]` Pokédex status.
    2. **Live Mini-Map:** Player-centered phosphor radar map showing terrain, exits, uncollected Poké Balls, and hidden Dowsing items.
    3. **Day Care & Egg Tracker:** Egg compatibility %, waiting-egg banner, `SodateyaWork` step check countdown, and live party Egg hatch countdowns.
- **In-Game Options & X-Menu Settings Relocation (`host/imgui_overlay.cpp`, `engine/ui/`):**
  - Open **Pokémon Grayscale Settings** (`Controls`, `Display & Audio`, `Gameplay`, `QoL & Save`) directly from the **GRAYSCALE** pill in the in-game **Options** menu or the **SETTINGS** button in the One-Screen **X-Menu**, leaving the `DEX` pill focused exclusively on the 8-tab **Companion**. Configure Screen Layout, Interface Style, 3D Resolution, Battle Backdrops, Audio Volume, Instant Text, Map Transitions, FPS badge, and PiP HUD size live.

### Overworld Living World & Player Customization

- **Swappable 649-Species Overworld & Following Pokémon Sprite Packs (`sdk/pokebw_ow_sprites.{h,c}`, `tools/pack_ow_sprites.py`, `tools/fetch_ow_sprites*.py`):**
  - Switch live in the **Gameplay** tab (`Pokemon Overworld Sprite Pack`) between 4 built-in packs—affecting both **Following Pokémon** and roaming **Overworld Wild Pokémon** with automatic `BLACT` GPU texture eviction and in-place respawn:
    1. **HGSS / DS Overworld (Default)** (`pokebw_ow_sprites.bwsp` from `pokeemerald-expansion`)
    2. **Mystery Dungeon (PMD)** (`pokebw_ow_sprites_pmd.bwsp` from `PMDCollab/SpriteCollab`, 4-direction PMD walk cycles with automatic HGSS fallback for uncovered species)
    3. **Modern Gen 8 Box (PokéSprite)** (`pokebw_ow_sprites_gen8.bwsp` from `msikma/pokesprite`, dynamically scaled 32×32/64×64 sprites with bounce & facing flip)
    4. **Gen 5 DS Mini Icons (ROM)** — zero-footprint built-in mode synthesized live from the player's own cartridge `a/0/0/7` party icons
  - **Direct On-Device Android Import (`OwSpritePackImporter.java`):** Tap **Import .mod / .zip / .bwsp...** in **Settings → Gameplay** to convert and install **PokeMMO Generation 5 Follower Sprites** (`.mod` / `.zip` with `atlasdata.txt`), **Pokémon Essentials** follower packs (`.zip`, numeric or species-named, including `2×` pixel-doubled sheets), or custom `.bwsp` archives straight from Android storage into `<save_dir>/ow_sprites/` with automatic activation, or refresh manually added packs with **Rescan OW Packs**.
- **Native Following Pokémon (`sdk/pokebw_follower.c`):**
  - Your lead conscious party Pokémon walks behind you using a 64-sample arc-length breadcrumb trail across grid, rail, and 3D-bridge maps, complete with size-scaled native Gen 5 ground shadows that persist seamlessly across zone boundaries (`pokebw_shadow_ensure`).
  - Allows non-blocking 1-tile corridor swaps, hides cleanly during cutscenes, screen wipes, Surfing, and Diving, and supports pressing **A** while facing your partner for a cry and happy hop.
- **Native Overworld Wild Pokémon (`sdk/pokebw_wild.c`):**
  - Spawns roaming wild Pokémon matching the current area's grass, dark grass, cave, sand, and water encounter tables (configurable density `1–6`), with size-scaled native Gen 5 shadows (for land and flying water spawns, persisted across zone transitions), bottom-30% water sprite clipping, 7-second off-screen grace delay, persistent same-zone survival across menus/battles, and synchronized shiny RNG from overworld model to battle. Touch or press **A** to initiate battle.
- **Unified Player Sprite Packs & Skateboard Mode (`sdk/pokebw_player_pack.c`, `tools/pack_player_pack.py`):**
  - Includes two bundled Stage B packs: **`Custom Boy (v2 Classic)`** and **`Custom Boy (Gen 5 Head)`** (the Classic design rescaled to vanilla Gen 5 DS head-to-body chibi proportions), plus support for loading custom user `.bwpp` packs from `<save_dir>/player_sprites/`.
  - Overrides all 20 Nintendo DS Nitro player slots (`a/0/4/9`, `a/0/4/8`, `a/0/7/3`, `a/0/7/2`, `a/0/3/1`, `a/0/2/5`) — Walk/Run cycles, Skateboards (including vertical North–South Up/Down boards with side-on rider stances), Surfing, Fishing, Save/Trainer Card portrait (`80×80`), Battle Back (`256×128`), Battle Front (`80×80`), Skateboard Bag icon (`24×24`), and optional Vanilla Hilbert/Hilda Skateboards.
  - **Skateboard Mode:** Dynamically patches in-game text (`"Bicycle"` / `"Bike"` / `"Cycling"` → `"Skateboard"` / `"Skating"`) across messages and One-Screen menus.

### Gameplay Quality-of-Life & Cheats

- **Trade Evolution Fixes (`sdk/pokebw_trade_evo.c`):**
  - **Pure trade evolutions** (Kadabra, Machoke, Graveler, Haunter, Boldore, Gurdurr) evolve naturally by leveling up at **Lv. 36+**.
  - **Held-item trade evolutions** (Poliwhirl, Slowpoke, Onix, Scyther, Seadra, Porygon, Clamperl, Rhydon, Electabuzz, Magmar, Porygon2, Dusclops, Feebas) evolve on level-up while holding their required item (consuming the item cleanly).
  - **Karrablast / Shelmet** evolve when leveled up with the counterpart in the party **or** at **Lv. 36+**. Everstones are still respected.
- **Modern EXP Share (`sdk/pokebw_exp_share.c`):**
  - Gen 6+ party-wide EXP: 100% defeat EXP to all battle participants (no split) and 50% to non-fainted bench Pokémon, preserving Gen 5 level scaling, trainer/OT/Lucky Egg/Pass Power multipliers, and EV yields.
- **Hard Level Cap (`sdk/pokebw_exp_share.c`):**
  - Enforces Unova badge progression caps: `{14, 20, 23, 27, 31, 35, 39, 43, 54}` (Striaton Gym through Elite Four / N & Ghetsis).
- **HM Freedom & Quick-Use Shortcuts (`sdk/pokebw_hm_free.c`, `sdk/pokebw_hm_shortcut.c`):**
  - **HM Without Teaching:** Use Cut, Fly, Surf, Strength, Waterfall, Dive, and Flash if *any* compatible non-Egg party member can learn the move — no moveslot wasted! Includes an optional **No-Badge HM Requirement** toggle.
  - **One-Tap HM/TM Quick-Use:** Trigger Cut, Fly (opens Unova's native `ov072` Town Map picker), Surf, Strength, Waterfall, Dive, Flash, or Dig directly from the **Gear** tab or the **One-Screen X-Menu**.
- **Portable PC Box Access (`sdk/pokebw_portable_pc.c`):**
  - Open Unova's **Organize Boxes** or **Move Items** (`BoxApp` / `ov170`) anytime during overworld free-roam via the **PC Box** button in the Companion footer or X-Menu.
- **Fast-Forward with 1× Pitch Audio (`demo/eidos_boot.c`, `engine/platform/platform.c`):**
  - Tap the **`FF`** touch pill to toggle `2×`, `3×`, `4×`, or `Max` speed while keeping background music and SFX timed cleanly at 1× speed/pitch.
- **Shiny Odds Multiplier (`sdk/pokebw_shiny.c`):**
  - Choose between `1/8192` (Vanilla), `1/1024`, `1/256`, `1/64`, and `100%` across wild encounters, overworld wilds, static Pokémon, and Day Care eggs while preserving gender, ability slot, and nature.
- **Overworld & Time Cheats (`sdk/pokebw_qol.c`, `sdk/pokebw_repel.c`):**
  - **"Use Another Repel?" Prompt:** Automatically offers your remaining Repel stock right when an active Repel wears off.
  - **No Random Encounters** toggle, **Always-Bite Fishing** toggle, **Season Override** (`Auto` / `Spring` / `Summer` / `Autumn` / `Winter`), and **Clock Override** (lock time of day).
- **Gotta Catch 'Em All! (Gen 5 Only) & Native Unova Events (`sdk/pokebw_catch_em_all.c`, `sdk/pokebw_events.c`):**
  - Strictly scoped to Gen 5 Unova Pokémon (`#494–#649`), merging Black/White version exclusives, offering the missing Unova fossil (`Cover`/`Plume`) via the **Twist Mountain Worker** post-National-Dex (always active when you bring `Carracosta` or `Archeops`, even if `Gotta Catch 'Em All!` is off), unlocking Eastern Unova starters & opposite Dragonspiral cover dragon after the Elite Four, and restoring authentic in-game/Deliveryman events for **Victini**, **Zorua**, **Zoroark**, **Tornadus/Thundurus → Landorus**, **Keldeo**, **Meloetta**, and **Genesect**.

### Gen 5 Battle HUD Enhancements

- **Type-Effectiveness Pills (`engine/ui/recipe_battle.c`):**
  - Displays live `4x`, `2x`, `1/2`, `1/4`, and `0x` effectiveness badges on move cards using the Gen 5 type chart (Steel resists Ghost & Dark).
  - Accounts for **Illusion** (hides masked foe hints until broken), **Mold Breaker / Turboblaze / Teravolt / Scrappy**, and defensive abilities (**Levitate**, **Flash Fire**, **Water Absorb**, **Dry Skin**, **Storm Drain**, **Volt Absorb**, **Motor Drive**, **Lightningrod**, **Sap Sipper**, **Wonder Guard**, **Thick Fat**, and **Heatproof**).
- **Poké Ball Quick-Throw Carousel (`sdk/pokebw_ball_carousel.c`, `engine/ui/recipe_battle.c`):**
  - Adds a `< [Poké Ball + Qty] >` quick-throw bar directly onto the One-Screen wild battle command menu, remembering your last-used ball and hiding itself cleanly during trainer/link/double/uncatchable encounters.

### 8-Tab Pokédex Companion Suite

Tap the **`DEX`** bottom pill to open the Pokédex Companion (`host/imgui_overlay.cpp`, `sdk/pokebw_gear.c`), organized into **8 dedicated top-level tabs** (with multi-column / split-pane layouts on tablets and foldables):

- **Party:** Live HP, status badges, moves, types, categories, and PP for all 6 party slots.
- **HM/TM:** One-tap Quick Field Moves (`Cut`, `Fly`, `Surf`, `Strength`, `Waterfall`, `Dive`, `Flash`, `Dig`) sorted usable-first.
- **Radar:** Full Unova Route Radar across all 7 habitats (`Tall Grass`, `Dark Grass`, `Phenomena / Dust Cloud`, `Surfing`, `Rippling Water`, `Fishing`, `Rippling Fishing`) with exact % odds, level ranges, and Pokédex `[Caught]` / `[Seen]` / `[New]` status.
- **Map (`sdk/pokebw_area_map.c`):** Live top-down 64×64 terrain map paired side-by-side with sorted uncollected Poké Balls, hidden Dowsing Machine items, and area warps/exits.
- **Dex (`sdk/pokebw_dex_lookup.c`):** Split-pane `#001–#649` / A–Z Pokédex Lookup straight from ROM data for base stats, types, abilities, clickable evolution chains (including Phase 1.1 Trade Evolution Fix notes), complete Level-Up / TM / HM / Egg / Move Tutor learnsets, and seasonal Unova encounter locations (plus **Auto PC → Pokédex Sync** registering transferred Box Pokémon in `ZukanSave`).
- **Day Care (`sdk/pokebw_daycare_preview.c`):** Route 3 Day Care parents, IVs, offspring species, inherited moves, **Everstone** / **Power Item** / 3-IV rules, **Masuda + Shiny Multiplier** odds, and live Party Egg hatch step countdowns (**Flame Body / Magma Armor** & **Hatching Pass Power**).
- **Sort (`sdk/pokebw_sorter.c`):** Side-by-side PC Box (`Dex #`, `Name`, `Level`, `Type`, `Shiny First`) and Bag Pocket (`Game Order`, `Name`, `Quantity`, `Item ID`) auto-sorter.
- **Backups:** 3 atomic `.sav` backup/restore slots in `<effective_save_dir>/backups/` and loaded sprite archive summary.

### Save Flexibility, Stability & Diagnostics

- **Custom External Save Folder & Atomic Backups (`host/pick_mobile.c`, `host/pokebw_settings.c`):** Point saves to any Android Storage folder and manage 3 atomic `.sav` backup/restore slots in `<effective_save_dir>/backups/`.
- **GLES 3.0 `glDepthRange` Fix (`tools/wasm_gl_imports.py`):** Routes `glDepthRange` → `glDepthRangef` under OpenGL ES 3.0 to prevent crashes when rendering tall-grass real-map battle backdrops.
- **FS / VFS Thread Safety (`sdk/fs.c`, `sdk/vfs_narc.c`, `sdk/narc.c`, `host/wasi.c`):** Mutex-protected asset reads across the background `eidos-job` thread and game thread during battle transitions.
- **Native Crash Handler & Log Exporter (`host/crash_handler.{h,c}`):** Captures ARM64 signals (`SIGSEGV`/`SIGBUS`/`SIGABRT`/`SIGILL`/`SIGFPE`), `wasm2c` traps (`host_trap`), and uncaught Java exceptions into `pokebw_crash.log`, with one-tap **Export Debug & Crash Log** (`pokebw_diag.log`).

---

## Gotta Catch 'Em All! & Unova Events Guide

> Enable **Gotta Catch 'Em All!** and trigger **Unova Events & Mystery Gifts** inside the **Gameplay** tab. Wild encounter additions apply dynamically whenever a map's encounter table loads—your **Gear → Route Radar**, **PiP Route Tracker**, and **Built-in Pokédex Lookup** also reflect them live!

### How the Mode Works

Implemented in [`sdk/pokebw_catch_em_all.c`](sdk/pokebw_catch_em_all.c) and [`sdk/pokebw_events.c`](sdk/pokebw_events.c), this mode is **strictly Gen 5 (`#494–#649`) only** so players transferring Gens 1–4 Pokémon from earlier games keep Unova authentic:

1. **Merges Pokémon Black & White version exclusives** (Cottonee ↔ Petilil, Gothita/Gothorita ↔ Solosis/Duosion, Vullaby/Mandibuzz ↔ Rufflet/Braviary, Sawk ↔ Throh) across natural Unova areas *(Elemental Monkeys stay in vanilla rustling grass)*.
2. **Post–Elite Four Eastern Unova Starters, Opposite Box Dragon & Counterpart Fossil:** Once you defeat the Elite Four + N & Ghetsis (unlocking the National Dex), **Snivy**, **Tepig**, and **Oshawott** unlock across Eastern Unova biomes, the opposite cover dragon (**Reshiram** in White / **Zekrom** in Black) awakens at **Dragonspiral Tower**, and talking to the **Twist Mountain Fossil Worker** with **Carracosta** or **Archeops** in your party grants the counterpart fossil (**Plume Fossil** / **Cover Fossil**).
3. **Authentic Native Events & Deliveryman Wonder Cards:** Rather than placing legendaries in random grass, **Victini**, **Zorua**, **Zoroark**, **Tornadus/Thundurus → Landorus**, **Keldeo**, **Meloetta**, and **Genesect** use their real Gen 5 in-game scripts and Pokémon Center Deliveryman Wonder Cards.
4. **Preserves native level curves:** Only already-populated encounter slots are replaced (`species != 0 && minLevel != 0`), leaving empty encounter tables untouched.

<details>
<summary><strong>Gen 5 Habitat Slot Rates (Reference)</strong></summary>

- **Ground (`Tall Grass` / `Dark Grass` / `Phenomena` / `Dust Cloud`):** Slots `0–1 = 20%` each, `2–5 = 10%` each, `6–7 = 5%` each, `8–9 = 4%` each, `10–11 = 1%` each.
- **Water (`Surfing` / `Rippling Water`):** Slot `0 = 60%`, `1 = 30%`, `2 = 5%`, `3 = 4%`, `4 = 1%`.

</details>

> **Tip:** Enable **Trade Evolution Fixes** alongside **Gotta Catch 'Em All!** so Gen 5 trade evolutions (Boldore → Gigalith, Gurdurr → Conkeldurr, Karrablast → Escavalier, Shelmet → Accelgor) can all be completed offline.

---

### Unova Events & Mystery Gifts

Manage Wonder Cards and roaming triggers in **Settings → Gameplay → Unova Events & Mystery Gifts** (modeled after authentic Nintendo DS distributions):

| Pokémon | Unlock Requirement | How to Trigger & Catch / Claim |
| --- | --- | --- |
| **Victini (`#494`)** | Anytime | Click **Send Liberty Pass (Victini)** → pick up the **Liberty Pass** from the **Deliveryman in Blue** at any Pokémon Center → board the ship at **Castelia City Liberty Pier** → defeat Team Plasma on **Liberty Garden** → catch **Lv. 15 Victini** inside the Lighthouse basement. |
| **Zorua (`#570`)** | Gotta Catch 'Em All! ON | Automatically unlocked in-game: visit the **Game Freak / Studio building in Castelia City** and talk to the boy to trigger the real cutscene and receive **Lv. 10 Zorua** in a Poké Ball of your choice. |
| **Zoroark (`#571`)** | Gotta Catch 'Em All! ON | Automatically unlocked in-game: walk toward the camper van in **Lostlorn Forest** to trigger the real illusion cutscene and battle/catch static **Lv. 25 Zoroark**. |
| **Tornadus (`#641`) / Thundurus (`#642`) → Landorus (`#645`)** | Post–Elite Four | Click **Unleash Tornadus** *(White)* or **Unleash Thundurus** *(Black)* to spawn the opposite version's **Lv. 40 storm roamer** across Unova via native route weather. Having both lets you trigger **Lv. 70 Landorus** at **Abundant Shrine**. |
| **Keldeo (`#647`)** | Post–Elite Four | Click **Send Keldeo Wonder Card (Lv. 15)** → talk to the Pokémon Center Deliveryman for the quest clue → bring **Cobalion**, **Terrakion**, and **Virizion** to **Moor of Icirrus** to battle & catch static **Lv. 15 Keldeo** (remains until caught, stamps official `SMR2012` Deliveryman metadata while keeping your Poké Ball, and auto-triggers **Secret Sword**). |
| **Meloetta (`#648`)** | Post–Elite Four | Click **Send Meloetta Wonder Card (Lv. 50)** → talk to the Deliveryman for the quest clue → visit **Café Sonata (Castelia City)** to battle & catch static **Lv. 50 Meloetta** (remains until caught, stamps official `SPR2013` Deliveryman metadata while keeping your Poké Ball, and auto-triggers **Relic Song**). |
| **Genesect (`#649`)** | Post–Elite Four | Click **Send Genesect Wonder Card (Lv. 15)** → talk to the Deliveryman for the quest clue → visit **P2 Laboratory** to battle **Plasma Scientist Dudley** *(with Lv. 50 Genesect added to his team)*, then pick up his dropped Poké Ball (**Lv. 15 Plasma Genesect**) and all 4 **Drives**. |

---

### Post–Elite Four Unova Starters & Opposite Box Dragon

*(Unlocked automatically after beating the Elite Four + N & Ghetsis with **Gotta Catch 'Em All! Mode** enabled.)*

| Pokémon | Version | Unova Location(s) | Habitat | Chance |
| --- | --- | --- | --- | --- |
| **Snivy** | Black & White | **Route 12**; **Abundant Shrine** | Tall Grass · Dark Grass | `5%` (Grass) · `5%` (Dark Grass) |
| **Tepig** | Black & White | **Route 15**; **Challenger's Cave** | Tall Grass / Cave Floor · Dark Grass / Dust Cloud | `5%` (Grass/Floor) · `5%` (Dark Grass/Dust Cloud) |
| **Oshawott** | Black & White | **Route 13**; **Undella Bay** | Tall Grass / Dark Grass · Surfing / Rippling Water | `5%` (Grass/Dark) · `5%` (Surf/Rippling) |
| **Reshiram** | Pokémon White | **Dragonspiral Tower (7F Summit)** | Static Overworld Encounter | `Lv. 50` *(Remains until caught; stamps `SPR2012` legality while keeping your Poké Ball)* |
| **Zekrom** | Pokémon Black | **Dragonspiral Tower (7F Summit)** | Static Overworld Encounter | `Lv. 50` *(Remains until caught; stamps `SPR2012` legality while keeping your Poké Ball)* |
| **Tirtouga / Archen** | Black & White | **Twist Mountain** *(Basement Worker)* | NPC Gift *(Cover / Plume Fossil)* | Talk post-National Dex with **Archeops** or **Carracosta** in party |

---

### Complete Location-by-Location Encounter Table

Every wild area modified by [`sdk/pokebw_catch_em_all.c`](sdk/pokebw_catch_em_all.c) is listed below in Unova progression order:

| Unova Location | Pokémon | Habitat | Chance | Unlock / Notes |
| --- | --- | --- | --- | --- |
| **Pinwheel Forest** *(Outside & Inside)* | **Cottonee** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Pinwheel Forest** *(Outside & Inside)* | **Petilil** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Pinwheel Forest** *(Outside & Inside)* | **Sawk** | Tall Grass | `5%` | Anytime (Black Common) |
| **Pinwheel Forest** *(Outside & Inside)* | **Throh** | Tall Grass | `5%` | Anytime (White Common) |
| **Route 5 & Route 16** | **Gothita** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Route 5 & Route 16** | **Solosis** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Lostlorn Forest** | **Gothita** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Lostlorn Forest** | **Solosis** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Lostlorn Forest** | **Cottonee** | Tall Grass | `5%` | Anytime (Black Exclusive) |
| **Lostlorn Forest** | **Petilil** | Tall Grass | `5%` | Anytime (White Exclusive) |
| **Route 9** | **Gothorita** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Route 9** | **Duosion** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Route 10** | **Vullaby** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Route 10** | **Rufflet** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Route 10** | **Sawk** | Tall Grass | `5%` | Anytime (Black Common) |
| **Route 10** | **Throh** | Tall Grass | `5%` | Anytime (White Common) |
| **Route 11** | **Vullaby** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Route 11** | **Rufflet** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Village Bridge** | **Mandibuzz** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Village Bridge** | **Braviary** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Route 18** | **Sawk** | Tall Grass | `10%` | Anytime (Black Common) |
| **Route 18** | **Throh** | Tall Grass | `10%` | Anytime (White Common) |
| **Route 12** | **Snivy** | Tall Grass | `5%` | Post–Elite Four |
| **Route 12** | **Snivy** | Dark Grass | `5%` | Post–Elite Four |
| **Abundant Shrine** | **Cottonee** | Tall Grass | `10%` | Anytime (Black Exclusive) |
| **Abundant Shrine** | **Petilil** | Tall Grass | `10%` | Anytime (White Exclusive) |
| **Abundant Shrine** | **Snivy** | Tall Grass | `5%` | Post–Elite Four |
| **Abundant Shrine** | **Snivy** | Dark Grass | `5%` | Post–Elite Four |
| **Route 15** | **Sawk** | Tall Grass | `10%` | Anytime (Black Common) |
| **Route 15** | **Throh** | Tall Grass | `10%` | Anytime (White Common) |
| **Route 15** | **Tepig** | Tall Grass | `5%` | Post–Elite Four |
| **Route 15** | **Tepig** | Dark Grass | `5%` | Post–Elite Four |
| **Challenger's Cave** | **Tepig** | Cave Floor | `5%` | Post–Elite Four |
| **Challenger's Cave** | **Tepig** | Dust Cloud | `5%` | Post–Elite Four |
| **Route 13** | **Oshawott** | Tall Grass | `5%` | Post–Elite Four |
| **Route 13** | **Oshawott** | Dark Grass | `5%` | Post–Elite Four |
| **Undella Bay** | **Oshawott** | Surfing | `5%` | Post–Elite Four |
| **Undella Bay** | **Oshawott** | Rippling Water | `5%` | Post–Elite Four |
| **Dragonspiral Tower** *(7F Summit)* | **Reshiram / Zekrom** | Static Overworld Encounter | `100%` *(Lv. 50)* | Post–Elite Four *(Reshiram in White / Zekrom in Black; remains until caught)* |

---

## Building & CI

Pokémon Grayscale targets **Android `arm64-v8a` only** and is built cleanly via GitHub Actions ([`.github/workflows/build_android.yml`](.github/workflows/build_android.yml)):

1. **Dependencies:** Fetches SDL3, WAMR, Mbed TLS, Dear ImGui `v1.93.0`, `wasi-sdk 25`, `binaryen 123`, and `wabt 1.0.37` via `tools/fetch_*.py`.
2. **Stage 1 (`wasm32`):** Compiles `eidos` + Pokémon Grayscale `sdk/pokebw_*.c` hooks against `SteveMcK01/aletheia` into `eidos_boot.wasm`.
3. **Sprite Asset Packing:** Sparse-checkouts `rh-hideout/pokeemerald-expansion` (`expansion/1.17.2`) and packs all 649 species + forms into `android/app/src/main/assets/pokebw_ow_sprites.bwsp`, alongside bundled player packs (`pokebw_player_sprites_v2.bwpp`, `pokebw_player_sprites.bwpp`).
4. **Stage 2 (`arm64-v8a` APK):** Converts `eidos_boot.wasm` via `wasm2c`, compiles with Android NDK + Gradle (`android/build.py`), signs the APK, and updates the [`bw-fold-android-latest`](https://github.com/SteveMcK01/pokemon-grayscale/releases/tag/bw-fold-android-latest) prerelease.

To inspect or build locally against a sibling `../aletheia` checkout:

```bash
(
  python3 android/build.py --module build-wasm/eidos_boot.wasm --build-dir build-android --jobs 4
)
```

---

## Documentation & Legal

- Roadmap & architecture details: [`BW_PORT_PLAN.md`](BW_PORT_PLAN.md)
- Upstream `eidos` architecture, 2D/3D engines, modding, and protocol docs: [`docs/`](docs/) (`docs/architecture.md`, `docs/unified-view.md`, `docs/files.md`, `docs/audio.md`, `docs/building.md`)

Engine code is licensed under the **MIT License** ([`LICENSE`](LICENSE)). See [`LEGAL.md`](LEGAL.md) for ROM & trademark notices.
