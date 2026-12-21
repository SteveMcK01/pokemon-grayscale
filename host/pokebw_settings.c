/*
 * host/pokebw_settings.c -- Persistent INI configuration for PokeBW Fold.
 */

#include "crash_handler.h"
#include "pokebw_settings.h"
#include "pokebw_events.h"
#include "pokebw_settings_ids.h"

#include <ctype.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if defined(_WIN32)
#include <direct.h>
#else
#include <dirent.h>
#endif

static PokebwSettings g_settings;
static char g_settings_path[1024] = "pokebw_settings.ini";
static int g_initialized = 0;
static int g_eidos_opt[POKEBW_EIDOS_OPT_COUNT];
static unsigned char g_eidos_dirty[POKEBW_EIDOS_OPT_COUNT];
static int g_pc_req_pending = 0;
static int g_pc_req_mode = 2;
static unsigned long long g_pc_req_ms = 0;
static int g_pc_last_status = 0;
static int g_hm_req_pending = 0;
static int g_hm_req_skill = 0;
static unsigned long long g_hm_req_ms = 0;
static int g_hm_last_status = 0;
static int g_evt_req_id = 0;
static unsigned long long g_evt_req_ms = 0;
static char g_evt_status[192] = "";
static unsigned g_sort_req_word = 0u;
static int g_sort_req_kind = 0;
static int g_sort_req_mode = 0;
static int g_sort_req_target = 0;
static unsigned long long g_sort_req_ms = 0;
static char g_sort_status[160] = "";
static char g_default_save_dir[1024] = "";
static char g_profile_dir[1024] = "";
static char g_player_packs_dir[1088] = "saves/player_sprites";
static char g_user_packs[32][64];
static int  g_user_pack_count = 0;
static int  g_user_packs_scanned = 0;
static volatile int g_player_pack_gen = 1;
static char g_player_pack_import_status[256] = "";
static int  g_player_pack_import_busy = 0;
static char g_ow_packs_dir[1088] = "saves/ow_sprites";
static char g_ow_user_packs[32][64];
static int  g_ow_user_pack_count = 0;
static int  g_ow_user_packs_scanned = 0;
static volatile int g_ow_pack_gen = 1;
static char g_ow_import_status[256] = "";
static int  g_ow_import_busy = 0;
static int g_save_dir_dirty = 0;
static char g_save_dir_status[160] = "";
static PokebwGearSnapshot g_gear_snap;
static char g_backup_status[160] = "";
static unsigned g_dex_req_word = 0u;
static unsigned long long g_dex_req_ms = 0;
static pthread_mutex_t g_dex_mu = PTHREAD_MUTEX_INITIALIZER;
static PokebwDexIndex g_dex_index;
static PokebwDexDetail g_dex_detail;
static uint32_t g_dex_detail_gen = 0u;
static PokebwDexIconAtlas *g_dex_icons = NULL;
static uint32_t g_dex_icons_gen = 0u;
static char g_dex_status[160] = "";
static unsigned g_map_req_mode = 0u;
static unsigned long long g_map_req_ms = 0;
static PokebwMapSnapshot g_map_snap;
static pthread_mutex_t g_map_tex_mu = PTHREAD_MUTEX_INITIALIZER;
static PokebwMapTexMeta g_map_tex_meta;
static uint8_t *g_map_tex_rgba = NULL;
static uint32_t g_map_tex_gen = 0u;

static void apply_control_defaults(PokebwSettings *s)
{
    s->touch_visible = 1;
    s->touch_opacity = 100;
    s->touch_scale   = 100;
    s->show_fps      = 0;
    s->pip_enabled   = 1;
    s->pip_collapsed = 0;
    s->pip_screen    = 0;
    s->pip_scale     = 100;
    s->ui_theme      = 0;
    s->map_visual_style = 0;
}

