/*
 * sdk/pokebw_map_state.h -- Fixed-layout, pointer-free ABI shared between
 * the wasm32 area item map collector (sdk/pokebw_area_map.c) and the 64-bit
 * native host overlay (host/pokebw_settings.c + host/imgui_overlay.cpp).
 */

#ifndef POKEBW_MAP_STATE_H
#define POKEBW_MAP_STATE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POKEBW_MAP_MAX_W        64
#define POKEBW_MAP_MAX_H        64
#define POKEBW_MAP_MAX_ITEMS    64
#define POKEBW_MAP_MAX_WARPS    32
#define POKEBW_MAP_MAX_ENTITIES 48

/*
 * Each cell in PokebwMapSnapshot.tiles[] packs:
 *   low nibble  (bits 0..3): POKEBW_TILE_* terrain kind (0..15)
 *   high nibble (bits 4..7): relative 3D elevation (0..15, 8 == player height)
 */
#define POKEBW_TILE_TYPE(v)    ((uint8_t)((v) & 0x0Fu))
#define POKEBW_TILE_ELEV(v)    ((uint8_t)(((v) >> 4) & 0x0Fu))
#define POKEBW_TILE_PACK(t, e) ((uint8_t)((((e) & 0x0Fu) << 4) | ((t) & 0x0Fu)))

enum {
    POKEBW_TILE_VOID       = 0,
    POKEBW_TILE_BLOCKED    = 1,
    POKEBW_TILE_WALKABLE   = 2,
    POKEBW_TILE_GRASS      = 3,
    POKEBW_TILE_DARK_GRASS = 4,
    POKEBW_TILE_WATER      = 5,
    POKEBW_TILE_SAND       = 6,
    POKEBW_TILE_SNOW_ICE   = 7,
    POKEBW_TILE_LEDGE_N    = 8,
    POKEBW_TILE_LEDGE_S    = 9,
    POKEBW_TILE_LEDGE_W    = 10,
    POKEBW_TILE_LEDGE_E    = 11,
    POKEBW_TILE_WATERFALL  = 12,
    POKEBW_TILE_PUDDLE     = 13,
    POKEBW_TILE_COUNTER    = 14
};

enum {
    POKEBW_ITEM_BALL         = 0, /* Visible Poké Ball on map (eventId 7000..7999) */
    POKEBW_ITEM_HIDDEN       = 1, /* Hidden Dowsing Machine item (bgEvent type 2 / table) */
    POKEBW_ITEM_HIDDEN_DAILY = 2  /* Hidden Dowsing Machine item with daily respawn */
};

enum {
    POKEBW_WARP_ROUTE  = 0, /* Outdoor road / route / city boundary */
    POKEBW_WARP_DOOR   = 1, /* Building doorway / gatehouse */
    POKEBW_WARP_CAVE   = 2, /* Cave / tunnel / dungeon entrance */
    POKEBW_WARP_CENTER = 3  /* Pokémon Center / healing building */
};

enum {
    POKEBW_ENT_NPC              = 0,
    POKEBW_ENT_TRAINER_ACTIVE   = 1,
    POKEBW_ENT_TRAINER_DEFEATED = 2,
    POKEBW_ENT_WILD             = 3,
    POKEBW_ENT_WILD_SHINY       = 4,
    POKEBW_ENT_FOLLOWER         = 5,
    POKEBW_ENT_CUT_TREE         = 6,
    POKEBW_ENT_BOULDER          = 7
};

typedef struct {
    int16_t  gx;
    int16_t  gz;
    uint16_t item_id;
    uint16_t script_id;
    uint16_t flag_id;
    uint8_t  kind;      /* POKEBW_ITEM_* */
    uint8_t  collected; /* 1 if already picked up, 0 if still present */
    uint8_t  qty;       /* usually 1 */
    uint8_t  on_rail;   /* 1 if resolved from rail coordinates */
    uint16_t pad;
    char     name[28];
} PokebwMapItem;

typedef struct {
    int16_t  gx;
    int16_t  gz;
    uint8_t  size_x;
    uint8_t  size_z;
    uint16_t dest_zone;
    uint8_t  kind;      /* POKEBW_WARP_* */
    uint8_t  pad[3];
    char     dest_name[28];
} PokebwMapWarp;

typedef struct {
    int16_t  gx;
    int16_t  gz;
    uint8_t  sub_x;       /* 0..255 sub-tile x */
    uint8_t  sub_z;       /* 0..255 sub-tile z */
    uint8_t  kind;        /* POKEBW_ENT_* */
    uint8_t  dir;         /* 0=N, 1=S, 2=W, 3=E */
    uint8_t  sight_range; /* Trainer vision distance in tiles (0 if N/A) */
    uint8_t  level;
    uint16_t species;
    char     label[24];
} PokebwMapEntity;

typedef struct {
    uint32_t        valid;
    uint16_t        zone_id;
    int16_t         player_gx;
    int16_t         player_gz;
    uint8_t         player_dir; /* 0=N, 1=S, 2=W, 3=E */
    uint8_t         is_rail_map;
    int16_t         origin_x;
    int16_t         origin_z;
    uint8_t         grid_w;
    uint8_t         grid_h;
    uint8_t         item_count;
    uint8_t         uncollected_balls;
    uint8_t         uncollected_hidden;
    uint8_t         warp_count;
    uint8_t         player_sub_x;      /* 0..255 fractional tile offset x */
    uint8_t         player_sub_z;      /* 0..255 fractional tile offset z */
    uint8_t         entity_count;
    uint8_t         active_trainers;
    uint8_t         active_wilds;
    uint8_t         pad2;
    char            zone_name[48];
    uint8_t         tiles[POKEBW_MAP_MAX_W * POKEBW_MAP_MAX_H];
    PokebwMapItem   items[POKEBW_MAP_MAX_ITEMS];
    PokebwMapWarp   warps[POKEBW_MAP_MAX_WARPS];
    PokebwMapEntity entities[POKEBW_MAP_MAX_ENTITIES];
} PokebwMapSnapshot;

#define POKEBW_MAP_TEX_DIM   512u
#define POKEBW_MAP_TEX_BYTES (POKEBW_MAP_TEX_DIM * POKEBW_MAP_TEX_DIM * 4u)

typedef struct {
    uint32_t valid;
    uint16_t zone_id;
    uint16_t width;
    uint16_t height;
    uint8_t  grid_w;
    uint8_t  grid_h;
    int16_t  origin_x;
    int16_t  origin_z;
    uint8_t  is_outdoor;
    uint8_t  season;
    uint16_t pad;
} PokebwMapTexMeta;

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_MAP_STATE_H */
