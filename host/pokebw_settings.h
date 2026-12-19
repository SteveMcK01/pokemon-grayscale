/*
 * host/pokebw_settings.h -- Persistent INI settings for the PokeBW Fold
 * Android overlay and gameplay hooks (saved to <profile_dir>/pokebw_settings.ini).
 */

#ifndef EIDOS_HOST_POKEBW_SETTINGS_H
#define EIDOS_HOST_POKEBW_SETTINGS_H

#include "pokebw_gear_state.h"
#include "pokebw_dex_state.h"
#include "pokebw_map_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* TouchControls */
    int touch_visible;
    int touch_opacity; /* 15..100 */
    int touch_scale;   /* 70..140 */

    /* Display */
    int show_fps;
    int fold_pip_mode;
    int pip_enabled;   /* 0 Off, 1 On (top-left hideable PiP HUD) */
    int pip_collapsed; /* 0 Expanded, 1 Collapsed pill */
    int pip_screen;    /* 0=Route Tracker, 1=Mini-Map, 2=Day Care */
    int pip_scale;     /* 60..180 (%) */
    int ui_theme;      /* 0=Gen 1 Pokedex (default), 1=Classic Slate */
    int map_visual_style; /* 0=In-Game 3D Map (default), 1=Classic Tactical */

    /* Gameplay */
    int trade_evo_fix;
    int modern_exp_share;
    int hm_freedom;
    int hm_no_badges;
    int catch_em_all;
    int portable_pc;
    int following_pokemon;
    int overworld_wilds;
    int overworld_wild_density;    /* 1..6 */
    int skateboard_mode;           /* 0 Bicycle, 1 Skateboard */
    char player_sprite_pack[64];   /* ""/"vanilla", "custom", "custom_v2", or user pack folder name */
    char ow_sprite_pack[64];       /* ""/"hgss", "pmd", "gen8", "rom_icons", or user .bwsp filename */

    /* QoL */
    int hard_level_cap;
    int no_random_encounters;
    int always_bite_fishing;
    int instant_text;
    int season_override; /* 0 Auto, 1 Spring, 2 Summer, 3 Autumn, 4 Winter */
    int clock_override;  /* 0 Auto, 1 Morning, 2 Day, 3 Evening, 4 Night */
    int type_effectiveness;
    int fast_forward;       /* runtime toggle (starts 0 on launch) */
    int fast_forward_speed; /* 0=2x, 1=3x, 2=4x, 3=Max */
    int shiny_odds;         /* 0=1/8192, 1=1/1024, 2=1/256, 3=1/64, 4=100% */
    int repel_prompt;       /* 0 Off, 1 On (BW2-style Repel reuse prompt) */
    int ball_carousel;      /* 0 Off, 1 On (One-screen Poké Ball quick-throw carousel) */

    /* Save */
    char save_dir[1024];
} PokebwSettings;

void host_settings_init(const char *profile_dir);
PokebwSettings *host_settings_get(void);
int  host_settings_get_by_id(int id);
void host_settings_reset_controls(void);
void host_settings_reset_defaults(void);
int  host_settings_save(void);
const char *host_settings_path(void);

/* Two-way mirror of eidos built-in EIDOS_OPT_* settings. */
void host_eidos_opt_from_wasm(int id, int value);
int  host_eidos_opt_get(int id);
void host_eidos_opt_set(int id, int value);
unsigned host_eidos_opt_poll_pending(void);

/* One-shot Portable PC Box request (host -> wasm). */
void host_pc_request_open(int mode, unsigned long long now_ms);
unsigned host_pc_request_poll(unsigned long long now_ms);
void host_pc_request_set_result(int status);
int  host_pc_last_status(void);

/* Phase 4.4: One-shot Field-Move Quick-Use request (host -> wasm). */
void host_hm_request_use(int skill_index, unsigned long long now_ms);
unsigned host_hm_request_poll(unsigned long long now_ms);
void host_hm_request_set_result(int status);
int  host_hm_last_status(void);

/* Native Unova Events & Wonder Cards (host -> wasm). */
void host_event_request_submit(int event_id, unsigned long long now_ms);
unsigned host_event_request_poll(unsigned long long now_ms);
void host_event_request_set_result(int event_id, int status);
const char *host_event_status(void);

/* Phase 4.6: One-shot PC Box / Bag Auto-Sort request (host -> wasm). */
void host_sort_request_submit(int kind, int mode, int target, unsigned long long now_ms);
unsigned host_sort_request_poll(unsigned long long now_ms);
void host_sort_request_set_result(int status, int count);
const char *host_sort_status(void);