static void apply_all_defaults(PokebwSettings *s)
{
    memset(s, 0, sizeof(*s));
    apply_control_defaults(s);
    s->trade_evo_fix = 1;
    s->portable_pc = 1;
    s->following_pokemon = 1;
    s->overworld_wilds = 1;
    s->overworld_wild_density = 4;
    s->type_effectiveness = 1;
    s->repel_prompt = 1;
    s->ball_carousel = 1;
    snprintf(s->ow_sprite_pack, sizeof(s->ow_sprite_pack), "hgss");
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static char *trim_ws(char *p)
{
    size_t len;

    while (*p && isspace((unsigned char)*p)) {
        p++;
    }
    len = strlen(p);
    while (len > 0 && isspace((unsigned char)p[len - 1])) {
        p[--len] = '\0';
    }
    return p;
}

static int parse_bool(const char *v)
{
    if (strcmp(v, "1") == 0 || strcmp(v, "true") == 0 ||
        strcmp(v, "TRUE") == 0 || strcmp(v, "yes") == 0 ||
        strcmp(v, "on") == 0) {
        return 1;
    }
    return 0;
}

static void parse_ini_line(const char *section, const char *key, const char *val)
{
    if (strcmp(section, "TouchControls") == 0) {
        if (strcmp(key, "touch_visible") == 0) g_settings.touch_visible = parse_bool(val);
        else if (strcmp(key, "touch_opacity") == 0) g_settings.touch_opacity = clamp_int(atoi(val), 15, 100);
        else if (strcmp(key, "touch_scale") == 0) g_settings.touch_scale = clamp_int(atoi(val), 70, 140);
    } else if (strcmp(section, "Display") == 0) {
        if (strcmp(key, "show_fps") == 0) g_settings.show_fps = parse_bool(val);
        else if (strcmp(key, "fold_pip_mode") == 0) g_settings.fold_pip_mode = parse_bool(val);
        else if (strcmp(key, "pip_enabled") == 0) g_settings.pip_enabled = parse_bool(val);
        else if (strcmp(key, "pip_collapsed") == 0) g_settings.pip_collapsed = parse_bool(val);
        else if (strcmp(key, "pip_screen") == 0) g_settings.pip_screen = clamp_int(atoi(val), 0, 2);
        else if (strcmp(key, "pip_scale") == 0) g_settings.pip_scale = clamp_int(atoi(val), 60, 180);
        else if (strcmp(key, "ui_theme") == 0) g_settings.ui_theme = clamp_int(atoi(val), 0, 1);
        else if (strcmp(key, "map_visual_style") == 0) g_settings.map_visual_style = clamp_int(atoi(val), 0, 1);
    } else if (strcmp(section, "Gameplay") == 0) {
        if (strcmp(key, "trade_evo_fix") == 0) g_settings.trade_evo_fix = parse_bool(val);
        else if (strcmp(key, "modern_exp_share") == 0) g_settings.modern_exp_share = parse_bool(val);
        else if (strcmp(key, "hm_freedom") == 0) g_settings.hm_freedom = parse_bool(val);
        else if (strcmp(key, "hm_no_badges") == 0) g_settings.hm_no_badges = parse_bool(val);
        else if (strcmp(key, "catch_em_all") == 0) g_settings.catch_em_all = parse_bool(val);
        else if (strcmp(key, "portable_pc") == 0) g_settings.portable_pc = parse_bool(val);
        else if (strcmp(key, "following_pokemon") == 0) g_settings.following_pokemon = parse_bool(val);
        else if (strcmp(key, "overworld_wilds") == 0) g_settings.overworld_wilds = parse_bool(val);
        else if (strcmp(key, "overworld_wild_density") == 0) g_settings.overworld_wild_density = clamp_int(atoi(val), 1, 6);
        else if (strcmp(key, "skateboard_mode") == 0) g_settings.skateboard_mode = parse_bool(val);
        else if (strcmp(key, "player_sprite_pack") == 0) {
            snprintf(g_settings.player_sprite_pack, sizeof(g_settings.player_sprite_pack), "%s", val);
        }
        else if (strcmp(key, "ow_sprite_pack") == 0) {
            snprintf(g_settings.ow_sprite_pack, sizeof(g_settings.ow_sprite_pack), "%s", val);
        }
    } else if (strcmp(section, "QoL") == 0) {
        if (strcmp(key, "hard_level_cap") == 0) g_settings.hard_level_cap = parse_bool(val);
        else if (strcmp(key, "no_random_encounters") == 0) g_settings.no_random_encounters = parse_bool(val);
        else if (strcmp(key, "always_bite_fishing") == 0) g_settings.always_bite_fishing = parse_bool(val);
        else if (strcmp(key, "instant_text") == 0) g_settings.instant_text = parse_bool(val);
        else if (strcmp(key, "season_override") == 0) g_settings.season_override = clamp_int(atoi(val), 0, 4);
        else if (strcmp(key, "clock_override") == 0) g_settings.clock_override = clamp_int(atoi(val), 0, 4);
        else if (strcmp(key, "type_effectiveness") == 0) g_settings.type_effectiveness = parse_bool(val);
        else if (strcmp(key, "fast_forward_speed") == 0) g_settings.fast_forward_speed = clamp_int(atoi(val), 0, 3);
        else if (strcmp(key, "shiny_odds") == 0) g_settings.shiny_odds = clamp_int(atoi(val), 0, 4);
        else if (strcmp(key, "repel_prompt") == 0) g_settings.repel_prompt = parse_bool(val);
        else if (strcmp(key, "ball_carousel") == 0) g_settings.ball_carousel = parse_bool(val);
    } else if (strcmp(section, "Save") == 0) {
        if (strcmp(key, "save_dir") == 0) {
            snprintf(g_settings.save_dir, sizeof(g_settings.save_dir), "%s", val);
        }
    }
}

static void load_ini(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[1200];
    char section[64] = "";

    if (f == NULL) {
        return;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        char *s = trim_ws(line);
        char *eq;

        if (*s == '\0' || *s == '#' || *s == ';') {
            continue;
        }
        if (*s == '[') {
            char *end = strchr(s + 1, ']');
            if (end != NULL) {
                *end = '\0';
                snprintf(section, sizeof(section), "%s", trim_ws(s + 1));
            }
            continue;
        }
        eq = strchr(s, '=');
        if (eq != NULL) {
            char *k;
            char *v;
            *eq = '\0';
            k = trim_ws(s);
            v = trim_ws(eq + 1);
            parse_ini_line(section, k, v);
        }
    }
    fclose(f);
}

static void init_eidos_opt_defaults(void)
{
    memset(g_eidos_opt, 0, sizeof(g_eidos_opt));
    memset(g_eidos_dirty, 0, sizeof(g_eidos_dirty));
    g_eidos_opt[POKEBW_EIDOS_OPT_LAYOUT] = 2; /* One Screen */
    g_eidos_opt[POKEBW_EIDOS_OPT_VOLUME] = 50;
    g_eidos_opt[POKEBW_EIDOS_OPT_MOVE_COLOURS] = 1;
    g_eidos_opt[POKEBW_EIDOS_OPT_VSYNC] = 1;
}

void host_settings_init(const char *profile_dir)
{
    apply_all_defaults(&g_settings);
    init_eidos_opt_defaults();
    if (profile_dir != NULL && profile_dir[0] != '\0') {
        size_t len = strlen(profile_dir);
        snprintf(g_profile_dir, sizeof(g_profile_dir), "%s", profile_dir);
        while (len > 1 && (g_profile_dir[len - 1] == '/' || g_profile_dir[len - 1] == '\\')) {
            g_profile_dir[--len] = '\0';
        }
        len = strlen(profile_dir);
        if (profile_dir[len - 1] == '/' || profile_dir[len - 1] == '\\') {
            snprintf(g_settings_path, sizeof(g_settings_path), "%spokebw_settings.ini", profile_dir);
            snprintf(g_default_save_dir, sizeof(g_default_save_dir), "%ssaves", profile_dir);
        } else {
            snprintf(g_settings_path, sizeof(g_settings_path), "%s/pokebw_settings.ini", profile_dir);
            snprintf(g_default_save_dir, sizeof(g_default_save_dir), "%s/saves", profile_dir);
        }
    } else {
        g_profile_dir[0] = '\0';
        snprintf(g_settings_path, sizeof(g_settings_path), "pokebw_settings.ini");
        snprintf(g_default_save_dir, sizeof(g_default_save_dir), "saves");
    }
    g_initialized = 1;
    load_ini(g_settings_path);
    if (g_settings.instant_text != 0) {
        g_eidos_opt[POKEBW_EIDOS_OPT_INSTANT_TEXT] = 1;
        g_eidos_dirty[POKEBW_EIDOS_OPT_INSTANT_TEXT] = 1;
    }
}

PokebwSettings *host_settings_get(void)
{
    if (!g_initialized) {
        host_settings_init(NULL);
    }
    return &g_settings;
}

int host_settings_get_by_id(int id)
{
    const PokebwSettings *s = host_settings_get();

    switch (id) {
    case POKEBW_SET_TOUCH_VISIBLE:        return s->touch_visible;
    case POKEBW_SET_TOUCH_OPACITY:        return s->touch_opacity;
    case POKEBW_SET_TOUCH_SCALE:          return s->touch_scale;
    case POKEBW_SET_SHOW_FPS:             return s->show_fps;
    case POKEBW_SET_TRADE_EVO_FIX:        return s->trade_evo_fix;
    case POKEBW_SET_MODERN_EXP_SHARE:     return s->modern_exp_share;
    case POKEBW_SET_HM_FREEDOM:           return s->hm_freedom;
    case POKEBW_SET_HM_NO_BADGES:         return s->hm_no_badges;
    case POKEBW_SET_CATCH_EM_ALL:         return s->catch_em_all;
    case POKEBW_SET_PORTABLE_PC:          return s->portable_pc;
    case POKEBW_SET_FOLLOWING_POKEMON:    return s->following_pokemon;
    case POKEBW_SET_OVERWORLD_WILDS:      return s->overworld_wilds;
    case POKEBW_SET_OVERWORLD_WILD_DENSITY: return clamp_int(s->overworld_wild_density, 1, 6);
    case POKEBW_SET_FOLD_PIP_MODE:        return s->fold_pip_mode;
    case POKEBW_SET_HARD_LEVEL_CAP:       return s->hard_level_cap;
    case POKEBW_SET_NO_RANDOM_ENCOUNTERS: return s->no_random_encounters;
    case POKEBW_SET_ALWAYS_BITE_FISHING:  return s->always_bite_fishing;
    case POKEBW_SET_INSTANT_TEXT:         return s->instant_text;
    case POKEBW_SET_SEASON_OVERRIDE:      return s->season_override;
    case POKEBW_SET_CLOCK_OVERRIDE:       return s->clock_override;
    case POKEBW_SET_TYPE_EFFECTIVENESS:   return s->type_effectiveness;
    case POKEBW_SET_FAST_FORWARD:         return s->fast_forward ? 1 : 0;
    case POKEBW_SET_FAST_FORWARD_SPEED:   return clamp_int(s->fast_forward_speed, 0, 3);
    case POKEBW_SET_SHINY_ODDS:           return clamp_int(s->shiny_odds, 0, 4);
    case POKEBW_SET_REPEL_PROMPT:         return s->repel_prompt;
    case POKEBW_SET_BALL_CAROUSEL:        return s->ball_carousel;
    case POKEBW_SET_SKATEBOARD_MODE:      return s->skateboard_mode ? 1 : 0;
    case POKEBW_SET_PLAYER_SPRITE_PACK: {
        if (s->player_sprite_pack[0] == '\0' || strcmp(s->player_sprite_pack, "vanilla") == 0) {
            return 0;
        }
        if (strcmp(s->player_sprite_pack, "custom") == 0) {
            return 1;
        }
        if (strcmp(s->player_sprite_pack, "custom_v2") == 0) {
            return 2;
        }
        if (!g_user_packs_scanned) {
            host_player_packs_refresh();
        }
        for (int i = 0; i < g_user_pack_count; i++) {
            if (strcmp(g_user_packs[i], s->player_sprite_pack) == 0) {
                return 3 + i;
            }
        }
        return 3;
    }
    case POKEBW_SET_OW_SPRITE_PACK: {
        if (s->ow_sprite_pack[0] == '\0' || strcmp(s->ow_sprite_pack, "hgss") == 0) {
            return 0;
        }
        if (strcmp(s->ow_sprite_pack, "pmd") == 0) {
            return 1;
        }
        if (strcmp(s->ow_sprite_pack, "gen8") == 0) {
            return 2;
        }
        if (strcmp(s->ow_sprite_pack, "rom_icons") == 0) {
            return 3;
        }
        if (!g_ow_user_packs_scanned) {
            host_ow_packs_refresh();
        }
        for (int i = 0; i < g_ow_user_pack_count; i++) {
            if (strcmp(g_ow_user_packs[i], s->ow_sprite_pack) == 0) {
                return 4 + i;
            }
        }
        return 4;
    }
    case POKEBW_SET_OW_SPRITE_PACK_GEN:   return (int)g_ow_pack_gen;
    case POKEBW_SET_MAP_VISUAL_STYLE:     return clamp_int(s->map_visual_style, 0, 1);
    case POKEBW_SET_PLAYER_SPRITE_PACK_GEN: return (int)g_player_pack_gen;
    default:                              return 0;
    }
}

void host_settings_reset_controls(void)
{
    apply_control_defaults(host_settings_get());
    (void)host_settings_save();
}

void host_settings_reset_defaults(void)
{
    PokebwSettings *s = host_settings_get();
    int had_custom_dir = (s->save_dir[0] != '\0');

    apply_all_defaults(s);
    if (had_custom_dir) {
        g_save_dir_dirty = 1;
        snprintf(g_save_dir_status, sizeof(g_save_dir_status),
                 "Save folder reset to default. Restart app if switching existing saves.");
    }
    host_eidos_opt_set(POKEBW_EIDOS_OPT_INSTANT_TEXT, 0);
    host_crash_set_save_dir(host_settings_effective_save_dir());
    (void)host_settings_save();
}

static int write_ini_file(const char *path, const PokebwSettings *s)
{
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        return -1;
    }
    fprintf(f,
            "# Pokemon Grayscale Settings\n\n"
            "[TouchControls]\n"
            "touch_visible = %d\n"
            "touch_opacity = %d\n"
            "touch_scale = %d\n\n"
            "[Display]\n"
            "show_fps = %d\n"
            "fold_pip_mode = %d\n"
            "pip_enabled = %d\n"
            "pip_collapsed = %d\n"
            "pip_screen = %d\n"
            "pip_scale = %d\n"
            "ui_theme = %d\n"
            "map_visual_style = %d\n\n"
            "[Gameplay]\n"
            "trade_evo_fix = %d\n"
            "modern_exp_share = %d\n"
            "hm_freedom = %d\n"
            "hm_no_badges = %d\n"
            "catch_em_all = %d\n"
            "portable_pc = %d\n"
            "following_pokemon = %d\n"
            "overworld_wilds = %d\n"
            "overworld_wild_density = %d\n"
            "skateboard_mode = %d\n"
            "player_sprite_pack = %s\n"
            "ow_sprite_pack = %s\n\n"
            "[QoL]\n"
            "hard_level_cap = %d\n"
            "no_random_encounters = %d\n"
            "always_bite_fishing = %d\n"
            "instant_text = %d\n"
            "season_override = %d\n"
            "clock_override = %d\n"
            "type_effectiveness = %d\n"
            "fast_forward_speed = %d\n"
            "shiny_odds = %d\n"
            "repel_prompt = %d\n"
            "ball_carousel = %d\n\n"
            "[Save]\n"
            "save_dir = %s\n",
            s->touch_visible ? 1 : 0,
            clamp_int(s->touch_opacity, 15, 100),
            clamp_int(s->touch_scale, 70, 140),
            s->show_fps ? 1 : 0,
            s->fold_pip_mode ? 1 : 0,
            s->pip_enabled ? 1 : 0,
            s->pip_collapsed ? 1 : 0,
            clamp_int(s->pip_screen, 0, 2),
            clamp_int(s->pip_scale, 60, 180),
            clamp_int(s->ui_theme, 0, 1),
            clamp_int(s->map_visual_style, 0, 1),
            s->trade_evo_fix ? 1 : 0,
            s->modern_exp_share ? 1 : 0,
            s->hm_freedom ? 1 : 0,
            s->hm_no_badges ? 1 : 0,
            s->catch_em_all ? 1 : 0,
            s->portable_pc ? 1 : 0,
            s->following_pokemon ? 1 : 0,
            s->overworld_wilds ? 1 : 0,
            clamp_int(s->overworld_wild_density, 1, 6),
            s->skateboard_mode ? 1 : 0,
            s->player_sprite_pack[0] ? s->player_sprite_pack : "vanilla",
            s->ow_sprite_pack[0] ? s->ow_sprite_pack : "hgss",
            s->hard_level_cap ? 1 : 0,
            s->no_random_encounters ? 1 : 0,
            s->always_bite_fishing ? 1 : 0,
            s->instant_text ? 1 : 0,
            clamp_int(s->season_override, 0, 4),
            clamp_int(s->clock_override, 0, 4),
            s->type_effectiveness ? 1 : 0,
            clamp_int(s->fast_forward_speed, 0, 3),
            clamp_int(s->shiny_odds, 0, 4),
            s->repel_prompt ? 1 : 0,
            s->ball_carousel ? 1 : 0,
            s->save_dir);
    if (ferror(f) || fclose(f) != 0) {
        return -1;
    }
    return 0;
}

