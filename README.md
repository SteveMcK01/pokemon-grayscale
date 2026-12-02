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
- [Gotta Catch 'Em All! Encounter Guide](#gotta-catch-em-all-encounter-guide)
  - [How the Mode Works](#how-the-mode-works)
  - [Quick Reference: Starters, Mythicals & Legendaries](#quick-reference-starters-mythicals--legendaries)
  - [Complete Location-by-Location Encounter Table](#complete-location-by-location-encounter-table)
- [Building & CI](#building--ci)
- [Documentation & Legal](#documentation--legal)

---

## Credits & Acknowledgments

Pokémon Grayscale stands on the shoulders of extraordinary reverse-engineering, preservation, and open-source software work:

- **[Project Holon — `eidos`](https://github.com/Project-Holon/eidos)** by **Oukil Ilias** ([MIT License](LICENSE)) — Created the native engine, Nintendo DS 2D/3D/audio hardware shims, One-Screen widescreen mode (`One screen` + 15 UI recipes), Remaster Battles (real-map 3D battle backdrops), WebAssembly runtime pipeline, mod loader, and Android platform foundation that make running Gen 5 natively without a traditional DS emulator possible.
- **[Project Holon — `aletheia`](https://github.com/Project-Holon/aletheia)** and all decompilation contributors — Provided the Pokémon Black & White C decompilation compiled alongside this repository (paired via `SteveMcK01/aletheia`).
- **[RH-Hideout — `pokeemerald-expansion`](https://github.com/rh-hideout/pokeemerald-expansion)** (`expansion/1.17.2`) — Source for the 649-species 4-direction Pokémon overworld sprites (normal, shiny, and Gen 5 alternate forms) bundled into `pokebw_ow_sprites.bwsp` during Android CI.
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
  - Multi-touch D-Pad, `A/B/X/Y`, `L/R`, `SEL`, `STA`, `PAD` (visibility toggle with status LED), `FF` (Fast-Forward), and `DEX` / `MENU` pill.
  - In **Gen 1 Pokedex** mode, renders a crimson D-pad dish with recessed thumb dimple, subtle color-coded Poké Ball split-ring face buttons, and a crimson `DEX` menu pill with a glowing cyan lens.
  - Supports **simultaneous stylus touch** alongside held controller buttons and feeds live `touch_insets` to `eidos` so One-Screen Battle and X-Menu UI elements automatically dodge the virtual buttons.
- **Hideable Top-Left 3-Screen PiP HUD (`host/imgui_overlay.cpp`):**
  - Collapsible into a compact `DEX:` pill (turns gold on Day Care egg alerts) or expanded (`60%–180%` scale) with zero-bleed touch capture (`FINGER_ROLE_PIP`), cycling live between:
    1. **Route Tracker:** Active zone wild species, encounter method, spawn %, and `[C]`/`[S]`/`[N]` Pokédex status.
    2. **Live Mini-Map:** Player-centered phosphor radar map showing terrain, exits, uncollected Poké Balls, and hidden Dowsing items.
    3. **Day Care & Egg Tracker:** Egg compatibility %, waiting-egg banner, `SodateyaWork` step check countdown, and live party Egg hatch countdowns.
- **Unified `eidos` Settings Bridge (`Display & Audio`):**
  - Configure Screen Layout (`Stacked` / `Side-by-Side` / `One Screen`), Interface Style (`Kosmos` / `Plasma` / `Harmonia`), 3D Resolution (`Auto`–`6x`), Battle Backdrops (`Real Map` / `Original`), Audio Volume, Instant Text, Map Transitions, FPS badge, and PiP HUD size live in the overlay.

### Overworld Living World & Player Customization

- **649-Species Overworld Sprite Archive (`sdk/pokebw_ow_sprites.c`, `tools/pack_ow_sprites.py`, `tools/fetch_ow_sprites.py`):**
  - Packs 649 normal + 649 shiny + 164 Gen 5 alternate form sprites (`pokebw_ow_sprites.bwsp`) into `android/app/src/main/assets/`, with automatic fallback synthesis from ROM icons (`a/0/0/7`) for any uncovered forms.
- **Native Following Pokémon (`sdk/pokebw_follower.c`):**
  - Your lead conscious party Pokémon walks behind you using a 64-sample arc-length breadcrumb trail across grid, rail, and 3D-bridge maps.
  - Allows non-blocking 1-tile corridor swaps, hides cleanly during cutscenes, screen wipes, Surfing, and Diving, and supports pressing **A** while facing your partner for a cry and happy hop.
- **Native Overworld Wild Pokémon (`sdk/pokebw_wild.c`):**
  - Spawns roaming wild Pokémon matching the current area's grass, dark grass, cave, sand, and water encounter tables (configurable density `1–6`), with bottom-30% water sprite clipping, Flying-type water hover exemption, 7-second off-screen grace delay, persistent same-zone survival across menus/battles, and synchronized shiny RNG from overworld model to battle. Touch or press **A** to initiate battle.
- **Unified Player Sprite Packs & Skateboard Mode (`sdk/pokebw_player_pack.c`, `tools/pack_player_pack.py`):**
  - Includes two bundled Stage B packs: **`Custom Boy (v2 Classic)`** and **`Custom Boy (v3 Slim)`**, plus support for loading custom user `.bwpp` packs from `<save_dir>/player_sprites/`.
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

### Gen 5 Battle HUD Enhancements

- **Type-Effectiveness Pills (`engine/ui/recipe_battle.c`):**
  - Displays live `4x`, `2x`, `1/2`, `1/4`, and `0x` effectiveness badges on move cards using the Gen 5 type chart (Steel resists Ghost & Dark).
  - Accounts for **Illusion** (hides masked foe hints until broken), **Mold Breaker / Turboblaze / Teravolt / Scrappy**, and defensive abilities (**Levitate**, **Flash Fire**, **Water Absorb**, **Dry Skin**, **Storm Drain**, **Volt Absorb**, **Motor Drive**, **Lightningrod**, **Sap Sipper**, **Wonder Guard**, **Thick Fat**, and **Heatproof**).
- **Poké Ball Quick-Throw Carousel (`sdk/pokebw_ball_carousel.c`, `engine/ui/recipe_battle.c`):**
  - Adds a `< [Poké Ball + Qty] >` quick-throw bar directly onto the One-Screen wild battle command menu, remembering your last-used ball and hiding itself cleanly during trainer/link/double/uncatchable encounters.

### Companion Gear Suite

Inside the **Gear** tab of the Pokédex Companion menu (`host/imgui_overlay.cpp`, `sdk/pokebw_gear.c`):

- **Party Move-Pill Cards:** Live HP, status badges, moves, types, categories, and PP for all 6 party slots.
- **Unova Route Radar:** Full breakdown of all 7 habitats on your current map (`Tall Grass`, `Dark Grass`, `Phenomena / Dust Cloud`, `Surfing`, `Rippling Water`, `Fishing`, `Rippling Fishing`) with exact % odds, level ranges, and Pokédex `[Caught]` / `[Seen]` / `[New]` status.
- **PC Box & Bag Auto-Sorter (`sdk/pokebw_sorter.c`):** Safely sort individual or all PC Boxes (`Dex #`, `Name`, `Level`, `Type`, `Shiny First`) and Bag pockets (`Game Order`, `Name`, `Quantity`, `Item ID`).
- **Egg Step Counter & Route 3 Day Care Preview (`sdk/pokebw_daycare_preview.c`):** Live egg step countdowns (accounting for **Flame Body / Magma Armor** and **Hatching Pass Power**), parent levels/IVs, offspring species, inherited Egg/TM/Volt Tackle moves, **Everstone** / **Power Item** / 3-IV rules, and **Masuda + Shiny Multiplier** odds.
- **Built-in `#001–#649` Pokédex Lookup (`sdk/pokebw_dex_lookup.c`):** Search A–Z or `#001–#649` directly from ROM data for base stats, types, abilities, clickable evolution chains (including Phase 1.1 Trade Evolution Fix notes), complete Level-Up / TM / HM / Egg / Move Tutor learnsets, and seasonal Unova encounter locations (reflecting **Gotta Catch 'Em All!** when enabled).
- **Overhead Area Item Map (`sdk/pokebw_area_map.c`):** Live top-down 64×64 terrain map pinpointing uncollected Poké Balls, hidden Dowsing Machine items, and area warps/exits.

### Save Flexibility, Stability & Diagnostics

- **Custom External Save Folder & Atomic Backups (`host/pick_mobile.c`, `host/pokebw_settings.c`):** Point saves to any Android Storage folder and manage 3 atomic `.sav` backup/restore slots in `<effective_save_dir>/backups/`.
- **GLES 3.0 `glDepthRange` Fix (`tools/wasm_gl_imports.py`):** Routes `glDepthRange` → `glDepthRangef` under OpenGL ES 3.0 to prevent crashes when rendering tall-grass real-map battle backdrops.
- **FS / VFS Thread Safety (`sdk/fs.c`, `sdk/vfs_narc.c`, `sdk/narc.c`, `host/wasi.c`):** Mutex-protected asset reads across the background `eidos-job` thread and game thread during battle transitions.
- **Native Crash Handler & Log Exporter (`host/crash_handler.{h,c}`):** Captures ARM64 signals (`SIGSEGV`/`SIGBUS`/`SIGABRT`/`SIGILL`/`SIGFPE`), `wasm2c` traps (`host_trap`), and uncaught Java exceptions into `pokebw_crash.log`, with one-tap **Export Debug & Crash Log** (`pokebw_diag.log`).

---

## Gotta Catch 'Em All! Encounter Guide

> Enable **Gotta Catch 'Em All!** in the **Gameplay** tab (`POKEBW_SET_CATCH_EM_ALL`). Changes take effect dynamically whenever a map's encounter table loads—your **Gear → Route Radar**, **PiP Route Tracker**, and **Built-in Pokédex Lookup** will also display these updated spawns live!

### How the Mode Works

Implemented in [`sdk/pokebw_catch_em_all.c`](sdk/pokebw_catch_em_all.c), this mode wraps `ov010_FIELD_ENCOUNT_ST_LoadEncountData` to:

1. **Merge Pokémon Black & White version exclusives** (e.g., Cottonee & Petilil, Gothita & Solosis, Vullaby & Rufflet, Sawk & Throh) across Unova so both versions' Pokémon appear in the same save.
2. **Add Classic Gens 1–4 National Dex favorites** (all Kanto, Johto, Hoenn, and Sinnoh starters, fossils, pseudo-legendaries like Larvitar/Bagon/Beldum/Dratini/Gible, Eevee, Riolu/Lucario, Spiritomb, Rotom, Feebas, Lapras, etc.).
3. **Unlock built-in Event, Mythical & Opposite-Version Legendaries** (Victini, Zorua, Zoroark, Keldeo, Meloetta, Genesect, Reshiram, Zekrom, Tornadus, and Thundurus) in thematic Unova spots without Mystery Gift or trading.
4. **Preserve area balance & level curves:** Only already-populated encounter slots are replaced (`species != 0 && minLevel != 0`), keeping native area level ranges intact and leaving empty encounter tables untouched.

<details>
<summary><strong>Gen 5 Habitat Slot Rates (Reference)</strong></summary>

- **Ground (`Tall Grass` / `Dark Grass` / `Phenomena` / `Dust Cloud`):** Slots `0–1 = 20%` each, `2–5 = 10%` each, `6–7 = 5%` each, `8–9 = 4%` each, `10–11 = 1%` each.
- **Water (`Surfing` / `Rippling Water`):** Slot `0 = 60%`, `1 = 30%`, `2 = 5%`, `3 = 4%`, `4 = 1%`.
- **Fishing (`Fishing` / `Rippling Fishing`):** Slots `0–1 = 40%` each, `2 = 15%`, `3 = 4%`, `4 = 1%`.

</details>

> **Tip:** Enable **Trade Evolution Fixes** alongside **Gotta Catch 'Em All!** so trade-exclusive species you catch here—such as Kadabra/Alakazam, Haunter/Gengar, Graveler/Golem, Scyther/Scizor, Electabuzz/Electivire, Magmar/Magmortar, Horsea/Seadra/Kingdra, and Duskull/Dusclops/Dusknoir—can all be evolved completely offline.

---

### Quick Reference: Starters, Mythicals & Legendaries

#### Starters (All 5 Regions)

| Region | Pokémon | Unova Location | Habitat | Chance |
| --- | --- | --- | --- | --- |
| **Kanto** | **Bulbasaur** | Route 1 | Phenomena (Rustling Grass) | `10%` |
| **Kanto** | **Charmander** | Route 1 | Phenomena (Rustling Grass) | `10%` |
| **Kanto** | **Squirtle** | Route 1 | Phenomena (Rustling Grass) | `5%` |
| **Johto** | **Chikorita** | Route 3 | Phenomena (Rustling Grass) | `10%` |
| **Johto** | **Cyndaquil** | Route 3 | Phenomena (Rustling Grass) | `10%` |
| **Johto** | **Totodile** | Route 3 | Phenomena (Rustling Grass) | `5%` |
| **Hoenn** | **Treecko** | Pinwheel Forest *(Outside & Inside)* | Phenomena (Rustling Grass) | `10%` |
| **Hoenn** | **Torchic** | Pinwheel Forest *(Outside & Inside)* | Phenomena (Rustling Grass) | `10%` |
| **Hoenn** | **Mudkip** | Pinwheel Forest *(Outside & Inside)* | Phenomena (Rustling Grass) | `5%` |
| **Sinnoh** | **Turtwig** | Route 5 / Route 16 | Phenomena (Rustling Grass) | `10%` |
| **Sinnoh** | **Chimchar** | Route 5 / Route 16 | Phenomena (Rustling Grass) | `10%` |
| **Sinnoh** | **Piplup** | Route 5 / Route 16 | Phenomena (Rustling Grass) | `5%` |
| **Unova** | **Snivy** | Route 1 | Tall Grass | `5%` |
| **Unova** | **Tepig** | Route 2 | Tall Grass | `5%` |
| **Unova** | **Oshawott** | Route 3 | Tall Grass | `5%` |

#### Event, Mythical & Opposite-Version Legendaries

| Pokémon | Type / Role | Unova Location(s) | Habitat | Chance |
| --- | --- | --- | --- | --- |
| **Victini** | Mythical (#494) | Liberty Garden *(or Desert Resort / Relic Castle if Phenomena table is populated)* | Tall Grass / Phenomena | `5%` (Grass) / `10%` (Liberty Spot) / `1%` (Desert & Castle Spot) |
| **Zorua** | Event Illusion (#570) | Lostlorn Forest; Pinwheel Forest | Tall Grass / Phenomena | `5%` Grass & `5%` Spot (Lostlorn) · `4%` Spot (Pinwheel) |
| **Zoroark** | Event Illusion (#571) | Lostlorn Forest | Dark Grass / Phenomena | `5%` (Dark Grass) · `4%` (Phenomena) |
| **Keldeo** | Mythical (#647) | Moor of Icirrus | Surfing / Rippling Water | `4%` (Surf) · `4%` (Rippling Water) |
| **Meloetta** | Mythical (#648) | Village Bridge | Phenomena (Rustling Grass) | `1%` |
| **Genesect** | Mythical (#649) | P2 Laboratory | Phenomena (Rustling Grass) | `1%` |
| **Reshiram** | Box Legendary (#643) | Dragonspiral Tower | Phenomena (Rustling Grass) | `4%` |
| **Zekrom** | Box Legendary (#644) | Dragonspiral Tower | Phenomena (Rustling Grass) | `4%` |
| **Tornadus** | Force of Nature (#641) | Route 10 | Phenomena (Rustling Grass) | `4%` |
| **Thundurus** | Force of Nature (#642) | Route 10 | Phenomena (Rustling Grass) | `4%` |

---

### Complete Location-by-Location Encounter Table

Every area modified by `sdk/pokebw_catch_em_all.c` is listed below in Unova progression order:

| Unova Location | Pokémon | Habitat | Chance | Notes / Category |
| --- | --- | --- | --- | --- |
| **Route 1** | **Snivy** | Tall Grass | `5%` | Unova Grass Starter |
| **Route 1** | **Pidgey** | Tall Grass | `4%` | Classic Kanto Bird |
| **Route 1** | **Eevee** | Dark Grass | `5%` | Classic Evolution Hub |
| **Route 1** | **Bulbasaur** | Phenomena *(Rustling Grass)* | `10%` | Kanto Starter |
| **Route 1** | **Charmander** | Phenomena *(Rustling Grass)* | `10%` | Kanto Starter |
| **Route 1** | **Squirtle** | Phenomena *(Rustling Grass)* | `5%` | Kanto Starter |
| **Route 2** | **Tepig** | Tall Grass | `5%` | Unova Fire Starter |
| **Route 2** | **Pikachu** | Tall Grass | `5%` | Kanto Classic |
| **Route 2** | **Growlithe** | Tall Grass | `4%` | Kanto Classic |
| **Route 2** | **Vulpix** | Tall Grass | `4%` | Kanto Classic |
| **Route 3** | **Oshawott** | Tall Grass | `5%` | Unova Water Starter |
| **Route 3** | **Shinx** | Tall Grass | `4%` | Sinnoh Favorite |
| **Route 3** | **Riolu** | Dark Grass | `5%` | Sinnoh Favorite |
| **Route 3** | **Chikorita** | Phenomena *(Rustling Grass)* | `10%` | Johto Starter |
| **Route 3** | **Cyndaquil** | Phenomena *(Rustling Grass)* | `10%` | Johto Starter |
| **Route 3** | **Totodile** | Phenomena *(Rustling Grass)* | `5%` | Johto Starter |
| **Wellspring Cave** | **Zubat** | Cave Floor | `5%` | Classic Cave |
| **Wellspring Cave** | **Geodude** | Cave Floor | `5%` | Classic Cave *(Trade Evo ready)* |
| **Wellspring Cave** | **Aron** | Cave Floor | `4%` | Hoenn Favorite |
| **Wellspring Cave** | **Gible** | Phenomena *(Dust Cloud)* | `10%` | Sinnoh Pseudo-Legendary |
| **Dreamyard** | **Pansage** | Tall Grass | `10%` | Elemental Monkey Trio |
| **Dreamyard** | **Pansear** | Tall Grass | `10%` | Elemental Monkey Trio |
| **Dreamyard** | **Panpour** | Tall Grass | `5%` | Elemental Monkey Trio |
| **Dreamyard** | **Abra** | Tall Grass | `5%` | Classic Kanto *(Trade Evo ready)* |
| **Dreamyard** | **Ralts** | Tall Grass | `4%` | Hoenn Favorite |
| **Dreamyard** | **Eevee** | Tall Grass | `4%` | Classic Evolution Hub |
| **Pinwheel Forest** *(Outside & Inside)* | **Cottonee** | Tall Grass | `10%` | Black Version Exclusive |
| **Pinwheel Forest** *(Outside & Inside)* | **Petilil** | Tall Grass | `10%` | White Version Exclusive |
| **Pinwheel Forest** *(Outside & Inside)* | **Sawk** | Tall Grass | `5%` | Black/White Exclusive Swap |
| **Pinwheel Forest** *(Outside & Inside)* | **Throh** | Tall Grass | `5%` | Black/White Exclusive Swap |
| **Pinwheel Forest** *(Outside & Inside)* | **Scyther** | Tall Grass | `4%` | Classic Johto Evo *(Trade Evo ready)* |
| **Pinwheel Forest** *(Outside & Inside)* | **Shroomish** | Tall Grass | `4%` | Hoenn Favorite |
| **Pinwheel Forest** *(Outside & Inside)* | **Heracross** | Dark Grass | `5%` | Johto Favorite |
| **Pinwheel Forest** *(Outside & Inside)* | **Treecko** | Phenomena *(Rustling Grass)* | `10%` | Hoenn Starter |
| **Pinwheel Forest** *(Outside & Inside)* | **Torchic** | Phenomena *(Rustling Grass)* | `10%` | Hoenn Starter |
| **Pinwheel Forest** *(Outside & Inside)* | **Mudkip** | Phenomena *(Rustling Grass)* | `5%` | Hoenn Starter |
| **Pinwheel Forest** *(Outside & Inside)* | **Zorua** | Phenomena *(Rustling Grass)* | `4%` | Built-in Unova Event |
| **Desert Resort** | **Trapinch** | Sand | `5%` | Hoenn Favorite |
| **Desert Resort** | **Gligar** | Sand | `5%` | Sinnoh Evo Line |
| **Desert Resort** | **Larvitar** | Sand | `4%` | Johto Pseudo-Legendary |
| **Desert Resort** | **Tirtouga** | Sand | `4%` | Unova Cover Fossil |
| **Desert Resort** | **Archen** | Sand | `1%` | Unova Plume Fossil |
| **Desert Resort** | **Victini** | Phenomena *(if populated)* | `1%` | Mythical Backup Slot |
| **Relic Castle** | **Tirtouga** | Floor | `5%` | Unova Cover Fossil |
| **Relic Castle** | **Archen** | Floor | `5%` | Unova Plume Fossil |
| **Relic Castle** | **Larvitar** | Floor | `4%` | Johto Pseudo-Legendary |
| **Relic Castle** | **Victini** | Phenomena *(if populated)* | `1%` | Mythical Backup Slot |
| **Route 5 & Route 16** | **Gothita** | Tall Grass | `10%` | Black Version Exclusive |
| **Route 5 & Route 16** | **Solosis** | Tall Grass | `10%` | White Version Exclusive |
| **Route 5 & Route 16** | **Electabuzz** | Tall Grass | `5%` | Classic *(Trade Evo ready)* |
| **Route 5 & Route 16** | **Magmar** | Tall Grass | `4%` | Classic *(Trade Evo ready)* |
| **Route 5 & Route 16** | **Snorlax** | Dark Grass | `5%` | Kanto Favorite |
| **Route 5 & Route 16** | **Turtwig** | Phenomena *(Rustling Grass)* | `10%` | Sinnoh Starter |
| **Route 5 & Route 16** | **Chimchar** | Phenomena *(Rustling Grass)* | `10%` | Sinnoh Starter |
| **Route 5 & Route 16** | **Piplup** | Phenomena *(Rustling Grass)* | `5%` | Sinnoh Starter |
| **Lostlorn Forest** | **Gothita** | Tall Grass | `10%` | Black Version Exclusive |
| **Lostlorn Forest** | **Solosis** | Tall Grass | `10%` | White Version Exclusive |
| **Lostlorn Forest** | **Zorua** | Tall Grass | `5%` | Built-in Unova Event |
| **Lostlorn Forest** | **Zoroark** | Dark Grass | `5%` | Built-in Unova Event |
| **Lostlorn Forest** | **Zorua** | Phenomena *(Rustling Grass)* | `5%` | Built-in Unova Event |
| **Lostlorn Forest** | **Zoroark** | Phenomena *(Rustling Grass)* | `4%` | Built-in Unova Event |
| **Chargestone Cave** | **Magnemite** | Cave Floor | `5%` | Classic Electric/Steel |
| **Chargestone Cave** | **Elekid** | Cave Floor | `5%` | Johto Baby |
| **Chargestone Cave** | **Beldum** | Cave Floor | `4%` | Hoenn Pseudo-Legendary |
| **Chargestone Cave** | **Rotom** | Phenomena *(Dust Cloud)* | `10%` | Sinnoh Form-Changer |
| **Celestial Tower** | **Gastly** | Tower Floor | `5%` | Kanto Ghost *(Trade Evo ready)* |
| **Celestial Tower** | **Duskull** | Tower Floor | `5%` | Hoenn Ghost *(Trade Evo ready)* |
| **Celestial Tower** | **Misdreavus** | Tower Floor | `4%` | Johto Ghost |
| **Celestial Tower** | **Spiritomb** | Tower Floor | `4%` | Sinnoh Rare Ghost/Dark |
| **Moor of Icirrus** | **Keldeo** | Surfing | `4%` | Unova Mythical |
| **Moor of Icirrus** | **Keldeo** | Rippling Water | `4%` | Unova Mythical |
| **Twist Mountain** | **Swinub** | Cave Floor | `5%` | Johto Ice/Ground |
| **Twist Mountain** | **Sneasel** | Cave Floor | `5%` | Johto Dark/Ice |
| **Twist Mountain** | **Snorunt** | Cave Floor | `4%` | Hoenn Ice |
| **Twist Mountain** | **Rhyhorn** | Cave Floor | `4%` | Kanto *(Trade Evo ready)* |
| **Dragonspiral Tower** | **Dratini** | Floor / Grass | `5%` | Kanto Pseudo-Legendary |
| **Dragonspiral Tower** | **Bagon** | Floor / Grass | `5%` | Hoenn Pseudo-Legendary |
| **Dragonspiral Tower** | **Gible** | Floor / Grass | `4%` | Sinnoh Pseudo-Legendary |
| **Dragonspiral Tower** | **Reshiram** | Phenomena *(Rustling Grass)* | `4%` | Pokémon Black Cover Legendary |
| **Dragonspiral Tower** | **Zekrom** | Phenomena *(Rustling Grass)* | `4%` | Pokémon White Cover Legendary |
| **Route 9** | **Gothorita** | Tall Grass | `10%` | Black Version Exclusive |
| **Route 9** | **Duosion** | Tall Grass | `10%` | White Version Exclusive |
| **Route 10** | **Vullaby** | Tall Grass | `10%` | Black Version Exclusive |
| **Route 10** | **Rufflet** | Tall Grass | `10%` | White Version Exclusive |
| **Route 10** | **Tornadus** | Phenomena *(Rustling Grass)* | `4%` | Black Roaming Legendary |
| **Route 10** | **Thundurus** | Phenomena *(Rustling Grass)* | `4%` | White Roaming Legendary |
| **Route 11** | **Vullaby** | Tall Grass | `10%` | Black Version Exclusive |
| **Route 11** | **Rufflet** | Tall Grass | `10%` | White Version Exclusive |
| **Village Bridge** | **Mandibuzz** | Tall Grass | `10%` | Black Version Exclusive |
| **Village Bridge** | **Braviary** | Tall Grass | `10%` | White Version Exclusive |
| **Village Bridge** | **Meloetta** | Phenomena *(Rustling Grass)* | `1%` | Unova Mythical |
| **Route 14 & Abundant Shrine** | **Misdreavus** | Tall Grass | `10%` | White Version Exclusive |
| **Route 14 & Abundant Shrine** | **Murkrow** | Tall Grass | `10%` | Black Version Exclusive |
| **Route 14 & Abundant Shrine** | **Houndour** | Tall Grass | `5%` | Black Version Exclusive |
| **Route 14 & Abundant Shrine** | **Poochyena** | Tall Grass | `5%` | White Version Exclusive |
| **Route 14 & Abundant Shrine** | **Vulpix** | Tall Grass | `4%` | Kanto Classic |
| **Route 14 & Abundant Shrine** | **Growlithe** | Tall Grass | `4%` | Kanto Classic |
| **Liberty Garden** | **Victini** | Tall Grass *(if populated)* | `5%` | Unova Mythical |
| **Liberty Garden** | **Victini** | Phenomena *(if populated)* | `10%` | Unova Mythical |
| **P2 Laboratory** | **Genesect** | Phenomena *(Rustling Grass)* | `1%` | Unova Mythical |
| **Undella Bay / Route 17 / Route 18** | **Lapras** | Surfing | `5%` | Kanto Rare Water/Ice |
| **Undella Bay / Route 17 / Route 18** | **Staryu** | Surfing | `4%` | Kanto Classic |
| **Undella Bay / Route 17 / Route 18** | **Feebas** | Rippling Water | `5%` | Hoenn Rare *(Trade Evo ready)* |
| **Undella Bay / Route 17 / Route 18** | **Magikarp** | Fishing | `15%` | Kanto Classic |
| **Undella Bay / Route 17 / Route 18** | **Horsea** | Rippling Fishing | `15%` | Classic *(Trade Evo ready)* |
| **Victory Road** | **Metang** | Cave Floor | `5%` | Hoenn Pseudo-Legendary Evo |
| **Victory Road** | **Pupitar** | Cave Floor | `5%` | Johto Pseudo-Legendary Evo |
| **Victory Road** | **Gabite** | Cave Floor | `4%` | Sinnoh Pseudo-Legendary Evo |
| **Victory Road** | **Shelgon** | Cave Floor | `4%` | Hoenn Pseudo-Legendary Evo |
| **Giant Chasm** | **Dragonair** | Tall Grass / Cave | `5%` | Kanto Pseudo-Legendary Evo |
| **Giant Chasm** | **Metang** | Tall Grass / Cave | `5%` | Hoenn Pseudo-Legendary Evo |
| **Giant Chasm** | **Lucario** | Tall Grass / Cave | `4%` | Sinnoh Evolution |
| **Giant Chasm** | **Pupitar** | Dark Grass | `5%` | Johto Pseudo-Legendary Evo |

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
