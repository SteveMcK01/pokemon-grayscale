/*
 * sdk/pokebw_area_map.c -- Phase 4.9 / Cartography Overhead Area Item Map.
 *
 * Samples a 64x64 top-down terrain + quantized elevation map centered on the
 * player from ov021's FieldG3dMapper / MapAttr (with terrain cache reuse
 * across nearby steps), collects all overworld Item Balls (7000..7999), Hidden
 * Dowsing Machine items (bgEvent type 2 + HiddenItemTable daily check),
 * labeled zone warps/exits (grid and rail maps), and live entities
 * (Overworld Wilds, Following Pokémon, active/defeated Trainers, NPCs),
 * pushing PokebwMapSnapshot to the native host via bw_host_map_push().
 *
 * Linked into eidos_boot only (CMakeLists.txt).
 */

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bmap.h"
#include "dsmem.h"
#include "plat_thread.h"
#include "pokebw_area_map.h"
#include "pokebw_follower.h"
#include "pokebw_gear.h"
#include "pokebw_map_state.h"
#include "pokebw_settings_ids.h"
#include "pokebw_wild.h"

#if defined(__wasm__)
#include "wasm_host.h"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define POKEBW_MAP_WEAK __attribute__((weak))
#else
#define POKEBW_MAP_WEAK
#endif

typedef char pokebw_map_snap_size_check[
    sizeof(PokebwMapSnapshot) == 9996u ? 1 : -1];
typedef char pokebw_map_tex_meta_size_check[
    sizeof(PokebwMapTexMeta) == 20u ? 1 : -1];

#if defined(__wasm__)

#define TILE_FX                 0x10000
#define BW_SCRIPT_ARC           0x39u
#define BW_TEMP_HEAP            0x8015u
#define MSG_ITEM_BANK           54
#define MSG_SPECIES_BANK        70
#define MSG_PLACE_BANK          89
#define HIDDEN_ITEM_FLAG_BASE   900u
#define TRAINER_FLAG_BASE       1420u
#define WILD_OBJ_ID_MIN         0x00F6u
#define WILD_OBJ_ID_MAX         0x00FBu
#define FOLLOWER_OBJ_ID         0x00FDu

struct PokebwMapVecFx32 {
    int32_t x;
    int32_t y;
    int32_t z;
};

struct PokebwMapRailLoc {
    uint16_t railIndex;
    uint8_t  type;
    uint8_t  key;
    int16_t  widthGrid;
    uint16_t lineGrid;
};

struct PokebwMapHit {
    uint16_t kind;
    uint16_t index;
    uint16_t flags;
    uint16_t pad06;
    int32_t  attr;
    int32_t  height;
};

struct PokebwMapMmdlHdr {
    uint16_t objId;
    uint16_t objCode;
    uint16_t moveCode;
    uint16_t eventType;
    uint16_t eventFlag;
    uint16_t eventId;
    uint16_t dirHeader;
    uint16_t param0;
    uint16_t param1;
    uint16_t param2;
    int16_t  moveLimitX;
    int16_t  moveLimitZ;
    int32_t  posType;
    uint16_t pos[4];
};

struct PokebwMapBgEvent {
    uint16_t scriptId;
    uint16_t type;
    uint16_t dir;
    uint16_t posType;
    int32_t  word[3];
};

struct PokebwMapConnect {
    uint16_t zoneId;
    uint16_t exitId;
    uint8_t  exitDir;
    uint8_t  exitType;
    uint16_t posType;
    union {
        struct {
            int16_t  x;
            int16_t  y;
            int16_t  z;
            uint16_t sizeX;
            uint16_t sizeZ;
        } grid;
        struct {
            uint16_t railIndex;
            uint16_t lineGrid;
            int16_t  widthGrid;
            uint16_t lineSize;
            uint16_t widthSize;
            uint16_t flipMode;
        } rail;
    } area;
};

struct PokebwMapEventDataSys {
    uint32_t reserved00;
    void    *eventArc;
    void    *encountArc;
    void    *auxArc;
    uint16_t zoneId;
    uint16_t bgCount;
    uint16_t npcCount;
    uint16_t connectCount;
    uint16_t posCount;
    uint16_t pad1A;
    const struct PokebwMapBgEvent *bgEvents;
    const struct PokebwMapMmdlHdr *npcHeaders;
    const struct PokebwMapConnect *connects;
};

struct PokebwMapHiddenEntry {
    uint16_t flagIndex;
    uint8_t  isDowsable;
    uint8_t  respawns;
    uint16_t zoneId;
    uint16_t gridX;
    uint16_t gridZ;
};

typedef char pokebw_map_vec_check[sizeof(struct PokebwMapVecFx32) == 12u ? 1 : -1];
typedef char pokebw_map_rail_check[sizeof(struct PokebwMapRailLoc) == 8u ? 1 : -1];
typedef char pokebw_map_hit_check[sizeof(struct PokebwMapHit) == 16u ? 1 : -1];
typedef char pokebw_map_hdr_check[sizeof(struct PokebwMapMmdlHdr) == 0x24u ? 1 : -1];
typedef char pokebw_map_bg_check[sizeof(struct PokebwMapBgEvent) == 0x14u ? 1 : -1];
typedef char pokebw_map_conn_check[sizeof(struct PokebwMapConnect) == 0x14u ? 1 : -1];
typedef char pokebw_map_hid_check[sizeof(struct PokebwMapHiddenEntry) == 10u ? 1 : -1];
typedef char pokebw_map_eds_check[
    (sizeof(void *) != 4 || offsetof(struct PokebwMapEventDataSys, connects) == 0x24u) ? 1 : -1];

/* ARM9 symbols */
extern void    *GAMESYSTEM_GetGameData(const void *gameSystem) POKEBW_MAP_WEAK;
extern void    *GAME_DATA_GetEventData(const void *gd) POKEBW_MAP_WEAK;
extern void    *GAME_DATA_GetEventWork(const void *gd) POKEBW_MAP_WEAK;
extern void    *GAME_DATA_GetFieldWork(const void *gd) POKEBW_MAP_WEAK;
extern uint8_t  GAME_DATA_GetSeason(const void *gd) POKEBW_MAP_WEAK;
extern uint32_t ZONEDATA_CheckEventFlag(void *evWork, int32_t flagId) POKEBW_MAP_WEAK;
extern uint32_t ZONEDATA_GetPlaceNameId(uint32_t id) POKEBW_MAP_WEAK;
extern uint32_t ZONEDATA_IsRailMap(uint32_t id) POKEBW_MAP_WEAK;
extern uint32_t ARC_TOOL_GetMemberSize(uint32_t archiveID, uint32_t memberIdx) POKEBW_MAP_WEAK;
extern void    *ARC_TOOL_LoadMember(uint32_t archiveID, uint32_t memberIdx, uint16_t heapID) POKEBW_MAP_WEAK;
extern uint32_t GFL_HEAP_Free(void *ptr) POKEBW_MAP_WEAK;

struct PokebwMapRtcTime {
    uint32_t hour;
    uint32_t minute;
    uint32_t second;
};
extern void     GF_STANDARD_GetCachedTime(struct PokebwMapRtcTime *time) POKEBW_MAP_WEAK;
extern int      bw_battle_view_job_busy(void) POKEBW_MAP_WEAK;

/* ov010 symbols */
extern uint16_t ov010_HIDDEN_ITEM_GetFlag(uint16_t scriptId) POKEBW_MAP_WEAK;
extern uint16_t ov010_HIDDEN_ITEM_GetIndex(uint32_t scriptId) POKEBW_MAP_WEAK;
extern const struct PokebwMapHiddenEntry *ov010_HIDDEN_ITEM_GetTable(uint16_t *count) POKEBW_MAP_WEAK;
extern uint16_t ov010_SCRIPT_SYS_GetScriptFileId(
    uint32_t zoneId, uint32_t scriptId,
    uint16_t *outFileId, uint16_t *outTextBank, uint16_t *outTextMsgId) POKEBW_MAP_WEAK;
extern int      ov010_SCRIPT_SYS_IsZoneScriptId(uint16_t scriptId) POKEBW_MAP_WEAK;
extern int      ov010_FLDMMDL_SysSearchUseMmdl(const void *sys, void **out, uint32_t *iter) POKEBW_MAP_WEAK;
extern void    *ov010_FLDMMDL_SysSearchPlayer(void *sys) POKEBW_MAP_WEAK;
extern uint16_t ov010_FLDMMDL_GetObjId(void *mmdl) POKEBW_MAP_WEAK;
extern uint16_t ov010_FLDMMDL_GetObjCode(void *mmdl) POKEBW_MAP_WEAK;
extern int      ov010_FLDMMDL_IsMovedPosObjCode(uint16_t objCode) POKEBW_MAP_WEAK;
extern uint32_t ov010_FLDMMDL_GetEventId(void *mmdl) POKEBW_MAP_WEAK;
extern uint16_t ov010_FLDMMDL_GetDirDisp(void *mmdl) POKEBW_MAP_WEAK;
extern int      ov010_FLDMMDL_GetParam(void *mmdl, int no) POKEBW_MAP_WEAK;
extern void     ov010_FLDMMDL_GetPos(const void *mmdl, struct PokebwMapVecFx32 *out) POKEBW_MAP_WEAK;
extern int      ov010_FLDMMDL_CheckStatusBitVanish(void *mmdl) POKEBW_MAP_WEAK;