int host_settings_save(void)
{
    const PokebwSettings *s = host_settings_get();
    char tmp_path[1040];

    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_settings_path);
    if (write_ini_file(tmp_path, s) == 0) {
        if (rename(tmp_path, g_settings_path) == 0) {
            return 0;
        }
        (void)remove(tmp_path);
    }
    return write_ini_file(g_settings_path, s);
}

const char *host_settings_path(void)
{
    if (!g_initialized) {
        host_settings_init(NULL);
    }
    return g_settings_path;
}

void host_eidos_opt_from_wasm(int id, int value)
{
    if (!g_initialized) {
        host_settings_init(NULL);
    }
    if (id < 0 || id >= POKEBW_EIDOS_OPT_COUNT) {
        return;
    }
    if (g_eidos_dirty[id]) {
        return;
    }
    g_eidos_opt[id] = value;
    if (id == POKEBW_EIDOS_OPT_INSTANT_TEXT) {
        g_settings.instant_text = value ? 1 : 0;
    }
}

int host_eidos_opt_get(int id)
{
    if (!g_initialized) {
        host_settings_init(NULL);
    }
    if (id < 0 || id >= POKEBW_EIDOS_OPT_COUNT) {
        return 0;
    }
    return g_eidos_opt[id];
}

void host_eidos_opt_set(int id, int value)
{
    if (!g_initialized) {
        host_settings_init(NULL);
    }
    if (id < 0 || id >= POKEBW_EIDOS_OPT_COUNT) {
        return;
    }
    g_eidos_opt[id] = value;
    g_eidos_dirty[id] = 1;
    if (id == POKEBW_EIDOS_OPT_INSTANT_TEXT) {
        g_settings.instant_text = value ? 1 : 0;
        (void)host_settings_save();
    }
}

unsigned host_eidos_opt_poll_pending(void)
{
    int id;

    for (id = 0; id < POKEBW_EIDOS_OPT_COUNT; id++) {
        if (g_eidos_dirty[id]) {
            g_eidos_dirty[id] = 0;
            return (((unsigned)(id + 1)) << 16) | ((unsigned)g_eidos_opt[id] & 0xFFFFu);
        }
    }
    return 0u;
}

void host_pc_request_open(int mode, unsigned long long now_ms)
{
    g_pc_req_mode = clamp_int(mode, 0, 3);
    g_pc_req_pending = 1;
    g_pc_req_ms = now_ms;
    g_pc_last_status = 0;
}

unsigned host_pc_request_poll(unsigned long long now_ms)
{
    if (!g_pc_req_pending) {
        return 0u;
    }
    if (now_ms > g_pc_req_ms && (now_ms - g_pc_req_ms) > 1500ull) {
        g_pc_req_pending = 0;
        g_pc_last_status = -1;
        return 0u;
    }
    g_pc_req_pending = 0;
    return (unsigned)(g_pc_req_mode + 1);
}

void host_pc_request_set_result(int status)
{
    g_pc_last_status = status;
}

int host_pc_last_status(void)
{
    return g_pc_last_status;
}

void host_hm_request_use(int skill_index, unsigned long long now_ms)
{
    if (skill_index < 0 || skill_index > 15) {
        return;
    }
    g_hm_req_skill = skill_index;
    g_hm_req_pending = 1;
    g_hm_req_ms = now_ms;
    g_hm_last_status = 0;
}