/* Custom external save folder support (PKForge / emulator .sav interop). */
const char *host_settings_effective_save_dir(void);
void host_settings_set_save_dir(const char *new_dir);
int  host_save_dir_poll_pending(char *out, unsigned n);
const char *host_save_dir_status(void);
void host_save_dir_set_status(const char *msg);
void host_pick_save_dir_begin(void);
void host_pick_save_dir_pump(void);

/* Custom Player Sprite Pack discovery (<effective_save_dir>/player_sprites/). */
void        host_player_packs_refresh(void);
int         host_player_packs_count(void);
const char *host_player_packs_name(int index);
const char *host_player_packs_dir(void);
int         host_player_pack_active_path(char *out, unsigned n);
void        host_player_pack_set(const char *name);
void        host_player_pack_bump_gen(void);
void        host_player_pack_import_begin(void);
void        host_player_pack_export_templates(void);
void        host_player_pack_import_pump(void);
const char *host_player_pack_import_status(void);
void        host_player_pack_import_set_status(const char *msg);
int         host_player_pack_import_busy(void);
void        host_player_pack_import_set_busy(int busy);

/* Swappable Pokémon Overworld & Following Sprite Packs (<effective_save_dir>/ow_sprites/). */
void        host_ow_packs_refresh(void);
int         host_ow_packs_count(void);
const char *host_ow_packs_name(int index);
const char *host_ow_packs_dir(void);
int         host_ow_pack_active_path(char *out, unsigned n);
void        host_ow_pack_set(const char *name);
void        host_ow_pack_bump_gen(void);
int         host_ow_pack_flip_ud_active(void);
void        host_ow_pack_import_begin(void);
void        host_ow_pack_import_pump(void);
const char *host_ow_pack_import_status(void);
void        host_ow_pack_import_set_status(const char *msg);
int         host_ow_pack_import_busy(void);
void        host_ow_pack_import_set_busy(int busy);

/* Phase 2.3: Live Gear telemetry cache & Save Backup Slots. */
typedef struct {
    int exists;
    unsigned long long size_bytes;
    char timestamp[32];
} PokebwBackupSlotInfo;

void host_gear_update(const PokebwGearSnapshot *snap);
const PokebwGearSnapshot *host_gear_get(void);
int  host_gear_active_save_slot(void);
int  host_backup_slot_info(int slot, PokebwBackupSlotInfo *out);
int  host_backup_slot_save(int slot);
int  host_backup_slot_restore(int slot);
const char *host_backup_status(void);

/* Phase 4.8: Built-in Pokédex Lookup cache & requests (host <-> wasm). */
void host_dex_request_submit(int want_index, uint16_t species, uint8_t form, unsigned long long now_ms);
void host_dex_request_submit_ex(int want_index, int play_cry, int shiny, uint16_t species, uint8_t form, unsigned long long now_ms);
unsigned host_dex_request_poll(unsigned long long now_ms);
void host_dex_index_update(const PokebwDexIndex *idx);
const PokebwDexIndex *host_dex_index_get(void);
void host_dex_detail_update(const PokebwDexDetail *detail);
const PokebwDexDetail *host_dex_detail_get(void);
uint32_t host_dex_detail_gen(void);
int  host_dex_detail_copy(PokebwDexDetail *out, uint32_t *out_gen);
void host_dex_icons_update(const PokebwDexIconAtlas *atlas);
uint32_t host_dex_icons_gen(void);
int  host_dex_icons_copy(PokebwDexIconAtlas *out, uint32_t *out_gen);
const char *host_dex_status(void);

/* Phase 4.9: Overhead Area Item Map cache & requests (host <-> wasm). */
void host_map_request_submit(int force_full, unsigned long long now_ms);
unsigned host_map_request_poll(unsigned long long now_ms);
void host_map_update(const PokebwMapSnapshot *snap);
const PokebwMapSnapshot *host_map_get(void);
void     host_map_tex_update(const PokebwMapTexMeta *meta, const uint8_t *rgba, uint32_t rgba_size);
uint32_t host_map_tex_gen(void);
int      host_map_tex_copy(PokebwMapTexMeta *out_meta, uint8_t *out_rgba, uint32_t out_cap, uint32_t *out_gen);

#ifdef __cplusplus
}
#endif

#endif /* EIDOS_HOST_POKEBW_SETTINGS_H */