/* ov021 symbols */
extern uint16_t ov021_FIELDMAP_GetZoneId(void *fieldMap) POKEBW_MAP_WEAK;
extern void    *ov021_FIELDMAP_GetFieldPlayer(void *fieldMap) POKEBW_MAP_WEAK;
extern int      ov021_FIELDMAP_IsFieldPlayerCreated(void *fieldMap) POKEBW_MAP_WEAK;
extern void    *ov021_FIELDMAP_GetG3dMapper(void *fieldMap) POKEBW_MAP_WEAK;
extern void    *ov021_FIELDMAP_GetNogridMapper(void *fieldMap) POKEBW_MAP_WEAK;
extern void    *ov021_FIELDMAP_GetMmdlSys(void *fieldMap) POKEBW_MAP_WEAK;
extern void     ov021_FIELD_PLAYER_GetPos(void *player, struct PokebwMapVecFx32 *out) POKEBW_MAP_WEAK;
extern uint16_t ov021_FIELD_PLAYER_GetDirDisp(void *player) POKEBW_MAP_WEAK;
extern int      ov021_FIELD_G3D_MAPPER_QueryNearestHit(
    void *mapper, const struct PokebwMapVecFx32 *pos, struct PokebwMapHit *outHit) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsPresent(uint32_t attr) POKEBW_MAP_WEAK;