unsigned host_hm_request_poll(unsigned long long now_ms)
{
    if (!g_hm_req_pending) {
        return 0u;
    }
    if (now_ms > g_hm_req_ms && (now_ms - g_hm_req_ms) > 1500ull) {
        g_hm_req_pending = 0;
        g_hm_last_status = -1;
        return 0u;
    }
    g_hm_req_pending = 0;
    return (unsigned)(g_hm_req_skill + 1);
}

void host_hm_request_set_result(int status)
{
    g_hm_last_status = status;
}

int host_hm_last_status(void)
{
    return g_hm_last_status;
}

void host_event_request_submit(int event_id, unsigned long long now_ms)
{
    if (event_id <= POKEBW_EVT_NONE || event_id > POKEBW_EVT_GENESECT) {
        return;
    }
    g_evt_req_id = event_id;
    g_evt_req_ms = now_ms;
    snprintf(g_evt_status, sizeof(g_evt_status), "Applying event trigger...");
}

unsigned host_event_request_poll(unsigned long long now_ms)
{
    int req;

    if (g_evt_req_id == POKEBW_EVT_NONE) {
        return 0u;
    }
    if (now_ms > g_evt_req_ms && (now_ms - g_evt_req_ms) > 5000ull) {
        g_evt_req_id = POKEBW_EVT_NONE;
        snprintf(g_evt_status, sizeof(g_evt_status),
                 "Event unavailable right now (free-roam overworld only).");
        return 0u;
    }
    req = g_evt_req_id;
    g_evt_req_id = POKEBW_EVT_NONE;
    return (unsigned)req;
}

void host_event_request_set_result(int event_id, int status)
{
    switch (status) {
    case POKEBW_EVT_RES_OK:
        if (event_id == POKEBW_EVT_LIBERTY_PASS) {
            snprintf(g_evt_status, sizeof(g_evt_status),
                     "Liberty Pass Wonder Card added! Pick it up from the Deliveryman in any Pokemon Center, then board at Castelia Liberty Pier.");
        } else if (event_id == POKEBW_EVT_OPP_GENIE) {
            snprintf(g_evt_status, sizeof(g_evt_status),
                     "Opposite roaming genie unleashed across Unova! Check route gates for storms; catch both to unlock Abundant Shrine Landorus.");
        } else if (event_id == POKEBW_EVT_KELDEO) {
            snprintf(g_evt_status, sizeof(g_evt_status),
                     "Keldeo Wonder Card added! Talk to the Deliveryman, then take Cobalion/Terrakion/Virizion to Moor of Icirrus to battle Keldeo.");
        } else if (event_id == POKEBW_EVT_MELOETTA) {
            snprintf(g_evt_status, sizeof(g_evt_status),
                     "Meloetta Wonder Card added! Talk to the Deliveryman, then visit Castelia City Cafe Sonata to battle Meloetta.");
        } else if (event_id == POKEBW_EVT_GENESECT) {
            snprintf(g_evt_status, sizeof(g_evt_status),
                     "Genesect Wonder Card added! Talk to the Deliveryman, then visit P2 Laboratory to battle Dudley for Genesect + 4 Drives.");
        }
        break;
    case POKEBW_EVT_RES_NEED_POSTGAME:
        snprintf(g_evt_status, sizeof(g_evt_status),
                 "Locked: defeat the Elite Four (unlock National Dex) first.");
        break;
    case POKEBW_EVT_RES_ALREADY_DONE:
        snprintf(g_evt_status, sizeof(g_evt_status),
                 "This event card or roaming legendary has already been activated/caught.");
        break;
    case POKEBW_EVT_RES_ALBUM_FULL:
        snprintf(g_evt_status, sizeof(g_evt_status),
                 "Wonder Card album is full (max 12 cards). Delete an old card in Mystery Gift first.");
        break;
    default:
        snprintf(g_evt_status, sizeof(g_evt_status),
                 "Event unavailable right now (enter overworld with a loaded save).");
        break;
    }
}

const char *host_event_status(void)
{
    return g_evt_status;
}

void host_sort_request_submit(int kind, int mode, int target, unsigned long long now_ms)
{
    g_sort_req_kind = kind;
    g_sort_req_mode = mode;
    g_sort_req_target = target;
    g_sort_req_ms = now_ms;
    g_sort_req_word = pokebw_sort_pack(kind, mode, target);
    snprintf(g_sort_status, sizeof(g_sort_status), "Sorting...");
}

unsigned host_sort_request_poll(unsigned long long now_ms)
{
    unsigned word;

    if (g_sort_req_word == 0u) {
        return 0u;
    }
    if (now_ms > g_sort_req_ms && (now_ms - g_sort_req_ms) > 5000ull) {
        g_sort_req_word = 0u;
        snprintf(g_sort_status, sizeof(g_sort_status),
                 "Sort unavailable right now (free-roam overworld only).");
        return 0u;
    }
    word = g_sort_req_word;
    g_sort_req_word = 0u;
    return word;
}

void host_sort_request_set_result(int status, int count)
{
    static const char *const k_pc_modes[] = { "Dex #", "Name (A-Z)", "Level", "Type", "Shiny First" };
    static const char *const k_bag_modes[] = { "Game Order", "Name (A-Z)", "Quantity", "Item ID" };
    static const char *const k_pockets[] = { "Items", "Medicine", "TM & HM", "Berries", "Key Items" };

    if (status < 0) {
        snprintf(g_sort_status, sizeof(g_sort_status),
                 "Sort blocked (only available while free-roaming on the overworld).");
        return;
    }
    if (status == 0) {
        if (g_sort_req_kind == POKEBW_SORT_KIND_PC_BOX || g_sort_req_kind == POKEBW_SORT_KIND_PC_ALL) {
            snprintf(g_sort_status, sizeof(g_sort_status), "Target box selection is already empty.");
        } else {
            snprintf(g_sort_status, sizeof(g_sort_status), "Target pocket selection is already empty.");
        }
        return;
    }

    if (g_sort_req_kind == POKEBW_SORT_KIND_PC_BOX) {
        int b = g_sort_req_target;
        const char *m = (g_sort_req_mode >= 0 && g_sort_req_mode < 5) ? k_pc_modes[g_sort_req_mode] : "Order";
        if (b >= 0 && b < POKEBW_GEAR_MAX_BOXES && g_gear_snap.box_names[b][0] != '\0') {
            snprintf(g_sort_status, sizeof(g_sort_status),
                     "Sorted %s (%d Pokemon) by %s.", g_gear_snap.box_names[b], count, m);
        } else {
            snprintf(g_sort_status, sizeof(g_sort_status),
                     "Sorted Box %d (%d Pokemon) by %s.", b + 1, count, m);
        }
    } else if (g_sort_req_kind == POKEBW_SORT_KIND_PC_ALL) {
        const char *m = (g_sort_req_mode >= 0 && g_sort_req_mode < 5) ? k_pc_modes[g_sort_req_mode] : "Order";
        snprintf(g_sort_status, sizeof(g_sort_status),
                 "Sorted all usable boxes (%d Pokemon) by %s.", count, m);
    } else if (g_sort_req_kind == POKEBW_SORT_KIND_BAG_POCKET) {
        int pk = clamp_int(g_sort_req_target, 0, POKEBW_GEAR_BAG_POCKETS - 1);
        const char *m = (g_sort_req_mode >= 0 && g_sort_req_mode < 4) ? k_bag_modes[g_sort_req_mode] : "Order";
        snprintf(g_sort_status, sizeof(g_sort_status),
                 "Sorted %s (%d stacks) by %s.", k_pockets[pk], count, m);
    } else {
        const char *m = (g_sort_req_mode >= 0 && g_sort_req_mode < 4) ? k_bag_modes[g_sort_req_mode] : "Order";
        snprintf(g_sort_status, sizeof(g_sort_status),
                 "Sorted all Bag pockets (%d stacks) by %s.", count, m);
    }
}

const char *host_sort_status(void)
{
    return g_sort_status;
}

const char *host_settings_effective_save_dir(void)
{
    const PokebwSettings *s = host_settings_get();

    if (s->save_dir[0] != '\0') {
        return s->save_dir;
    }
    return g_default_save_dir[0] != '\0' ? g_default_save_dir : "saves";
}

static int file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f != NULL) {
        fclose(f);
        return 1;
    }
    return 0;
}

static int copy_file_atomic(const char *src_path, const char *dst_path)
{
    FILE *in;
    FILE *out;
    char tmp_path[1208];
    unsigned char buf[16384];
    size_t nread;
    int ok = 1;

    in = fopen(src_path, "rb");
    if (in == NULL) {
        return -1;
    }
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", dst_path);
    out = fopen(tmp_path, "wb");
    if (out == NULL) {
        fclose(in);
        return -1;
    }
    while ((nread = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, nread, out) != nread) {
            ok = 0;
            break;
        }
    }
    if (ferror(in) || ferror(out)) {
        ok = 0;
    }
    if (fclose(out) != 0) {
        ok = 0;
    }
    fclose(in);
    if (!ok || rename(tmp_path, dst_path) != 0) {
        (void)remove(tmp_path);
        return -1;
    }
    return 0;
}

void host_settings_set_save_dir(const char *new_dir)
{
    PokebwSettings *s = host_settings_get();
    char clean_dir[1024];
    char old_eff[1024];
    char new_eff[1024];
    size_t len;

    snprintf(old_eff, sizeof(old_eff), "%s", host_settings_effective_save_dir());
    if (new_dir == NULL) {
        clean_dir[0] = '\0';
    } else {
        snprintf(clean_dir, sizeof(clean_dir), "%s", new_dir);
        len = strlen(clean_dir);
        while (len > 1 && (clean_dir[len - 1] == '/' || clean_dir[len - 1] == '\\')) {
            clean_dir[--len] = '\0';
        }
    }

    snprintf(s->save_dir, sizeof(s->save_dir), "%s", clean_dir);
    (void)host_settings_save();
    snprintf(new_eff, sizeof(new_eff), "%s", host_settings_effective_save_dir());
    host_crash_set_save_dir(new_eff);

    if (strcmp(old_eff, new_eff) != 0) {
        g_user_packs_scanned = 0;
        g_ow_user_packs_scanned = 0;
        char old_sav[1200];
        char new_sav[1200];

        snprintf(old_sav, sizeof(old_sav), "%s/pokeblack.sav", old_eff);
        snprintf(new_sav, sizeof(new_sav), "%s/pokeblack.sav", new_eff);
        if (file_exists(new_sav)) {
            snprintf(g_save_dir_status, sizeof(g_save_dir_status),
                     "Save folder updated. Restart app to load the existing .sav here.");
        } else if (file_exists(old_sav)) {
            if (copy_file_atomic(old_sav, new_sav) == 0) {
                snprintf(g_save_dir_status, sizeof(g_save_dir_status),
                         "Save folder updated (copied pokeblack.sav).");
            } else {
                snprintf(g_save_dir_status, sizeof(g_save_dir_status),
                         "Save folder updated (could not copy existing pokeblack.sav).");
            }
        } else {
            snprintf(g_save_dir_status, sizeof(g_save_dir_status),
                     "Save folder updated.");
        }
        g_save_dir_dirty = 1;
    } else {
        snprintf(g_save_dir_status, sizeof(g_save_dir_status),
                 "Save folder unchanged.");
    }
}

int host_save_dir_poll_pending(char *out, unsigned n)
{
    const char *eff;
    size_t len;

    if (!g_save_dir_dirty || out == NULL || n == 0u) {
        return 0;
    }
    eff = host_settings_effective_save_dir();
    len = strlen(eff);
    if (len >= n) {
        return 0;
    }
    g_save_dir_dirty = 0;
    memcpy(out, eff, len + 1);
    return 1;
}

const char *host_save_dir_status(void)
{
    return g_save_dir_status;
}

void host_save_dir_set_status(const char *msg)
{
    snprintf(g_save_dir_status, sizeof(g_save_dir_status), "%s", msg != NULL ? msg : "");
}

void host_gear_update(const PokebwGearSnapshot *snap)
{
    if (snap == NULL) {
        return;
    }
    g_gear_snap = *snap;
}

const PokebwGearSnapshot *host_gear_get(void)
{
    return &g_gear_snap;
}

int host_gear_active_save_slot(void)
{
    char slot_path[1152];
    FILE *f;
    int slot = 1;

    if (g_gear_snap.valid != 0u &&
        g_gear_snap.active_save_slot >= 1u &&
        g_gear_snap.active_save_slot <= 8u) {
        return (int)g_gear_snap.active_save_slot;
    }
    snprintf(slot_path, sizeof(slot_path), "%s/slot.txt", host_settings_effective_save_dir());
    f = fopen(slot_path, "rb");
    if (f != NULL) {
        if (fscanf(f, "%d", &slot) != 1 || slot < 1 || slot > 8) {
            slot = 1;
        }
        fclose(f);
    }
    return slot;
}

static void make_dir_if_needed(const char *dir)
{
#if defined(_WIN32)
    (void)_mkdir(dir);
#else
    (void)mkdir(dir, 0755);
#endif
}

static int active_save_file_path(char *out, size_t out_sz)
{
    const char *eff = host_settings_effective_save_dir();
    int slot = host_gear_active_save_slot();
    int n;

    if (slot <= 1) {
        n = snprintf(out, out_sz, "%s/pokeblack.sav", eff);
    } else {
        char slots_dir[1152];
        snprintf(slots_dir, sizeof(slots_dir), "%s/slots", eff);
        make_dir_if_needed(slots_dir);
        n = snprintf(out, out_sz, "%s/slots/save%d.sav", eff, slot);
    }
    return (n < 0 || (size_t)n >= out_sz) ? -1 : 0;
}

static int backup_slot_path(int slot, char *out, size_t out_sz, int create_dir)
{
    const char *eff = host_settings_effective_save_dir();
    char backup_dir[1152];
    int n;

    if (slot < 1 || slot > 3) {
        return -1;
    }
    if (create_dir) {
        snprintf(backup_dir, sizeof(backup_dir), "%s/backups", eff);
        make_dir_if_needed(backup_dir);
    }
    n = snprintf(out, out_sz, "%s/backups/backup_%d.sav", eff, slot);
    return (n < 0 || (size_t)n >= out_sz) ? -1 : 0;
}

int host_backup_slot_info(int slot, PokebwBackupSlotInfo *out)
{
    char path[1152];
    struct stat st;
    struct tm tm_buf;

    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    if (backup_slot_path(slot, path, sizeof(path), 0) != 0) {
        return -1;
    }
    if (stat(path, &st) != 0 || st.st_size <= 0) {
        return 0;
    }
    out->exists = 1;
    out->size_bytes = (unsigned long long)st.st_size;
#if defined(_WIN32)
    if (localtime_s(&tm_buf, &st.st_mtime) == 0) {
        strftime(out->timestamp, sizeof(out->timestamp), "%Y-%m-%d %H:%M", &tm_buf);
    } else {
        snprintf(out->timestamp, sizeof(out->timestamp), "Saved");
    }
#else
    if (localtime_r(&st.st_mtime, &tm_buf) != NULL) {
        strftime(out->timestamp, sizeof(out->timestamp), "%Y-%m-%d %H:%M", &tm_buf);
    } else {
        snprintf(out->timestamp, sizeof(out->timestamp), "Saved");
    }
#endif
    return 0;
}

int host_backup_slot_save(int slot)
{
    char src[1152];
    char dst[1152];

    if (active_save_file_path(src, sizeof(src)) != 0 ||
        backup_slot_path(slot, dst, sizeof(dst), 1) != 0) {
        snprintf(g_backup_status, sizeof(g_backup_status), "Invalid backup slot %d.", slot);
        return -1;
    }
    if (!file_exists(src)) {
        snprintf(g_backup_status, sizeof(g_backup_status),
                 "No active save file found to back up yet (save in-game first).");
        return -1;
    }
    if (copy_file_atomic(src, dst) != 0) {
        snprintf(g_backup_status, sizeof(g_backup_status),
                 "Failed to write Backup Slot %d.", slot);
        return -1;
    }
    snprintf(g_backup_status, sizeof(g_backup_status),
             "Backed up Slot %d/8 to Backup %d.", host_gear_active_save_slot(), slot);
    return 0;
}