extern uint16_t ov021_MAP_ATTR_GetFlags(uint32_t attr) POKEBW_MAP_WEAK;
extern uint16_t ov021_MAP_ATTR_GetTerrainId(uint32_t attr) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsAnyDoubleGrass(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsAnySingleGrass(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsAnySand(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsSnowTile(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsIce(int terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsWaterfall(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsPuddle(int terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsMud(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsCounter(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsLedgeNorth(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsLedgeSouth(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsLedgeEast(uint16_t terrainId) POKEBW_MAP_WEAK;
extern int      ov021_MAP_ATTR_IsLedgeWest(uint16_t terrainId) POKEBW_MAP_WEAK;
extern void    *ov021_FIELD_NOGRID_MAPPER_GetRailMan(void *mapper) POKEBW_MAP_WEAK;
extern void     ov021_FIELD_NOGRID_MAPPER_CalcZoneRailLocation(
    void *mapper, uint32_t zoneId, uint16_t railIndex, uint16_t lineGrid, uint16_t widthPos,
    struct PokebwMapRailLoc *outLoc, uint16_t heapId) POKEBW_MAP_WEAK;
extern void     ov021_FIELD_RAIL_GetLocationPos(
    void *railMan, struct PokebwMapRailLoc *loc, struct PokebwMapVecFx32 *outPos) POKEBW_MAP_WEAK;
extern int      ov021_EVENT_TRAINER_EYE_GetSightType(void *mmdl) POKEBW_MAP_WEAK;
extern int      ov021_EVENT_TRAINER_EYE_IsTrainerDefeated(void *fieldMap, void *mmdl) POKEBW_MAP_WEAK;

/* Operand byte lengths for field script opcodes 0..608 (tools/assets/scripts.py). */
static const uint8_t k_field_op_width[609] = {
      0,   0,   0,   2,   4,   0,   2,   2,   2,   2,   2,   0,   0,   0,   0,   0,
      2,   2,   4,   4,   0,   4,   0,   0,   0,   4,   4,   6,  10,   0,   4,   5,
      5,   2,   2,   2,   2,   4,   4,   4,   4,   4,   4,   4,   4,   4,   0,   0,
      0,   0,   0,   2,   4,   4,   0,   2,   3,   0,   8,   2,  10,   8,   0,   0,
      4,   0,   0,   4,   0,   4,   0,   2,  12,  12,   3,   0,   1,   3,   6,   3,
      2,   2,   2,   2,   2,   2,   2,   3,   3,   2,   2,   2,   4,   2,   2,   2,
      2,   3,   3,   2,   6,   0,   4,   6,   4,  12,   4,   2,   2,  10,   2,   4,
     10,   6,   8,   4,   0,   2,   8,   0,   2,   6,   2,   8,   6,   8,   2,   4,
      2,   0,   4,   2,   2,   6,   8,   6,   6, 255,   4,   2,   0,   2,   0, 255,
    255, 255,   4,   4,   8,   2,   2,   4,   2, 255, 255,   4, 255, 255,   0,   2
};

static PokebwMapSnapshot g_map_snap;
static uint16_t g_cached_zone = 0xFFFFu;
static int16_t  g_cached_origin_x = 0;
static int16_t  g_cached_origin_z = 0;
static int32_t  g_cached_ref_y = 0;
static int      g_cached_valid = 0;
static uint8_t  g_cached_tiles[POKEBW_MAP_MAX_W * POKEBW_MAP_MAX_H];

static uint16_t rd16_le(const uint8_t *p)
{
    uint16_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static uint32_t rd32_le(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static int map_gptr_ok(uintptr_t a)
{
    return a != 0u && bw_ds_game_ptr((const void *)a) && (a & 3u) == 0u;
}

static uint16_t ptr_rd16(uintptr_t base, uint32_t off)
{
    return rd16_le((const uint8_t *)(base + off));
}

static uint32_t ptr_rd32(uintptr_t base, uint32_t off)
{
    return rd32_le((const uint8_t *)(base + off));
}

typedef struct {
    uint16_t zone_id;
    int16_t  origin_x;
    int16_t  origin_z;
    int16_t  center_gx;
    int16_t  center_gz;
    int      season;
    int      hour;
    int      minute;
    float    px;
    float    py;
    float    pz;
    int      has_fmat;
    BmapFieldMatrix fmat;
    BwThread *thread;
    volatile int done;
    int      ok;
    int      is_outdoor;
    PokebwMapTexMeta meta;
    uint8_t *rgba;
} MapTexJob;

static MapTexJob *g_tex_job = NULL;
static int        g_baked_valid = 0;
static uint16_t   g_baked_zone = 0xFFFFu;
static int        g_baked_season = -1;
static int16_t    g_baked_cx = 0;
static int16_t    g_baked_cz = 0;
static float      g_baked_py = 0.0f;
static int        g_baked_is_outdoor = 1;

static int wrap_tex_coord(float u, int dim, unsigned char rep, unsigned char flip)
{
    int iu;
    if (dim <= 1) {
        return 0;
    }
    if (!rep) {
        if (u < 0.0f) u = 0.0f;
        if (u >= 1.0f) u = 0.999999f;
        iu = (int)(u * (float)dim);
    } else if (flip) {
        int ip = (int)floorf(u);
        float frac = u - (float)ip;
        if (ip & 1) {
            frac = 1.0f - frac;
        }
        iu = (int)(frac * (float)dim);
    } else {
        float frac = u - floorf(u);
        iu = (int)(frac * (float)dim);
    }
    if (iu < 0) iu = 0;
    if (iu >= dim) iu = dim - 1;
    return iu;
}

static void map_tex_worker(void *arg)
{
    MapTexJob *job = (MapTexJob *)arg;
    BmapScene sc;
    int is_outdoor = 1;
    float *zbuf = NULL;
    uint8_t *rgba = NULL;
    const int dim = (int)POKEBW_MAP_TEX_DIM;
    const float x0 = (float)job->origin_x * 16.0f;
    const float z0 = (float)job->origin_z * 16.0f;
    const float scale = 0.5f; /* 512 px / (64 tiles * 16 map units) */
    size_t npx = (size_t)dim * (size_t)dim;

    memset(&sc, 0, sizeof(sc));
    if (bmap_build_minimap(&sc, (unsigned)job->zone_id, job->px, job->pz,
                           job->season, job->hour, job->minute, 576.0f,
                           job->has_fmat ? &job->fmat : NULL, &is_outdoor) != 0) {
        bmap_free(&sc);
        job->ok = 0;
        job->done = 1;
        return;
    }

    rgba = (uint8_t *)calloc(npx, 4u);
    zbuf = (float *)malloc(npx * sizeof(float));
    if (rgba == NULL || zbuf == NULL) {
        free(rgba);
        free(zbuf);
        bmap_free(&sc);
        job->ok = 0;
        job->done = 1;
        return;
    }
    for (size_t pi = 0u; pi < npx; pi++) {
        zbuf[pi] = -1.0e30f;
        /* Dark backdrop base so void edges blend cleanly with HUD frame */
        rgba[pi * 4u + 0u] = 14u;
        rgba[pi * 4u + 1u] = 20u;
        rgba[pi * 4u + 2u] = 18u;
        rgba[pi * 4u + 3u] = 255u;
    }

    float y_ceil = is_outdoor ? (job->py + 384.0f) : (job->py + 76.0f);

    for (int pass = 0; pass < 2; pass++) {
        for (unsigned di = 0u; di < sc.nd; di++) {
            const BmapDraw *dr = &sc.d[di];
            if ((dr->translucent != 0u) != (pass == 1)) {
                continue;
            }
            if (dr->count < 3u || dr->first + dr->count > sc.nv) {
                continue;
            }
            const BmapTexture *tex = (dr->tex >= 0 && (unsigned)dr->tex < sc.nt)
                                         ? &sc.t[dr->tex]
                                         : NULL;
            if (tex != NULL && (tex->rgba == NULL || tex->w <= 0 || tex->h <= 0)) {
                tex = NULL;
            }
            unsigned mat_alpha = dr->alpha;
            if (mat_alpha > 31u) mat_alpha = 31u;
            if (mat_alpha == 0u) {
                continue;
            }

            for (unsigned vi = 0u; vi + 2u < dr->count; vi += 3u) {
                const BmapVertex *bv[3] = {
                    &sc.v[dr->first + vi + 0u],
                    &sc.v[dr->first + vi + 1u],
                    &sc.v[dr->first + vi + 2u]
                };
                float sx[3], sy[3], wy[3], u[3], v[3];
                float rcol[3], gcol[3], bcol[3];
                float min_wy = 1.0e30f;

                for (int k = 0; k < 3; k++) {
                    float wx = bv[k]->x;
                    float yv = bv[k]->y;
                    float wz = bv[k]->z;
                    if (dr->billboard != 0u) {
                        /* Tilt vertical tree/grass billboards slightly northward so canopies are visible */
                        float dx = wx - dr->pivot[0];
                        float dy = yv - dr->pivot[1];
                        float dz = wz - dr->pivot[2];
                        wx = dr->pivot[0] + dx;
                        wz = dr->pivot[2] - dy * 0.65f + dz;
                        yv = dr->pivot[1] + dy * 0.85f;
                    }
                    if (yv < min_wy) {
                        min_wy = yv;
                    }
                    sx[k] = (wx - x0) * scale;
                    sy[k] = (wz - z0) * scale;
                    wy[k] = yv;
                    u[k] = bv[k]->u;
                    v[k] = bv[k]->v;
                    rcol[k] = (float)(92u + ((unsigned)bv[k]->r * 163u) / 255u) / 255.0f;
                    gcol[k] = (float)(92u + ((unsigned)bv[k]->g * 163u) / 255u) / 255.0f;
                    bcol[k] = (float)(92u + ((unsigned)bv[k]->b * 163u) / 255u) / 255.0f;
                }
                if (min_wy > y_ceil) {
                    continue;
                }

                float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
                if (fabsf(area) < 1.0e-4f) {
                    continue;
                }
                if (area < 0.0f) {
                    float tf;
                    tf = sx[1]; sx[1] = sx[2]; sx[2] = tf;
                    tf = sy[1]; sy[1] = sy[2]; sy[2] = tf;
                    tf = wy[1]; wy[1] = wy[2]; wy[2] = tf;
                    tf = u[1];  u[1]  = u[2];  u[2]  = tf;
                    tf = v[1];  v[1]  = v[2];  v[2]  = tf;
                    tf = rcol[1]; rcol[1] = rcol[2]; rcol[2] = tf;
                    tf = gcol[1]; gcol[1] = gcol[2]; gcol[2] = tf;
                    tf = bcol[1]; bcol[1] = bcol[2]; bcol[2] = tf;
                    area = -area;
                }

                float fmin_x = fminf(sx[0], fminf(sx[1], sx[2]));
                float fmax_x = fmaxf(sx[0], fmaxf(sx[1], sx[2]));
                float fmin_y = fminf(sy[0], fminf(sy[1], sy[2]));
                float fmax_y = fmaxf(sy[0], fmaxf(sy[1], sy[2]));
                if (fmax_x < 0.0f || fmin_x >= (float)dim || fmax_y < 0.0f || fmin_y >= (float)dim) {
                    continue;
                }

                int min_px = (int)floorf(fmin_x);
                int max_px = (int)floorf(fmax_x);
                int min_py = (int)floorf(fmin_y);
                int max_py = (int)floorf(fmax_y);
                if (min_px < 0) min_px = 0;
                if (max_px >= dim) max_px = dim - 1;
                if (min_py < 0) min_py = 0;
                if (max_py >= dim) max_py = dim - 1;

                float inv_area = 1.0f / area;

                for (int py = min_py; py <= max_py; py++) {
                    float pyf = (float)py + 0.5f;
                    for (int px = min_px; px <= max_px; px++) {
                        float pxf = (float)px + 0.5f;
                        float w0 = ((sx[1] - pxf) * (sy[2] - pyf) - (sx[2] - pxf) * (sy[1] - pyf)) * inv_area;
                        if (w0 < -1.0e-4f) continue;
                        float w1 = ((sx[2] - pxf) * (sy[0] - pyf) - (sx[0] - pxf) * (sy[2] - pyf)) * inv_area;
                        if (w1 < -1.0e-4f) continue;
                        float w2 = ((sx[0] - pxf) * (sy[1] - pyf) - (sx[1] - pxf) * (sy[0] - pyf)) * inv_area;
                        if (w2 < -1.0e-4f) continue;

                        float ydepth = w0 * wy[0] + w1 * wy[1] + w2 * wy[2];
                        size_t idx = (size_t)py * (size_t)dim + (size_t)px;
                        if (pass == 0) {
                            if (ydepth <= zbuf[idx]) {
                                continue;
                            }
                        } else {
                            if (ydepth < zbuf[idx] - 0.5f) {
                                continue;
                            }
                        }

                        unsigned tr = 255u, tg = 255u, tb = 255u, ta = 255u;
                        if (tex != NULL) {
                            float tu = w0 * u[0] + w1 * u[1] + w2 * u[2];
                            float tv = w0 * v[0] + w1 * v[1] + w2 * v[2];
                            int tx = wrap_tex_coord(tu, tex->w, tex->repeat_s, tex->flip_s);
                            int ty = wrap_tex_coord(tv, tex->h, tex->repeat_t, tex->flip_t);
                            const uint8_t *sp = &tex->rgba[((size_t)ty * (size_t)tex->w + (size_t)tx) * 4u];
                            tr = sp[0];
                            tg = sp[1];
                            tb = sp[2];
                            ta = sp[3];
                        }

                        if (pass == 0 && ta < 128u) {
                            continue;
                        }

                        float fr = w0 * rcol[0] + w1 * rcol[1] + w2 * rcol[2];
                        float fg = w0 * gcol[0] + w1 * gcol[1] + w2 * gcol[2];
                        float fb = w0 * bcol[0] + w1 * bcol[1] + w2 * bcol[2];
                        unsigned sr = (unsigned)((float)tr * fr);
                        unsigned sg = (unsigned)((float)tg * fg);
                        unsigned sb = (unsigned)((float)tb * fb);
                        if (sr > 255u) sr = 255u;
                        if (sg > 255u) sg = 255u;
                        if (sb > 255u) sb = 255u;

                        if (pass == 0) {
                            rgba[idx * 4u + 0u] = (uint8_t)sr;
                            rgba[idx * 4u + 1u] = (uint8_t)sg;
                            rgba[idx * 4u + 2u] = (uint8_t)sb;
                            rgba[idx * 4u + 3u] = 255u;
                            zbuf[idx] = ydepth;
                        } else {
                            unsigned ea = (ta * mat_alpha) / 31u;
                            if (ea <= 4u) {
                                continue;
                            }
                            if (ea >= 251u) {
                                rgba[idx * 4u + 0u] = (uint8_t)sr;
                                rgba[idx * 4u + 1u] = (uint8_t)sg;
                                rgba[idx * 4u + 2u] = (uint8_t)sb;
                                rgba[idx * 4u + 3u] = 255u;
                            } else {
                                unsigned inv = 255u - ea;
                                rgba[idx * 4u + 0u] = (uint8_t)((rgba[idx * 4u + 0u] * inv + sr * ea) / 255u);
                                rgba[idx * 4u + 1u] = (uint8_t)((rgba[idx * 4u + 1u] * inv + sg * ea) / 255u);
                                rgba[idx * 4u + 2u] = (uint8_t)((rgba[idx * 4u + 2u] * inv + sb * ea) / 255u);
                                rgba[idx * 4u + 3u] = 255u;
                            }
                        }
                    }
                }
            }
        }
    }

    free(zbuf);
    bmap_free(&sc);

    memset(&job->meta, 0, sizeof(job->meta));
    job->meta.valid = 1u;
    job->meta.zone_id = job->zone_id;
    job->meta.width = (uint16_t)dim;
    job->meta.height = (uint16_t)dim;
    job->meta.grid_w = POKEBW_MAP_MAX_W;
    job->meta.grid_h = POKEBW_MAP_MAX_H;
    job->meta.origin_x = job->origin_x;
    job->meta.origin_z = job->origin_z;
    job->meta.is_outdoor = (uint8_t)(is_outdoor ? 1 : 0);
    job->meta.season = (uint8_t)(job->season & 3);
    job->is_outdoor = is_outdoor;
    job->rgba = rgba;
    job->ok = 1;
    job->done = 1;
}

static void harvest_tex_job(void)
{
    MapTexJob *job = g_tex_job;
    if (job == NULL) {
        return;
    }
    bw_thread_join(job->thread);
    g_tex_job = NULL;
    g_baked_valid = 1;
    g_baked_zone = job->zone_id;
    g_baked_season = job->season;
    g_baked_cx = job->center_gx;
    g_baked_cz = job->center_gz;
    g_baked_py = job->py;
    if (job->ok && job->rgba != NULL) {
        g_baked_is_outdoor = job->is_outdoor;
        bw_host_map_tex_push(&job->meta, (unsigned)sizeof(job->meta),
                             job->rgba, (unsigned)POKEBW_MAP_TEX_BYTES);
    }
    free(job->rgba);
    free(job);
}

int pokebw_area_map_job_busy(void)
{
    return (g_tex_job != NULL) ? 1 : 0;
}

void pokebw_area_map_job_wait(void)
{
    if (g_tex_job != NULL) {
        harvest_tex_job();
    }
}

static void snapshot_field_matrix(void *gd, void *mapper, uint16_t zone_id,
                                  int *out_has, BmapFieldMatrix *out_fmat)
{
    uintptr_t mp = (uintptr_t)mapper;
    uintptr_t mx, grid, slots;
    unsigned w, h, n, i, k, ns;

    *out_has = 0;
    if (!map_gptr_ok(mp) || GAME_DATA_GetFieldWork == NULL || !map_gptr_ok((uintptr_t)gd)) {
        return;
    }
    w = ptr_rd16(mp, 0x14u);
    h = ptr_rd16(mp, 0x16u);
    n = ptr_rd32(mp, 0x18u);
    grid = (uintptr_t)ptr_rd32(mp, 0x1Cu);
    if (w == 0u || h == 0u || n != w * h || n > 900u || !map_gptr_ok(grid)) {
        return;
    }
    mx = (uintptr_t)GAME_DATA_GetFieldWork((const void *)gd);
    memset(out_fmat, 0, sizeof(*out_fmat));
    out_fmat->zone = (unsigned)zone_id;
    out_fmat->matrix = 0xFFFFFFFFu;
    if (map_gptr_ok(mx) && ptr_rd16(mx, 0x08u) == w &&
        ptr_rd16(mx, 0x0Au) == h && ptr_rd32(mx, 0x04u) <= 0xFFFFu) {
        out_fmat->matrix = ptr_rd32(mx, 0x04u);
    }
    out_fmat->w = w;
    out_fmat->h = h;
    for (i = 0u; i < n; i++) {
        out_fmat->grid[i] = ptr_rd32(grid, 4u * i);
    }
    slots = (uintptr_t)ptr_rd32(mp, 0x24u);
    ns = ptr_rd16(mp, 0x2Eu);
    for (k = 0u; map_gptr_ok(slots) && k < ns && k < 64u; k++) {
        uintptr_t sl = slots + 0x28u * k;
        uintptr_t map = (uintptr_t)ptr_rd32(sl, 0x00u);
        unsigned cell = ptr_rd32(sl, 0x18u);
        if (cell < n && map_gptr_ok(map) && ptr_rd32(map, 0xD0u) != 0u) {
            out_fmat->grid[cell] = ptr_rd32(map, 0x14u);
        }
    }
    *out_has = 1;
}

static int fx_to_grid(int32_t v)
{
    return (v >= 0) ? (v / TILE_FX) : -(((-v) + TILE_FX - 1) / TILE_FX);
}

static uint8_t fx_sub_tile(int32_t v, int32_t gx)
{
    int32_t frac = v - gx * TILE_FX;
    if (frac < 0) frac = 0;
    if (frac >= TILE_FX) frac = TILE_FX - 1;
    return (uint8_t)(((uint32_t)frac >> 8) & 0xFFu);
}

static int ascii_contains_ci(const char *hay, const char *needle)
{
    size_t i, j, nlen;

    if (hay == NULL || needle == NULL || needle[0] == '\0') {
        return 0;
    }
    nlen = strlen(needle);
    for (i = 0; hay[i] != '\0'; i++) {
        for (j = 0; j < nlen; j++) {
            char a = hay[i + j];
            char b = needle[j];
            if (a == '\0') {
                return 0;
            }
            if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
            if (b >= 'A' && b <= 'Z') b = (char)(b + ('a' - 'A'));
            if (a != b) {
                break;
            }
        }
        if (j == nlen) {
            return 1;
        }
    }
    return 0;
}

static uint8_t classify_warp_kind(const char *dest_name, uint8_t exit_type, uint8_t sx, uint8_t sz)
{
    if (ascii_contains_ci(dest_name, "Pokemon Center") ||
        ascii_contains_ci(dest_name, "Center")) {
        return POKEBW_WARP_CENTER;
    }
    if (ascii_contains_ci(dest_name, "Cave") ||
        ascii_contains_ci(dest_name, "Tunnel") ||
        ascii_contains_ci(dest_name, "Mountain") ||
        ascii_contains_ci(dest_name, "Ruins") ||
        ascii_contains_ci(dest_name, "Castle")) {
        return POKEBW_WARP_CAVE;
    }
    if (exit_type == 1u || (sx <= 2u && sz <= 2u &&
        !ascii_contains_ci(dest_name, "Route") &&
        !ascii_contains_ci(dest_name, "City") &&
        !ascii_contains_ci(dest_name, "Town"))) {
        return POKEBW_WARP_DOOR;
    }
    return POKEBW_WARP_ROUTE;
}

static int resolve_rail_grid(
    void *nogridMapper, uint16_t zone_id,
    uint16_t rail_idx, uint16_t line_grid, int16_t width_grid,
    int16_t *out_gx, int16_t *out_gz)
{
    struct PokebwMapRailLoc loc;
    struct PokebwMapVecFx32 pos;
    void *railMan;

    if (nogridMapper == NULL ||
        ov021_FIELD_NOGRID_MAPPER_GetRailMan == NULL ||
        ov021_FIELD_NOGRID_MAPPER_CalcZoneRailLocation == NULL ||
        ov021_FIELD_RAIL_GetLocationPos == NULL) {
        return 0;
    }
    railMan = ov021_FIELD_NOGRID_MAPPER_GetRailMan(nogridMapper);
    if (railMan == NULL) {
        return 0;
    }
    memset(&loc, 0, sizeof(loc));
    memset(&pos, 0, sizeof(pos));
    ov021_FIELD_NOGRID_MAPPER_CalcZoneRailLocation(
        nogridMapper, (uint32_t)zone_id, rail_idx, line_grid,
        (uint16_t)width_grid, &loc, (uint16_t)BW_TEMP_HEAP);
    ov021_FIELD_RAIL_GetLocationPos(railMan, &loc, &pos);
    *out_gx = (int16_t)fx_to_grid(pos.x);
    *out_gz = (int16_t)fx_to_grid(pos.z);
    return 1;
}

static uint8_t classify_tile(void *mapper, int16_t gx, int16_t gz, int32_t ref_y)
{
    struct PokebwMapVecFx32 qpos;
    struct PokebwMapHit hit;
    uint32_t attr;
    uint16_t flags, terrain;
    int32_t dy_half;
    int elev4;
    uint8_t tkind;

    if (mapper == NULL ||
        ov021_FIELD_G3D_MAPPER_QueryNearestHit == NULL ||
        ov021_MAP_ATTR_IsPresent == NULL ||
        ov021_MAP_ATTR_GetFlags == NULL ||
        ov021_MAP_ATTR_GetTerrainId == NULL) {
        return POKEBW_TILE_PACK(POKEBW_TILE_VOID, 8u);
    }

    qpos.x = ((int32_t)gx * TILE_FX) + (TILE_FX / 2);
    qpos.y = ref_y;
    qpos.z = ((int32_t)gz * TILE_FX) + (TILE_FX / 2);
    memset(&hit, 0, sizeof(hit));
    if (ov021_FIELD_G3D_MAPPER_QueryNearestHit(mapper, &qpos, &hit) == 0) {
        return POKEBW_TILE_PACK(POKEBW_TILE_VOID, 8u);
    }
    attr = (uint32_t)hit.attr;
    if (ov021_MAP_ATTR_IsPresent(attr) == 0) {
        return POKEBW_TILE_PACK(POKEBW_TILE_VOID, 8u);
    }
    flags = ov021_MAP_ATTR_GetFlags(attr);
    terrain = ov021_MAP_ATTR_GetTerrainId(attr);

    dy_half = (hit.height - ref_y);
    if (dy_half >= 0) {
        elev4 = 8 + (int)((dy_half + (TILE_FX / 4)) / (TILE_FX / 2));
    } else {
        elev4 = 8 - (int)(((-dy_half) + (TILE_FX / 4)) / (TILE_FX / 2));
    }
    if (elev4 < 0) elev4 = 0;
    if (elev4 > 15) elev4 = 15;

    if (ov021_MAP_ATTR_IsWaterfall != NULL && ov021_MAP_ATTR_IsWaterfall(terrain)) {
        tkind = POKEBW_TILE_WATERFALL;
    } else if ((flags & 2u) != 0u) {
        tkind = POKEBW_TILE_WATER;
    } else if (ov021_MAP_ATTR_IsLedgeNorth != NULL && ov021_MAP_ATTR_IsLedgeNorth(terrain)) {
        tkind = POKEBW_TILE_LEDGE_N;
    } else if (ov021_MAP_ATTR_IsLedgeSouth != NULL && ov021_MAP_ATTR_IsLedgeSouth(terrain)) {
        tkind = POKEBW_TILE_LEDGE_S;
    } else if (ov021_MAP_ATTR_IsLedgeWest != NULL && ov021_MAP_ATTR_IsLedgeWest(terrain)) {
        tkind = POKEBW_TILE_LEDGE_W;
    } else if (ov021_MAP_ATTR_IsLedgeEast != NULL && ov021_MAP_ATTR_IsLedgeEast(terrain)) {
        tkind = POKEBW_TILE_LEDGE_E;
    } else if (ov021_MAP_ATTR_IsCounter != NULL && ov021_MAP_ATTR_IsCounter(terrain)) {
        tkind = POKEBW_TILE_COUNTER;
    } else if ((flags & 1u) != 0u) {
        tkind = POKEBW_TILE_BLOCKED;
    } else if (ov021_MAP_ATTR_IsAnyDoubleGrass != NULL && ov021_MAP_ATTR_IsAnyDoubleGrass(terrain)) {
        tkind = POKEBW_TILE_DARK_GRASS;
    } else if (ov021_MAP_ATTR_IsAnySingleGrass != NULL && ov021_MAP_ATTR_IsAnySingleGrass(terrain)) {
        tkind = POKEBW_TILE_GRASS;
    } else if (ov021_MAP_ATTR_IsPuddle != NULL && ov021_MAP_ATTR_IsPuddle((int)terrain)) {
        tkind = POKEBW_TILE_PUDDLE;
    } else if ((ov021_MAP_ATTR_IsAnySand != NULL && ov021_MAP_ATTR_IsAnySand(terrain)) ||
               (ov021_MAP_ATTR_IsMud != NULL && ov021_MAP_ATTR_IsMud(terrain))) {
        tkind = POKEBW_TILE_SAND;
    } else if ((ov021_MAP_ATTR_IsSnowTile != NULL && ov021_MAP_ATTR_IsSnowTile(terrain)) ||
               (ov021_MAP_ATTR_IsIce != NULL && ov021_MAP_ATTR_IsIce((int)terrain))) {
        tkind = POKEBW_TILE_SNOW_ICE;
    } else {
        tkind = POKEBW_TILE_WALKABLE;
    }
    return POKEBW_TILE_PACK(tkind, (uint8_t)elev4);
}

static void refresh_terrain(void *mapper, uint16_t zone_id, int16_t player_gx, int16_t player_gz,
                            int32_t player_y, int force_full)
{
    int dx, dz;
    int need_resample = 0;

    if (!g_cached_valid || force_full || zone_id != g_cached_zone) {
        need_resample = 1;
    } else {
        int cx = (int)g_cached_origin_x + (POKEBW_MAP_MAX_W / 2);
        int cz = (int)g_cached_origin_z + (POKEBW_MAP_MAX_H / 2);
        int dist_x = (int)player_gx - cx;
        int dist_z = (int)player_gz - cz;
        int32_t dy = player_y - g_cached_ref_y;
        if (dy < 0) dy = -dy;
        if (dist_x < -4 || dist_x > 4 || dist_z < -4 || dist_z > 4 || dy >= (TILE_FX / 2)) {
            need_resample = 1;
        }
    }

    if (need_resample) {
        g_cached_zone = zone_id;
        g_cached_origin_x = (int16_t)(player_gx - (POKEBW_MAP_MAX_W / 2));
        g_cached_origin_z = (int16_t)(player_gz - (POKEBW_MAP_MAX_H / 2));
        g_cached_ref_y = player_y;
        g_cached_valid = 1;
        for (dz = 0; dz < POKEBW_MAP_MAX_H; dz++) {
            for (dx = 0; dx < POKEBW_MAP_MAX_W; dx++) {
                g_cached_tiles[dz * POKEBW_MAP_MAX_W + dx] = classify_tile(
                    mapper,
                    (int16_t)(g_cached_origin_x + dx),
                    (int16_t)(g_cached_origin_z + dz),
                    player_y);
            }
        }
    }

    g_map_snap.origin_x = g_cached_origin_x;
    g_map_snap.origin_z = g_cached_origin_z;
    g_map_snap.grid_w = POKEBW_MAP_MAX_W;
    g_map_snap.grid_h = POKEBW_MAP_MAX_H;
    memcpy(g_map_snap.tiles, g_cached_tiles, sizeof(g_cached_tiles));
}

struct ScriptCache {
    uint16_t file_id;
    uint8_t *buf;
    uint32_t size;
};

static void script_cache_free(struct ScriptCache *sc)
{
    if (sc->buf != NULL && GFL_HEAP_Free != NULL) {
        (void)GFL_HEAP_Free(sc->buf);
    }
    sc->buf = NULL;
    sc->size = 0u;
    sc->file_id = 0xFFFFu;
}

static int decode_script_item(
    struct ScriptCache *sc, uint16_t zone_id, uint16_t script_id,
    uint16_t *out_item_id, uint8_t *out_qty)
{
    uint16_t file_id = 0u, txt_bank = 0u, txt_msg = 0u;
    uint16_t entry_idx;
    uint32_t pc;
    uint16_t work0 = 0u, work1 = 0u;
    int steps;

    *out_item_id = 0u;
    *out_qty = 1u;

    if (script_id == 0u || script_id == 0xFFFFu ||
        ov010_SCRIPT_SYS_IsZoneScriptId == NULL ||
        ov010_SCRIPT_SYS_GetScriptFileId == NULL ||
        ARC_TOOL_GetMemberSize == NULL ||
        ARC_TOOL_LoadMember == NULL ||
        GFL_HEAP_Free == NULL) {
        return 0;
    }
    if (ov010_SCRIPT_SYS_IsZoneScriptId(script_id) == 0) {
        return 0;
    }

    entry_idx = ov010_SCRIPT_SYS_GetScriptFileId((uint32_t)zone_id, (uint32_t)script_id,
                                                 &file_id, &txt_bank, &txt_msg);
    (void)txt_bank;
    (void)txt_msg;

    if (sc->buf == NULL || sc->file_id != file_id) {
        uint32_t sz;
        script_cache_free(sc);
        sz = ARC_TOOL_GetMemberSize(BW_SCRIPT_ARC, (uint32_t)file_id);
        if (sz < 8u || sz > 262144u) {
            return 0;
        }
        sc->buf = (uint8_t *)ARC_TOOL_LoadMember(BW_SCRIPT_ARC, (uint32_t)file_id, (uint16_t)BW_TEMP_HEAP);
        if (sc->buf == NULL) {
            return 0;
        }
        sc->file_id = file_id;
        sc->size = sz;
    }

    {
        uint32_t hdr_off = (uint32_t)entry_idx * 4u;
        uint32_t rel;
        if (hdr_off + 4u > sc->size) {
            return 0;
        }
        rel = rd32_le(sc->buf + hdr_off);
        pc = hdr_off + 4u + rel;
        if (pc + 2u > sc->size) {
            return 0;
        }
    }

    for (steps = 0; steps < 12 && pc + 2u <= sc->size; steps++) {
        uint16_t op = rd16_le(sc->buf + pc);
        pc += 2u;

        if (op == 0x0002u || op == 0x001Du || op == 0x001Eu) {
            break;
        }
        if ((op == 40u || op == 42u) && pc + 4u <= sc->size) {
            uint16_t var_id = rd16_le(sc->buf + pc);
            uint16_t val = rd16_le(sc->buf + pc + 2u);
            if (var_id == 0x8000u) {
                work0 = val;
            } else if (var_id == 0x8001u) {
                work1 = val;
            }
            pc += 4u;
            continue;
        }
        if (op < 160u && k_field_op_width[op] != 255u) {
            uint32_t w = k_field_op_width[op];
            if (pc + w > sc->size) {
                break;
            }
            pc += w;
            continue;
        }
        break;
    }

    if (work0 == 0u || work0 >= 700u) {
        return 0;
    }
    *out_item_id = work0;
    if (work1 >= 1u && work1 <= 99u) {
        *out_qty = (uint8_t)work1;
    }
    return 1;
}

static void format_item_name(uint16_t item_id, uint8_t kind, char *out, int cap)
{
    if (item_id != 0u && pokebw_gear_msg_line(MSG_ITEM_BANK, (uint32_t)item_id, out, cap)) {
        return;
    }
    if (kind == POKEBW_ITEM_BALL) {
        snprintf(out, (size_t)cap, "Item Ball");
    } else {
        snprintf(out, (size_t)cap, "Hidden Item");
    }
}

static void add_item_entry(
    int16_t gx, int16_t gz, uint16_t item_id, uint16_t script_id, uint16_t flag_id,
    uint8_t kind, uint8_t collected, uint8_t qty, uint8_t on_rail)
{
    PokebwMapItem *it;

    if (g_map_snap.item_count >= POKEBW_MAP_MAX_ITEMS) {
        return;
    }
    it = &g_map_snap.items[g_map_snap.item_count++];
    memset(it, 0, sizeof(*it));
    it->gx = gx;
    it->gz = gz;
    it->item_id = item_id;
    it->script_id = script_id;
    it->flag_id = flag_id;
    it->kind = kind;
    it->collected = collected;
    it->qty = qty;
    it->on_rail = on_rail;
    format_item_name(item_id, kind, it->name, (int)sizeof(it->name));

    if (!collected) {
        if (kind == POKEBW_ITEM_BALL) {
            if (g_map_snap.uncollected_balls < 255u) {
                g_map_snap.uncollected_balls++;
            }
        } else {
            if (g_map_snap.uncollected_hidden < 255u) {
                g_map_snap.uncollected_hidden++;
            }
        }
    }
}

static void add_entity_entry(
    int16_t gx, int16_t gz, uint8_t sub_x, uint8_t sub_z,
    uint8_t kind, uint8_t dir, uint8_t sight_range, uint8_t level,
    uint16_t species, const char *label)
{
    PokebwMapEntity *ent;

    if (g_map_snap.entity_count >= POKEBW_MAP_MAX_ENTITIES) {
        return;
    }
    ent = &g_map_snap.entities[g_map_snap.entity_count++];
    memset(ent, 0, sizeof(*ent));
    ent->gx = gx;
    ent->gz = gz;
    ent->sub_x = sub_x;
    ent->sub_z = sub_z;
    ent->kind = kind;
    ent->dir = dir & 3u;
    ent->sight_range = sight_range;
    ent->level = level;
    ent->species = species;
    if (label != NULL) {
        snprintf(ent->label, sizeof(ent->label), "%s", label);
    }

    if (kind == POKEBW_ENT_TRAINER_ACTIVE) {
        if (g_map_snap.active_trainers < 255u) {
            g_map_snap.active_trainers++;
        }
    } else if (kind == POKEBW_ENT_WILD || kind == POKEBW_ENT_WILD_SHINY) {
        if (g_map_snap.active_wilds < 255u) {
            g_map_snap.active_wilds++;
        }
    }
}

static void collect_live_entities(void *fieldMap, void *evWork, int16_t p_gx, int16_t p_gz)
{
    int slot;

    /* 1. Overworld Wild Pokémon (shiny first so shiny stars are never crowded out) */
    for (int pass = 0; pass < 2; pass++) {
        for (slot = 0; slot < POKEBW_WILD_MAP_MAX_SLOTS; slot++) {
            int16_t gx = 0, gz = 0;
            uint8_t sx = 0, sz = 0, lv = 1, shiny = 0, dir = 1;
            uint16_t sp = 0;
            char sp_name[20];
            char lbl[24];

            if (!pokebw_wild_get_map_slot(slot, &gx, &gz, &sx, &sz, &sp, &lv, &shiny, &dir)) {
                continue;
            }
            if ((pass == 0) != (shiny != 0u)) {
                continue;
            }
            if (!pokebw_gear_msg_line(MSG_SPECIES_BANK, (uint32_t)sp, sp_name, sizeof(sp_name))) {
                snprintf(sp_name, sizeof(sp_name), "#%u", (unsigned)sp);
            }
            snprintf(lbl, sizeof(lbl), "%s%s Lv.%u",
                     shiny ? "* " : "", sp_name, (unsigned)lv);
            add_entity_entry(gx, gz, sx, sz,
                             shiny ? POKEBW_ENT_WILD_SHINY : POKEBW_ENT_WILD,
                             dir, 0u, lv, sp, lbl);
        }
    }

    /* 2. Following Pokémon */
    {
        int16_t gx = 0, gz = 0;
        uint8_t sx = 0, sz = 0, dir = 1;
        uint16_t sp = 0;
        if (pokebw_follower_get_map_pos(&gx, &gz, &sx, &sz, &sp, &dir)) {
            char sp_name[20];
            char lbl[24];
            if (!pokebw_gear_msg_line(MSG_SPECIES_BANK, (uint32_t)sp, sp_name, sizeof(sp_name))) {
                snprintf(sp_name, sizeof(sp_name), "Partner");
            }
            snprintf(lbl, sizeof(lbl), "%s (Follow)", sp_name);
            add_entity_entry(gx, gz, sx, sz, POKEBW_ENT_FOLLOWER, dir, 0u, 0u, sp, lbl);
        }
    }

    /* 3. Field Mmdls (Trainers & NPCs) */
    if (ov021_FIELDMAP_GetMmdlSys != NULL &&
        ov010_FLDMMDL_SysSearchUseMmdl != NULL &&
        ov010_FLDMMDL_GetPos != NULL) {
        void *sys = ov021_FIELDMAP_GetMmdlSys(fieldMap);
        void *player_mmdl = (sys != NULL && ov010_FLDMMDL_SysSearchPlayer != NULL)
                                ? ov010_FLDMMDL_SysSearchPlayer(sys)
                                : NULL;
        void *mmdl = NULL;
        uint32_t iter = 0u;

        /* Two passes: undefeated trainers first, then defeated/NPCs so trainers aren't dropped */
        for (int pass = 0; pass < 2 && sys != NULL; pass++) {
            iter = 0u;
            mmdl = NULL;
            while (ov010_FLDMMDL_SysSearchUseMmdl(sys, &mmdl, &iter) == 1 &&
                   g_map_snap.entity_count < POKEBW_MAP_MAX_ENTITIES) {
                struct PokebwMapVecFx32 mpos;
                uint16_t obj_id, obj_code, dir;
                uint32_t ev_id;
                int16_t gx, gz;
                int dx, dz, is_trainer = 0, defeated = 0;
                int is_cut_tree = 0, is_boulder = 0, high_pri = 0;
                uint8_t sight = 0u;

                if (mmdl == NULL || mmdl == player_mmdl) {
                    continue;
                }
                if (ov010_FLDMMDL_CheckStatusBitVanish != NULL &&
                    ov010_FLDMMDL_CheckStatusBitVanish(mmdl) != 0) {
                    continue;
                }
                obj_id = (ov010_FLDMMDL_GetObjId != NULL) ? ov010_FLDMMDL_GetObjId(mmdl) : 0u;
                if ((obj_id >= WILD_OBJ_ID_MIN && obj_id <= WILD_OBJ_ID_MAX) ||
                    obj_id == FOLLOWER_OBJ_ID) {
                    continue;
                }
                ev_id = (ov010_FLDMMDL_GetEventId != NULL) ? ov010_FLDMMDL_GetEventId(mmdl) : 0u;
                if (ev_id >= 7000u && ev_id <= 7999u) {
                    continue; /* Item Balls handled separately */
                }

                ov010_FLDMMDL_GetPos(mmdl, &mpos);
                gx = (int16_t)fx_to_grid(mpos.x);
                gz = (int16_t)fx_to_grid(mpos.z);
                dx = (int)gx - (int)p_gx;
                dz = (int)gz - (int)p_gz;
                if (dx < -28 || dx > 28 || dz < -28 || dz > 28) {
                    continue;
                }

                obj_code = (ov010_FLDMMDL_GetObjCode != NULL) ? ov010_FLDMMDL_GetObjCode(mmdl) : 0u;
                is_cut_tree = (obj_code == 0x006Cu);
                is_boulder = (ov010_FLDMMDL_IsMovedPosObjCode != NULL &&
                              ov010_FLDMMDL_IsMovedPosObjCode(obj_code) != 0) ||
                             (obj_code == 0x006Du) ||
                             (obj_code >= 0x2003u && obj_code <= 0x2005u);

                if (!is_cut_tree && !is_boulder) {
                    if (ov021_EVENT_TRAINER_EYE_GetSightType != NULL) {
                        int st = ov021_EVENT_TRAINER_EYE_GetSightType(mmdl);
                        if ((uint16_t)(st + 0xFFFF) <= 1) {
                            is_trainer = 1;
                        }
                    } else if (ev_id >= 3000u && ev_id <= 5999u) {
                        is_trainer = 1;
                    }

                    if (is_trainer) {
                        if (ov021_EVENT_TRAINER_EYE_IsTrainerDefeated != NULL) {
                            defeated = (ov021_EVENT_TRAINER_EYE_IsTrainerDefeated(fieldMap, mmdl) != 0);
                        } else if (evWork != NULL && ZONEDATA_CheckEventFlag != NULL && ev_id >= 3000u) {
                            uint32_t tr_id = (ev_id < 5000u) ? (ev_id - 3000u) : (ev_id - 5000u);
                            defeated = (ZONEDATA_CheckEventFlag(evWork, (int32_t)(tr_id + TRAINER_FLAG_BASE)) != 0u);
                        }
                    }
                }

                high_pri = is_cut_tree || is_boulder || (is_trainer && !defeated);
                if (pass == 0 && !high_pri) {
                    continue;
                }
                if (pass == 1 && high_pri) {
                    continue;
                }

                dir = (ov010_FLDMMDL_GetDirDisp != NULL) ? (ov010_FLDMMDL_GetDirDisp(mmdl) & 3u) : 1u;
                if (is_trainer && !defeated && ov010_FLDMMDL_GetParam != NULL) {
                    int p0 = ov010_FLDMMDL_GetParam(mmdl, 0);
                    if (p0 <= 0) p0 = 4;
                    if (p0 > 8) p0 = 8;
                    sight = (uint8_t)p0;
                }

                add_entity_entry(
                    gx, gz, fx_sub_tile(mpos.x, (int32_t)gx), fx_sub_tile(mpos.z, (int32_t)gz),
                    is_cut_tree ? POKEBW_ENT_CUT_TREE
                                : (is_boulder ? POKEBW_ENT_BOULDER
                                              : (is_trainer ? (defeated ? POKEBW_ENT_TRAINER_DEFEATED
                                                                        : POKEBW_ENT_TRAINER_ACTIVE)
                                                            : POKEBW_ENT_NPC)),
                    (uint8_t)dir, sight, 0u, 0u,
                    is_cut_tree ? "Cut Tree (HM01)"
                                : (is_boulder ? "Strength Boulder"
                                              : (is_trainer ? (defeated ? "Trainer (Beaten)" : "Trainer") : "NPC")));
            }
        }
    }
}

void pokebw_area_map_on_field_tick(void *gameSystem, void *fieldMap)
{
    uint32_t req;
    int force_full;
    void *gd, *evWork, *player, *mapper, *nogrid;
    const struct PokebwMapEventDataSys *eds;
    struct PokebwMapVecFx32 ppos;
    uint16_t zone_id, place_id, tbl_cnt = 0u;
    int16_t p_gx, p_gz;
    const struct PokebwMapHiddenEntry *tbl;
    struct ScriptCache sc;
    uint16_t i;

    if (g_tex_job != NULL && g_tex_job->done) {
        harvest_tex_job();
    }

    if (gameSystem == NULL || fieldMap == NULL) {
        return;
    }

    req = bw_host_map_request_poll();
    if (req == 0u) {
        return;
    }
    force_full = (req >= 2u) ? 1 : 0;

    if (GAMESYSTEM_GetGameData == NULL ||
        GAME_DATA_GetEventData == NULL ||
        GAME_DATA_GetEventWork == NULL ||
        ov021_FIELDMAP_GetZoneId == NULL ||
        ov021_FIELDMAP_IsFieldPlayerCreated == NULL ||
        ov021_FIELDMAP_GetFieldPlayer == NULL ||
        ov021_FIELD_PLAYER_GetPos == NULL) {
        return;
    }
    if (ov021_FIELDMAP_IsFieldPlayerCreated(fieldMap) == 0) {
        return;
    }

    gd = GAMESYSTEM_GetGameData(gameSystem);
    if (gd == NULL) {
        return;
    }
    evWork = GAME_DATA_GetEventWork(gd);
    eds = (const struct PokebwMapEventDataSys *)GAME_DATA_GetEventData(gd);
    player = ov021_FIELDMAP_GetFieldPlayer(fieldMap);
    if (player == NULL || eds == NULL) {
        return;
    }

    zone_id = ov021_FIELDMAP_GetZoneId(fieldMap);
    ov021_FIELD_PLAYER_GetPos(player, &ppos);
    p_gx = (int16_t)fx_to_grid(ppos.x);
    p_gz = (int16_t)fx_to_grid(ppos.z);

    memset(&g_map_snap, 0, sizeof(g_map_snap));
    g_map_snap.valid = 1u;
    g_map_snap.zone_id = zone_id;
    g_map_snap.player_gx = p_gx;
    g_map_snap.player_gz = p_gz;
    g_map_snap.player_sub_x = fx_sub_tile(ppos.x, (int32_t)p_gx);
    g_map_snap.player_sub_z = fx_sub_tile(ppos.z, (int32_t)p_gz);
    g_map_snap.player_dir = (ov021_FIELD_PLAYER_GetDirDisp != NULL)
                                ? (uint8_t)(ov021_FIELD_PLAYER_GetDirDisp(player) & 3u)
                                : 1u;
    g_map_snap.is_rail_map = (ZONEDATA_IsRailMap != NULL && ZONEDATA_IsRailMap(zone_id) != 0u) ? 1u : 0u;

    place_id = (ZONEDATA_GetPlaceNameId != NULL) ? (uint16_t)ZONEDATA_GetPlaceNameId(zone_id) : 0u;
    if (!pokebw_gear_msg_line(MSG_PLACE_BANK, (uint32_t)place_id,
                              g_map_snap.zone_name, (int)sizeof(g_map_snap.zone_name))) {
        snprintf(g_map_snap.zone_name, sizeof(g_map_snap.zone_name), "Zone %u", (unsigned)zone_id);
    }

    mapper = (ov021_FIELDMAP_GetG3dMapper != NULL) ? ov021_FIELDMAP_GetG3dMapper(fieldMap) : NULL;
    nogrid = (ov021_FIELDMAP_GetNogridMapper != NULL) ? ov021_FIELDMAP_GetNogridMapper(fieldMap) : NULL;
    refresh_terrain(mapper, zone_id, p_gx, p_gz, ppos.y, force_full);

    memset(&sc, 0, sizeof(sc));
    tbl = (ov010_HIDDEN_ITEM_GetTable != NULL) ? ov010_HIDDEN_ITEM_GetTable(&tbl_cnt) : NULL;

    /* 1. Visible Item Balls in current EventDataSystem NPC table (scriptId 7000..7999) */
    if (eds->npcHeaders != NULL) {
        for (i = 0u; i < eds->npcCount && g_map_snap.item_count < POKEBW_MAP_MAX_ITEMS; i++) {
            const struct PokebwMapMmdlHdr *h = &eds->npcHeaders[i];
            int16_t gx = 0, gz = 0;
            uint8_t on_rail = 0u, collected = 0u, qty = 1u;
            uint16_t item_id = 0u;

            if (h->eventId < 7000u || h->eventId > 7999u) {
                continue;
            }
            if (h->posType == 0) {
                gx = (int16_t)h->pos[0];
                gz = (int16_t)h->pos[1];
            } else {
                on_rail = 1u;
                if (!resolve_rail_grid(nogrid, zone_id, h->pos[0], h->pos[1], (int16_t)h->pos[2], &gx, &gz)) {
                    continue;
                }
            }
            if (evWork != NULL && h->eventFlag != 0u && ZONEDATA_CheckEventFlag != NULL) {
                collected = (ZONEDATA_CheckEventFlag(evWork, (int32_t)h->eventFlag) != 0u) ? 1u : 0u;
            }
            (void)decode_script_item(&sc, zone_id, h->eventId, &item_id, &qty);
            add_item_entry(gx, gz, item_id, h->eventId, h->eventFlag,
                           POKEBW_ITEM_BALL, collected, qty, on_rail);
        }
    }

    /* 2. Hidden Dowsing Machine items in current zone bgEvents (type == 2) */
    if (eds->bgEvents != NULL) {
        for (i = 0u; i < eds->bgCount && g_map_snap.item_count < POKEBW_MAP_MAX_ITEMS; i++) {
            const struct PokebwMapBgEvent *bg = &eds->bgEvents[i];
            int16_t gx = 0, gz = 0;
            uint8_t on_rail = 0u, collected = 0u, qty = 1u, kind = POKEBW_ITEM_HIDDEN;
            uint16_t flag_id = 0u, item_id = 0u;

            if (bg->type != 2u) {
                continue;
            }
            if (bg->posType == 0) {
                gx = (int16_t)bg->word[0];
                gz = (int16_t)bg->word[1];
            } else {
                on_rail = 1u;
                if (!resolve_rail_grid(nogrid, zone_id,
                                       (uint16_t)(bg->word[0] & 0xFFFF),
                                       (uint16_t)((bg->word[0] >> 16) & 0xFFFF),
                                       (int16_t)(bg->word[1] & 0xFFFF),
                                       &gx, &gz)) {
                    continue;
                }
            }
            if (ov010_HIDDEN_ITEM_GetFlag != NULL) {
                flag_id = ov010_HIDDEN_ITEM_GetFlag(bg->scriptId);
            }
            if (evWork != NULL && flag_id != 0u && ZONEDATA_CheckEventFlag != NULL) {
                collected = (ZONEDATA_CheckEventFlag(evWork, (int32_t)flag_id) != 0u) ? 1u : 0u;
            }
            if (tbl != NULL && ov010_HIDDEN_ITEM_GetIndex != NULL) {
                uint16_t idx = ov010_HIDDEN_ITEM_GetIndex((uint32_t)bg->scriptId);
                if (idx < tbl_cnt && tbl[idx].respawns != 0u) {
                    kind = POKEBW_ITEM_HIDDEN_DAILY;
                }
            }
            (void)decode_script_item(&sc, zone_id, bg->scriptId, &item_id, &qty);
            add_item_entry(gx, gz, item_id, bg->scriptId, flag_id,
                           kind, collected, qty, on_rail);
        }
    }

    /* 3. Include any matching-zone HiddenItemTable entries not already listed */
    if (tbl != NULL) {
        for (i = 0u; i < tbl_cnt && g_map_snap.item_count < POKEBW_MAP_MAX_ITEMS; i++) {
            uint16_t flag_id;
            uint8_t j, dup = 0u, collected = 0u;
            if (tbl[i].zoneId != zone_id) {
                continue;
            }
            flag_id = (uint16_t)(tbl[i].flagIndex + HIDDEN_ITEM_FLAG_BASE);
            for (j = 0u; j < g_map_snap.item_count; j++) {
                if (g_map_snap.items[j].kind != POKEBW_ITEM_BALL &&
                    g_map_snap.items[j].flag_id == flag_id) {
                    dup = 1u;
                    break;
                }
            }
            if (dup) {
                continue;
            }
            if (evWork != NULL && ZONEDATA_CheckEventFlag != NULL) {
                collected = (ZONEDATA_CheckEventFlag(evWork, (int32_t)flag_id) != 0u) ? 1u : 0u;
            }
            add_item_entry((int16_t)tbl[i].gridX, (int16_t)tbl[i].gridZ,
                           0u, 0u, flag_id,
                           tbl[i].respawns ? POKEBW_ITEM_HIDDEN_DAILY : POKEBW_ITEM_HIDDEN,
                           collected, 1u, 0u);
        }
    }

    script_cache_free(&sc);

    /* 4. Labeled zone warps/exits */
    if (eds->connects != NULL) {
        for (i = 0u; i < eds->connectCount && g_map_snap.warp_count < POKEBW_MAP_MAX_WARPS; i++) {
            const struct PokebwMapConnect *c = &eds->connects[i];
            PokebwMapWarp *w;
            int16_t gx = 0, gz = 0;
            uint8_t sx = 1u, sz = 1u;
            uint16_t dest_place;

            if (c->zoneId == 0xFFFFu) {
                continue;
            }
            if (c->posType == 0u) {
                /* ConnectGridArea x/z are 1/16th-tile units (<< 12 -> fx32). */
                gx = (int16_t)(c->area.grid.x >> 4);
                gz = (int16_t)(c->area.grid.z >> 4);
                sx = c->area.grid.sizeX > 255u ? 255u : (c->area.grid.sizeX > 0u ? (uint8_t)c->area.grid.sizeX : 1u);
                sz = c->area.grid.sizeZ > 255u ? 255u : (c->area.grid.sizeZ > 0u ? (uint8_t)c->area.grid.sizeZ : 1u);
            } else {
                if (!resolve_rail_grid(nogrid, zone_id,
                                       c->area.rail.railIndex,
                                       c->area.rail.lineGrid,
                                       c->area.rail.widthGrid,
                                       &gx, &gz)) {
                    continue;
                }
            }
            w = &g_map_snap.warps[g_map_snap.warp_count++];
            memset(w, 0, sizeof(*w));
            w->gx = gx;
            w->gz = gz;
            w->size_x = sx;
            w->size_z = sz;
            w->dest_zone = c->zoneId;
            dest_place = (ZONEDATA_GetPlaceNameId != NULL) ? (uint16_t)ZONEDATA_GetPlaceNameId(c->zoneId) : 0u;
            if (!pokebw_gear_msg_line(MSG_PLACE_BANK, (uint32_t)dest_place,
                                      w->dest_name, (int)sizeof(w->dest_name))) {
                snprintf(w->dest_name, sizeof(w->dest_name), "Zone %u", (unsigned)c->zoneId);
            }
            w->kind = classify_warp_kind(w->dest_name, c->exitType, sx, sz);
        }
    }

    /* 5. Live Trainers, NPCs, Overworld Wilds, Following Pokémon & Obstacles */
    collect_live_entities(fieldMap, evWork, p_gx, p_gz);

    bw_host_map_push(&g_map_snap, (unsigned)sizeof(g_map_snap));

    /* 6. Background Top-Down 3D Map Texture Bake (Option 2) */
    if (bw_host_setting_get(POKEBW_SET_MAP_VISUAL_STYLE) == 0 &&
        g_tex_job == NULL &&
        bw_thread_beside() &&
        (bw_battle_view_job_busy == NULL || !bw_battle_view_job_busy())) {
        int cur_season = (GAME_DATA_GetSeason != NULL)
                             ? (int)(GAME_DATA_GetSeason((const void *)gd) & 3u)
                             : 0;
        float py_map = (float)ppos.y / 4096.0f;
        int dx_b = (int)p_gx - (int)g_baked_cx;
        int dz_b = (int)p_gz - (int)g_baked_cz;
        int need_bake = 0;

        if (!g_baked_valid || force_full || zone_id != g_baked_zone || cur_season != g_baked_season) {
            need_bake = 1;
        } else if (dx_b <= -12 || dx_b >= 12 || dz_b <= -12 || dz_b >= 12) {
            need_bake = 1;
        } else if (!g_baked_is_outdoor && fabsf(py_map - g_baked_py) >= 24.0f) {
            need_bake = 1;
        }

        if (need_bake) {
            MapTexJob *job = (MapTexJob *)calloc(1, sizeof(*job));
            if (job != NULL) {
                struct PokebwMapRtcTime tm = { 12u, 0u, 0u };
                if (GF_STANDARD_GetCachedTime != NULL) {
                    GF_STANDARD_GetCachedTime(&tm);
                }
                job->zone_id = zone_id;
                job->origin_x = (int16_t)(p_gx - (POKEBW_MAP_MAX_W / 2));
                job->origin_z = (int16_t)(p_gz - (POKEBW_MAP_MAX_H / 2));
                job->center_gx = p_gx;
                job->center_gz = p_gz;
                job->season = cur_season;
                job->hour = (int)tm.hour;
                job->minute = (int)tm.minute;
                job->px = (float)ppos.x / 4096.0f;
                job->py = py_map;
                job->pz = (float)ppos.z / 4096.0f;
                snapshot_field_matrix(gd, mapper, zone_id, &job->has_fmat, &job->fmat);
                job->thread = bw_thread_start_beside(map_tex_worker, job);
                if (job->thread != NULL) {
                    g_tex_job = job;
                } else {
                    free(job);
                }
            }
        }
    }
}

#else

int pokebw_area_map_job_busy(void)
{
    return 0;
}

void pokebw_area_map_job_wait(void)
{
}

void pokebw_area_map_on_field_tick(void *gameSystem, void *fieldMap)
{
    (void)gameSystem;
    (void)fieldMap;
}

#endif