int host_backup_slot_restore(int slot)
{
    char src[1152];
    char dst[1152];

    if (backup_slot_path(slot, src, sizeof(src), 0) != 0 ||
        active_save_file_path(dst, sizeof(dst)) != 0) {
        snprintf(g_backup_status, sizeof(g_backup_status), "Invalid backup slot %d.", slot);
        return -1;
    }
    if (!file_exists(src)) {
        snprintf(g_backup_status, sizeof(g_backup_status), "Backup %d is empty.", slot);
        return -1;
    }
    if (copy_file_atomic(src, dst) != 0) {
        snprintf(g_backup_status, sizeof(g_backup_status),
                 "Failed to restore Backup %d.", slot);
        return -1;
    }
    snprintf(g_backup_status, sizeof(g_backup_status),
             "Restored Backup %d into Save Slot %d/8. Restart or reload save from Title.",
             slot, host_gear_active_save_slot());
    return 0;
}

const char *host_backup_status(void)
{
    return g_backup_status;
}

void host_dex_request_submit_ex(
    int want_index, int play_cry, int shiny, uint16_t species, uint8_t form, unsigned long long now_ms)
{
    pthread_mutex_lock(&g_dex_mu);
    g_dex_req_ms = now_ms;
    g_dex_req_word = pokebw_dex_pack_ex(want_index, play_cry, shiny, species, form);
    if (!play_cry) {
        snprintf(g_dex_status, sizeof(g_dex_status), "Loading Pokedex data...");
    }
    pthread_mutex_unlock(&g_dex_mu);
}

void host_dex_request_submit(int want_index, uint16_t species, uint8_t form, unsigned long long now_ms)
{
    host_dex_request_submit_ex(want_index, 0, 0, species, form, now_ms);
}

unsigned host_dex_request_poll(unsigned long long now_ms)
{
    unsigned word;

    pthread_mutex_lock(&g_dex_mu);
    if (g_dex_req_word == 0u) {
        pthread_mutex_unlock(&g_dex_mu);
        return 0u;
    }
    if (now_ms > g_dex_req_ms && (now_ms - g_dex_req_ms) > 5000ull) {
        g_dex_req_word = 0u;
        snprintf(g_dex_status, sizeof(g_dex_status),
                 "Pokedex lookup requires free-roam overworld.");
        pthread_mutex_unlock(&g_dex_mu);
        return 0u;
    }
    word = g_dex_req_word;
    g_dex_req_word = 0u;
    pthread_mutex_unlock(&g_dex_mu);
    return word;
}

void host_dex_index_update(const PokebwDexIndex *idx)
{
    if (idx == NULL) {
        return;
    }
    pthread_mutex_lock(&g_dex_mu);
    g_dex_index = *idx;
    if (g_dex_index.valid != 0u) {
        g_dex_status[0] = '\0';
    }
    pthread_mutex_unlock(&g_dex_mu);
}

const PokebwDexIndex *host_dex_index_get(void)
{
    return &g_dex_index;
}

void host_dex_detail_update(const PokebwDexDetail *detail)
{
    if (detail == NULL) {
        return;
    }
    pthread_mutex_lock(&g_dex_mu);
    g_dex_detail = *detail;
    g_dex_detail_gen++;
    if (g_dex_detail.valid != 0u) {
        g_dex_status[0] = '\0';
    }
    pthread_mutex_unlock(&g_dex_mu);
}

const PokebwDexDetail *host_dex_detail_get(void)
{
    return &g_dex_detail;
}

uint32_t host_dex_detail_gen(void)
{
    uint32_t g;
    pthread_mutex_lock(&g_dex_mu);
    g = g_dex_detail_gen;
    pthread_mutex_unlock(&g_dex_mu);
    return g;
}

int host_dex_detail_copy(PokebwDexDetail *out, uint32_t *out_gen)
{
    int ok = 0;
    if (out == NULL) {
        return 0;
    }
    pthread_mutex_lock(&g_dex_mu);
    if (g_dex_detail.valid != 0u) {
        *out = g_dex_detail;
        ok = 1;
    }
    if (out_gen != NULL) {
        *out_gen = g_dex_detail_gen;
    }
    pthread_mutex_unlock(&g_dex_mu);
    return ok;
}

void host_dex_icons_update(const PokebwDexIconAtlas *atlas)
{
    if (atlas == NULL) {
        return;
    }
    pthread_mutex_lock(&g_dex_mu);
    if (g_dex_icons == NULL) {
        g_dex_icons = (PokebwDexIconAtlas *)malloc(sizeof(*g_dex_icons));
    }
    if (g_dex_icons != NULL) {
        *g_dex_icons = *atlas;
        g_dex_icons_gen++;
    }
    pthread_mutex_unlock(&g_dex_mu);
}

uint32_t host_dex_icons_gen(void)
{
    uint32_t g;
    pthread_mutex_lock(&g_dex_mu);
    g = g_dex_icons_gen;
    pthread_mutex_unlock(&g_dex_mu);
    return g;
}

int host_dex_icons_copy(PokebwDexIconAtlas *out, uint32_t *out_gen)
{
    int ok = 0;
    if (out == NULL) {
        return 0;
    }
    pthread_mutex_lock(&g_dex_mu);
    if (g_dex_icons != NULL && g_dex_icons->valid != 0u) {
        *out = *g_dex_icons;
        ok = 1;
    }
    if (out_gen != NULL) {
        *out_gen = g_dex_icons_gen;
    }
    pthread_mutex_unlock(&g_dex_mu);
    return ok;
}

const char *host_dex_status(void)
{
    return g_dex_status;
}

void host_map_request_submit(int force_full, unsigned long long now_ms)
{
    unsigned mode = force_full ? 2u : 1u;

    g_map_req_ms = now_ms;
    if (mode > g_map_req_mode) {
        g_map_req_mode = mode;
    }
}

unsigned host_map_request_poll(unsigned long long now_ms)
{
    unsigned mode;

    if (g_map_req_mode == 0u) {
        return 0u;
    }
    if (now_ms > g_map_req_ms && (now_ms - g_map_req_ms) > 5000ull) {
        g_map_req_mode = 0u;
        return 0u;
    }
    mode = g_map_req_mode;
    g_map_req_mode = 0u;
    return mode;
}

void host_map_update(const PokebwMapSnapshot *snap)
{
    if (snap == NULL) {
        return;
    }
    g_map_snap = *snap;
}

const PokebwMapSnapshot *host_map_get(void)
{
    return &g_map_snap;
}

void host_map_tex_update(const PokebwMapTexMeta *meta, const uint8_t *rgba, uint32_t rgba_size)
{
    if (meta == NULL || rgba == NULL || rgba_size != POKEBW_MAP_TEX_BYTES) {
        return;
    }
    pthread_mutex_lock(&g_map_tex_mu);
    if (g_map_tex_rgba == NULL) {
        g_map_tex_rgba = (uint8_t *)malloc((size_t)POKEBW_MAP_TEX_BYTES);
    }
    if (g_map_tex_rgba != NULL) {
        memcpy(g_map_tex_rgba, rgba, (size_t)POKEBW_MAP_TEX_BYTES);
        g_map_tex_meta = *meta;
        g_map_tex_gen++;
    }
    pthread_mutex_unlock(&g_map_tex_mu);
}

uint32_t host_map_tex_gen(void)
{
    uint32_t gen;
    pthread_mutex_lock(&g_map_tex_mu);
    gen = g_map_tex_gen;
    pthread_mutex_unlock(&g_map_tex_mu);
    return gen;
}

int host_map_tex_copy(PokebwMapTexMeta *out_meta, uint8_t *out_rgba, uint32_t out_cap, uint32_t *out_gen)
{
    int ok = 0;
    if (out_meta == NULL || out_rgba == NULL || out_cap < POKEBW_MAP_TEX_BYTES) {
        return 0;
    }
    pthread_mutex_lock(&g_map_tex_mu);
    if (g_map_tex_rgba != NULL && g_map_tex_meta.valid != 0u) {
        *out_meta = g_map_tex_meta;
        memcpy(out_rgba, g_map_tex_rgba, (size_t)POKEBW_MAP_TEX_BYTES);
        ok = 1;
    }
    if (out_gen != NULL) {
        *out_gen = g_map_tex_gen;
    }
    pthread_mutex_unlock(&g_map_tex_mu);
    return ok;
}

static int cmp_pack_name(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

const char *host_player_packs_dir(void)
{
    const char *eff = host_settings_effective_save_dir();
    size_t len = strlen(eff);
    if (len > 0 && (eff[len - 1] == '/' || eff[len - 1] == '\\')) {
        snprintf(g_player_packs_dir, sizeof(g_player_packs_dir), "%splayer_sprites", eff);
    } else {
        snprintf(g_player_packs_dir, sizeof(g_player_packs_dir), "%s/player_sprites", eff);
    }
    return g_player_packs_dir;
}

void host_player_packs_refresh(void)
{
    const char *dir = host_player_packs_dir();
    g_user_pack_count = 0;
    g_user_packs_scanned = 1;
    make_dir_if_needed(host_settings_effective_save_dir());
    make_dir_if_needed(dir);

#if !defined(_WIN32)
    DIR *dp = opendir(dir);
    if (dp != NULL) {
        struct dirent *de;
        while ((de = readdir(dp)) != NULL && g_user_pack_count < 32) {
            const char *name = de->d_name;
            char full[1200];
            struct stat st;
            size_t nlen;
            int is_bwpp = 0;

            if (name[0] == '.') {
                continue;
            }
            if (strcmp(name, "vanilla") == 0 || strcmp(name, "custom") == 0 ||
                strcmp(name, "custom_v2") == 0) {
                continue;
            }
            snprintf(full, sizeof(full), "%s/%s", dir, name);
            if (stat(full, &st) != 0) {
                continue;
            }
            nlen = strlen(name);
            if (nlen > 5 && strcmp(name + nlen - 5, ".bwpp") == 0 && S_ISREG(st.st_mode)) {
                is_bwpp = 1;
            }
            if (!S_ISDIR(st.st_mode) && !is_bwpp) {
                continue;
            }
            snprintf(g_user_packs[g_user_pack_count], sizeof(g_user_packs[0]), "%s", name);
            g_user_pack_count++;
        }
        closedir(dp);
    }
#endif
    if (g_user_pack_count > 1) {
        qsort(g_user_packs, (size_t)g_user_pack_count, sizeof(g_user_packs[0]), cmp_pack_name);
    }
}

int host_player_packs_count(void)
{
    if (!g_user_packs_scanned) {
        host_player_packs_refresh();
    }
    return g_user_pack_count;
}

const char *host_player_packs_name(int index)
{
    if (!g_user_packs_scanned) {
        host_player_packs_refresh();
    }
    if (index < 0 || index >= g_user_pack_count) {
        return "";
    }
    return g_user_packs[index];
}

int host_player_pack_active_path(char *out, unsigned n)
{
    const PokebwSettings *s = host_settings_get();
    if (out != NULL && n > 0) {
        out[0] = '\0';
    }
    if (s->player_sprite_pack[0] == '\0' || strcmp(s->player_sprite_pack, "vanilla") == 0) {
        return 0;
    }
    if (strcmp(s->player_sprite_pack, "custom") == 0) {
        if (out != NULL && n > 0) {
            if (g_profile_dir[0] != '\0') {
                snprintf(out, n, "%s/pokebw_player_sprites.bwpp", g_profile_dir);
            } else {
                snprintf(out, n, "pokebw_player_sprites.bwpp");
            }
        }
        return 1;
    }
    if (strcmp(s->player_sprite_pack, "custom_v2") == 0) {
        if (out != NULL && n > 0) {
            if (g_profile_dir[0] != '\0') {
                snprintf(out, n, "%s/pokebw_player_sprites_v2.bwpp", g_profile_dir);
            } else {
                snprintf(out, n, "pokebw_player_sprites_v2.bwpp");
            }
        }
        return 2;
    }
    if (out != NULL && n > 0) {
        snprintf(out, n, "%s/%s", host_player_packs_dir(), s->player_sprite_pack);
    }
    return 3;
}

void host_player_pack_bump_gen(void)
{
    g_player_pack_gen++;
}

void host_player_pack_set(const char *name)
{
    PokebwSettings *s = host_settings_get();
    if (name == NULL || name[0] == '\0' || strcmp(name, "vanilla") == 0) {
        s->player_sprite_pack[0] = '\0';
    } else {
        snprintf(s->player_sprite_pack, sizeof(s->player_sprite_pack), "%s", name);
    }
    (void)host_settings_save();
    host_player_pack_bump_gen();
}

const char *host_player_pack_import_status(void)
{
    return g_player_pack_import_status;
}

void host_player_pack_import_set_status(const char *msg)
{
    snprintf(g_player_pack_import_status, sizeof(g_player_pack_import_status), "%s", msg != NULL ? msg : "");
}

int host_player_pack_import_busy(void)
{
    return g_player_pack_import_busy;
}

void host_player_pack_import_set_busy(int busy)
{
    g_player_pack_import_busy = busy ? 1 : 0;
}

const char *host_ow_packs_dir(void)
{
    const char *eff = host_settings_effective_save_dir();
    size_t len = strlen(eff);
    if (len > 0 && (eff[len - 1] == '/' || eff[len - 1] == '\\')) {
        snprintf(g_ow_packs_dir, sizeof(g_ow_packs_dir), "%sow_sprites", eff);
    } else {
        snprintf(g_ow_packs_dir, sizeof(g_ow_packs_dir), "%s/ow_sprites", eff);
    }
    return g_ow_packs_dir;
}

void host_ow_packs_refresh(void)
{
    const char *dir = host_ow_packs_dir();
    g_ow_user_pack_count = 0;
    g_ow_user_packs_scanned = 1;
    make_dir_if_needed(host_settings_effective_save_dir());
    make_dir_if_needed(dir);

#if !defined(_WIN32)
    DIR *dp = opendir(dir);
    if (dp != NULL) {
        struct dirent *de;
        while ((de = readdir(dp)) != NULL && g_ow_user_pack_count < 32) {
            const char *name = de->d_name;
            char full[1200];
            struct stat st;
            size_t nlen;

            if (name[0] == '.') {
                continue;
            }
            if (strcmp(name, "hgss") == 0 || strcmp(name, "pmd") == 0 ||
                strcmp(name, "gen8") == 0 || strcmp(name, "rom_icons") == 0) {
                continue;
            }
            snprintf(full, sizeof(full), "%s/%s", dir, name);
            if (stat(full, &st) != 0) {
                continue;
            }
            nlen = strlen(name);
            if (nlen <= 5 || strcmp(name + nlen - 5, ".bwsp") != 0 || !S_ISREG(st.st_mode)) {
                continue;
            }
            snprintf(g_ow_user_packs[g_ow_user_pack_count], sizeof(g_ow_user_packs[0]), "%s", name);
            g_ow_user_pack_count++;
        }
        closedir(dp);
    }
#endif
    if (g_ow_user_pack_count > 1) {
        qsort(g_ow_user_packs, (size_t)g_ow_user_pack_count, sizeof(g_ow_user_packs[0]), cmp_pack_name);
    }
}

int host_ow_packs_count(void)
{
    if (!g_ow_user_packs_scanned) {
        host_ow_packs_refresh();
    }
    return g_ow_user_pack_count;
}

const char *host_ow_packs_name(int index)
{
    if (!g_ow_user_packs_scanned) {
        host_ow_packs_refresh();
    }
    if (index < 0 || index >= g_ow_user_pack_count) {
        return "";
    }
    return g_ow_user_packs[index];
}

int host_ow_pack_active_path(char *out, unsigned n)
{
    const PokebwSettings *s = host_settings_get();
    const char *bundled_name = NULL;
    int kind;

    if (out != NULL && n > 0) {
        out[0] = '\0';
    }
    if (s->ow_sprite_pack[0] == '\0' || strcmp(s->ow_sprite_pack, "hgss") == 0) {
        kind = 0;
        bundled_name = "pokebw_ow_sprites.bwsp";
    } else if (strcmp(s->ow_sprite_pack, "pmd") == 0) {
        kind = 1;
        bundled_name = "pokebw_ow_sprites_pmd.bwsp";
    } else if (strcmp(s->ow_sprite_pack, "gen8") == 0) {
        kind = 2;
        bundled_name = "pokebw_ow_sprites_gen8.bwsp";
    } else if (strcmp(s->ow_sprite_pack, "rom_icons") == 0) {
        return 3;
    } else {
        if (out != NULL && n > 0) {
            snprintf(out, n, "%s/%s", host_ow_packs_dir(), s->ow_sprite_pack);
        }
        return 4;
    }

    if (out != NULL && n > 0 && bundled_name != NULL) {
        if (g_profile_dir[0] != '\0') {
            snprintf(out, n, "%s/%s", g_profile_dir, bundled_name);
        } else {
            snprintf(out, n, "%s", bundled_name);
        }
    }
    return kind;
}

void host_ow_pack_bump_gen(void)
{
    g_ow_pack_gen++;
}

void host_ow_pack_set(const char *name)
{
    PokebwSettings *s = host_settings_get();
    if (name == NULL || name[0] == '\0' || strcmp(name, "hgss") == 0) {
        snprintf(s->ow_sprite_pack, sizeof(s->ow_sprite_pack), "hgss");
    } else {
        snprintf(s->ow_sprite_pack, sizeof(s->ow_sprite_pack), "%s", name);
    }
    (void)host_settings_save();
    host_ow_pack_bump_gen();
}

static uint16_t bwsp_rd16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t bwsp_rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void bwsp_wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static int flip_btx0_up_down_frames(uint8_t *btx, uint32_t btx_size, uint8_t mdl_size)
{
    uint32_t file_size, sec_off, tex0_avail, td_off, td_avail, ofs_entries, ofs_tex;
    uint16_t tex_ofs, params;
    uint32_t fmt, s_code, t_code, tex_w, tex_h, cell_h, pair_bytes;
    uint8_t *tex0;
    const uint8_t *td;
    uint8_t *texels;
    uint8_t *tmp;

    if (btx == NULL || btx_size < 0x54u ||
        btx[0] != 'B' || btx[1] != 'T' || btx[2] != 'X' || btx[3] != '0') {
        return 0;
    }
    file_size = bwsp_rd32(btx + 0x08u);
    if (file_size < 0x54u || file_size > btx_size) {
        file_size = btx_size;
    }
    sec_off = bwsp_rd32(btx + 0x10u);
    if (sec_off < 0x10u || sec_off + 0x3Cu > file_size) {
        return 0;
    }
    tex0 = btx + sec_off;
    tex0_avail = file_size - sec_off;
    if (tex0[0] != 'T' || tex0[1] != 'E' || tex0[2] != 'X' || tex0[3] != '0') {
        return 0;
    }
    td_off = bwsp_rd16(tex0 + 0x0Eu);
    ofs_tex = bwsp_rd32(tex0 + 0x14u);
    if (td_off < 0x3Cu || td_off + 24u > tex0_avail || ofs_tex > tex0_avail) {
        return 0;
    }
    td = tex0 + td_off;
    td_avail = tex0_avail - td_off;
    ofs_entries = bwsp_rd16(td + 6u);
    if (ofs_entries < 8u || ofs_entries + 8u > td_avail) {
        return 0;
    }
    tex_ofs = bwsp_rd16(td + ofs_entries + 4u);
    params = bwsp_rd16(td + ofs_entries + 6u);
    fmt = (params >> 10) & 7u;
    if (fmt != 3u) {
        return 0;
    }
    s_code = (params >> 4) & 7u;
    t_code = (params >> 7) & 7u;
    tex_w = 8u << s_code;
    tex_h = 8u << t_code;
    cell_h = (mdl_size == 1u) ? 16u : ((mdl_size == 2u) ? 64u : 32u);
    if (tex_h < cell_h * 4u) {
        return 0;
    }
    if ((uint64_t)ofs_tex + ((uint64_t)tex_ofs << 3) + ((uint64_t)tex_w * tex_h) / 2u > tex0_avail) {
        return 0;
    }

    pair_bytes = 2u * cell_h * (tex_w / 2u);
    if (pair_bytes == 0u) {
        return 0;
    }
    texels = tex0 + ofs_tex + ((uint32_t)tex_ofs << 3);
    tmp = (uint8_t *)malloc(pair_bytes);
    if (tmp == NULL) {
        return 0;
    }
    memcpy(tmp, texels, pair_bytes);
    memcpy(texels, texels + pair_bytes, pair_bytes);
    memcpy(texels + pair_bytes, tmp, pair_bytes);
    free(tmp);
    return 1;
}

int host_ow_pack_flip_ud_active(void)
{
    char path[1152];
    char tmp_path[1160];
    int kind = host_ow_pack_active_path(path, (unsigned)sizeof(path));
    FILE *f;
    long sz;
    uint8_t *buf;
    uint32_t count, i, flipped = 0u;
    const char *base;
    uint16_t flags;

    if (kind != 4 || path[0] == '\0') {
        host_ow_pack_import_set_status("ERR:Select a custom imported .bwsp pack to swap Up/Down.");
        return -1;
    }
    f = fopen(path, "rb");
    if (f == NULL) {
        host_ow_pack_import_set_status("ERR:Could not open active .bwsp pack.");
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 16L ||
        sz > (64L * 1024L * 1024L) || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        host_ow_pack_import_set_status("ERR:Invalid or oversized .bwsp pack file.");
        return -1;
    }
    buf = (uint8_t *)malloc((size_t)sz);
    if (buf == NULL) {
        fclose(f);
        host_ow_pack_import_set_status("ERR:Out of memory reading .bwsp pack.");
        return -1;
    }
    if (fread(buf, 1u, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        host_ow_pack_import_set_status("ERR:Failed to read .bwsp pack bytes.");
        return -1;
    }
    fclose(f);

    if (buf[0] != 'B' || buf[1] != 'W' || buf[2] != 'S' || buf[3] != 'P' ||
        bwsp_rd16(buf + 4u) != 1u) {
        free(buf);
        host_ow_pack_import_set_status("ERR:Unrecognized BWSP pack header.");
        return -1;
    }
    count = bwsp_rd32(buf + 8u);
    if (16ull + (uint64_t)count * 20ull > (uint64_t)sz) {
        free(buf);
        host_ow_pack_import_set_status("ERR:Truncated BWSP entry table.");
        return -1;
    }

    for (i = 0u; i < count; i++) {
        const uint8_t *ent = buf + 16u + i * 20u;
        uint8_t mdl_size = ent[4];
        uint32_t doff = bwsp_rd32(ent + 12u);
        uint32_t dsize = bwsp_rd32(ent + 16u);
        if (dsize == 0u || (uint64_t)doff + (uint64_t)dsize > (uint64_t)sz) {
            continue;
        }
        if (flip_btx0_up_down_frames(buf + doff, dsize, mdl_size)) {
            flipped++;
        }
    }

    flags = bwsp_rd16(buf + 6u);
    bwsp_wr16(buf + 6u, (uint16_t)(flags ^ 0x0001u));

    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    f = fopen(tmp_path, "wb");
    if (f == NULL || fwrite(buf, 1u, (size_t)sz, f) != (size_t)sz ||
        fflush(f) != 0 || fclose(f) != 0) {
        if (f != NULL) fclose(f);
        remove(tmp_path);
        /* Direct overwrite fallback */
        f = fopen(path, "wb");
        if (f == NULL || fwrite(buf, 1u, (size_t)sz, f) != (size_t)sz ||
            fflush(f) != 0 || fclose(f) != 0) {
            if (f != NULL) fclose(f);
            free(buf);
            host_ow_pack_import_set_status("ERR:Could not write updated .bwsp pack.");
            return -1;
        }
    } else {
        (void)remove(path);
        if (rename(tmp_path, path) != 0) {
            remove(tmp_path);
            f = fopen(path, "wb");
            if (f == NULL || fwrite(buf, 1u, (size_t)sz, f) != (size_t)sz ||
                fflush(f) != 0 || fclose(f) != 0) {
                if (f != NULL) fclose(f);
                free(buf);
                host_ow_pack_import_set_status("ERR:Could not finalize updated .bwsp pack.");
                return -1;
            }
        }
    }
    free(buf);
    host_ow_pack_bump_gen();

    base = strrchr(path, '/');
    base = (base != NULL) ? (base + 1) : path;
    {
        char msg[256];
        snprintf(msg, sizeof(msg), "Swapped Up/Down frames in %s (%u sprites)",
                 base, (unsigned)flipped);
        host_ow_pack_import_set_status(msg);
    }
    return 0;
}

const char *host_ow_pack_import_status(void)
{
    return g_ow_import_status;
}

void host_ow_pack_import_set_status(const char *msg)
{
    snprintf(g_ow_import_status, sizeof(g_ow_import_status), "%s", msg != NULL ? msg : "");
}

int host_ow_pack_import_busy(void)
{
    return g_ow_import_busy;
}

void host_ow_pack_import_set_busy(int busy)
{
    g_ow_import_busy = busy ? 1 : 0;
}
