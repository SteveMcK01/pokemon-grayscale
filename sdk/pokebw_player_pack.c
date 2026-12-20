/*
 * sdk/pokebw_player_pack.c -- Unified Player Sprite Pack & Live
 * Bicycle-to-Skateboard override implementation for Pokémon Grayscale.
 *
 * Linked into eidos_boot only (CMakeLists.txt).
 */

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pokebw_player_pack.h"
#include "pokebw_settings_ids.h"
#include "port.h"
#include "save.h"
#include "vfs.h"

#if defined(__wasm__)
#include "wasm_host.h"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define POKEBW_PP_WEAK __attribute__((weak))
#else
#define POKEBW_PP_WEAK
#endif

#define BWPP_MAGIC_0 'B'
#define BWPP_MAGIC_1 'W'
#define BWPP_MAGIC_2 'P'
#define BWPP_MAGIC_3 'P'
#define BWPP_VERSION     1u
#define BWPP_HEADER_SIZE 16u
#define BWPP_ENTRY_SIZE  12u
#define BWPP_MAX_FILE    (16u * 1024u * 1024u)

#define PARAM_RECORD_SIZE  0x1Cu
#define ITEM_TABLE_ADDR    0x0209EB6Cu
#define ITEM_LAST_VANILLA  627u
#define ITEM_BICYCLE_ID    450u

#define MSG_EOS_CHAR       0xFFFFu
#define MSG_CONTROL_CHAR   0xF000u

struct PokebwPackSlot {
    uint8_t *data;
    uint32_t size;
    uint16_t ow_member;
    uint8_t  ow_tex_size;
    uint8_t  ow_has_tex;
};

struct PokebwPackSet {
    int loaded;
    struct PokebwPackSlot slots[POKEBW_PP_SLOT_COUNT];
};

struct PokebwMmdlParamView {
    uint16_t code;          /* 0x00 */
    uint8_t  drawType;      /* 0x02 */
    uint8_t  drawProcNo;    /* 0x03 */
    uint8_t  shadowSize;    /* 0x04 */
    uint8_t  footMarkType;  /* 0x05 */
    uint8_t  reflectType;   /* 0x06 */
    uint8_t  mdlSize;       /* 0x07 */
    uint8_t  texSize;       /* 0x08 */
    uint8_t  animId;        /* 0x09 */
    uint8_t  sex;           /* 0x0A */
    uint8_t  sizeWidth;     /* 0x0B */
    uint8_t  sizeDepth;     /* 0x0C */
    int8_t   offsetX;       /* 0x0D */
    int8_t   offsetY;       /* 0x0E */
    int8_t   offsetZ;       /* 0x0F */
    uint8_t  resource[12];  /* 0x10 */
};

typedef char pokebw_pp_param_size_check[
    sizeof(struct PokebwMmdlParamView) == PARAM_RECORD_SIZE ? 1 : -1];

struct PokebwPlayerMmdlSysArcView {
    uint32_t statusBit;        /* 0x00 */
    uint16_t mmdlMax;          /* 0x04 */
    int16_t  mmdlCount;        /* 0x06 */
    uint16_t sysHeapId;        /* 0x08 */
    uint16_t heapId;           /* 0x0A */
    uint16_t tcbPriority;      /* 0x0C */
    uint8_t  pad_0E[2];        /* 0x0E */
    void    *resArcHandle;     /* 0x10: archive 0x31 (a/0/4/9) */
    void    *objCodeArcHandle; /* 0x14: archive 0x30 (a/0/4/8) */
};

#if defined(__wasm32__) || defined(__ILP32__)
typedef char pokebw_pp_mmdlsys_res_off_check[
    offsetof(struct PokebwPlayerMmdlSysArcView, resArcHandle) == 0x10u ? 1 : -1];
typedef char pokebw_pp_mmdlsys_obj_off_check[
    offsetof(struct PokebwPlayerMmdlSysArcView, objCodeArcHandle) == 0x14u ? 1 : -1];
#endif

struct PokebwStrbufView {
    uint16_t capacity;
    uint16_t length;
    uint32_t magic;
    uint16_t chars[1];
};

struct PokebwMsgBankHeaderView {
    uint16_t langCount;
    uint16_t count;
};

struct PokebwMsgBankView {
    const void *file;
    void       *base;
    uint32_t    cache[2];
    uint32_t    origin;
    void       *stream;
    uint16_t    heapId;
    uint8_t     langIndex;
    uint8_t     resident;
};

struct PokebwVfsBackup {
    uint8_t *data;
    uint32_t size;
    int      valid;
};

static const char *const k_slot_filenames[POKEBW_PP_SLOT_COUNT] = {
    "hero_walk.btx0",
    "hero_bike.btx0",
    "hero_skateboard.btx0",
    "hero_surf.btx0",
    "hero_action_4.btx0",
    "hero_action_5.btx0",
    "hero_action_6.btx0",
    "hero_action_7.btx0",
    "hero_action_8.btx0",
    "hero_action_9.btx0",
    "vanilla_hero_skateboard.btx0",
    "vanilla_heroine_skateboard.btx0",
    "hero_battle_back.ncgr",
    "hero_battle_back.ncbr",
    "hero_battle_back.nclr",
    "hero_battle_front.ncgr",
    "hero_battle_front.ncbr",
    "hero_battle_front.nclr",
    "hero_title.ncgr",
    "hero_title.nclr",
    "skateboard_icon.ncgr",
    "skateboard_icon.nclr",
    "hero_xtrans.ncgr",
    "hero_xtrans.nclr",
    "hero_vs.ncgr",
    "hero_vs.nclr",
    "hero_fly.btx0",
};

static struct PokebwPackSet g_bundled;
static struct PokebwPackSet g_bundled_v2;
static struct PokebwPackSet g_user;

static int      g_registered = 0;
static uint32_t g_bundled_ow_base = 0u;
static uint32_t g_bundled_v2_ow_base = 0u;
static uint32_t g_user_ow_base = 0u;
static char     g_user_path[1024] = "";

static uint16_t g_bike_icon_ncgr = 0u;
static uint16_t g_bike_icon_nclr = 0u;
static int      g_bike_icon_known = 0;

#define FLY_MEMBER_MAX 16

struct PokebwFlyMember {
    uint16_t member;
    uint8_t  is_landing;
    uint8_t  is_female;
    uint8_t  valid;
    uint16_t anim_members[4]; /* trackB (ti=0) or trackC (ti=1) from a/1/1/7 */
    struct PokebwVfsBackup backup;
};

static struct PokebwVfsBackup g_orig_table;
static struct PokebwVfsBackup g_orig_back[3];   /* a/0/7/3 block 0: 0, 1, 7 */
static struct PokebwVfsBackup g_orig_back_f[3]; /* a/0/7/3 block 1: 8, 9, 15 */
static struct PokebwVfsBackup g_orig_front[3];  /* a/0/7/2 block 0: 0, 1, 7 */
static struct PokebwVfsBackup g_orig_front_f[3];/* a/0/7/2 block 1: 8, 9, 15 */
static struct PokebwVfsBackup g_orig_title[2];  /* a/0/3/1: 5, 4 */
static struct PokebwVfsBackup g_orig_menu_f[2]; /* a/0/3/1: 7, 6 (female start menu / GTS pal) */
static struct PokebwVfsBackup g_orig_gts[2];    /* a/0/3/1: 0x0E (male), 0x11 (female) */
static struct PokebwVfsBackup g_orig_menu_meta[8]; /* a/0/3/1: NCER/NANR 0,1, 2,3, 0xC,0xD, 0xF,0x10 */
static struct PokebwVfsBackup g_orig_intro[4];  /* a/1/7/0: 6, 7 (male), 10, 11 (female) */
static struct PokebwVfsBackup g_orig_intro_meta[2]; /* a/1/7/0: NCER 5 (male), 9 (female) */
static struct PokebwVfsBackup g_orig_ow_walk[2];/* a/0/4/9: 6 (male), 9 (female) for ov194 Name Entry */
static struct PokebwVfsBackup g_orig_icon[2];   /* a/0/2/5: lo, hi */
static struct PokebwVfsBackup g_orig_vs[4];     /* a/1/8/0: 0, 1 (NCGR) + 22, 23 (NCLR) */

static uint16_t g_vanilla_ow_pal[2][16];
static int      g_vanilla_ow_pal_valid[2] = { 0, 0 };
static struct PokebwFlyMember g_fly_members[FLY_MEMBER_MAX];
static int      g_fly_member_count = 0;
static int      g_fly_logged = 0;

static int      g_applied_pack_mode = -1;
static int      g_applied_skate_mode = -1;
static int      g_applied_pack_gen = -1;
static char     g_applied_user_path[1024] = "";
static int      g_need_mmdl_refresh = 0;
static int      g_need_res_arc_reopen = 0;
static uint32_t g_pack_version = 1u;

static int  g_in_alloc_string = 0;

/* Weak engine/game references */
extern int         avatar_init(void) POKEBW_PP_WEAK;
extern void       *bw_ds_ptr(uint32_t addr) POKEBW_PP_WEAK;
extern const void *bw_arm9_rodata(uint32_t addr, uint32_t size) POKEBW_PP_WEAK;
extern void        ui_assets_reset(void) POKEBW_PP_WEAK;
extern void        ui_icons_reset(void) POKEBW_PP_WEAK;
extern void        ui_sprites_reset(void) POKEBW_PP_WEAK;
extern void        CLACT_SetActorDrawEnable(void *actor, uint32_t enable) POKEBW_PP_WEAK;
extern void        GX_BeginLoadBGExtPltt(void) POKEBW_PP_WEAK;
extern void        GX_LoadBGExtPltt(const void *pSrc, uint32_t destSlotAddr, uint32_t szByte) POKEBW_PP_WEAK;
extern void        GX_EndLoadBGExtPltt(void) POKEBW_PP_WEAK;

extern char *__real_ov174_LOCAL_TVT_CHARA_Create(char *p, int index) POKEBW_PP_WEAK;
extern void  __real_ov174_LOCAL_TVT_CHARA_Update(uint8_t *p, uint8_t *q) POKEBW_PP_WEAK;

extern void *GAMESYSTEM_GetGameData(const void *gameSystem) POKEBW_PP_WEAK;
extern int   GAMESYSTEM_IsEventActive(void *gameSystem) POKEBW_PP_WEAK;
extern void *GAMESYSTEM_GetGameComm(const void *gameSystem) POKEBW_PP_WEAK;
extern uint32_t WIPE_SYS_EndCheck(void) POKEBW_PP_WEAK;
extern uint32_t GAME_COMM_GetKind(const void *comm) POKEBW_PP_WEAK;
extern uint32_t ov021_FIELDMAP_GetZoneId(void *fieldMap) POKEBW_PP_WEAK;
extern void *ov021_FIELDMAP_GetFieldPlayer(void *fieldMap) POKEBW_PP_WEAK;
extern void *ov021_FIELDMAP_GetMmdlSys(void *fieldMap) POKEBW_PP_WEAK;
extern int   ov021_FIELDMAP_IsEventActive(void *fieldMap) POKEBW_PP_WEAK;
extern void *ov021_FIELD_PLAYER_GetMmdl(void *player) POKEBW_PP_WEAK;
extern uint32_t ov021_FIELD_PLAYER_CheckMoveBusy(void *player) POKEBW_PP_WEAK;
extern uint16_t ov010_FLDMMDL_GetObjCode(void *mmdl) POKEBW_PP_WEAK;
extern void     ov010_FLDMMDL_ChangeObjCode(void *mmdl, uint32_t objCode) POKEBW_PP_WEAK;
extern void     ov010_FLDMMDL_SysWaitBlActResLoad(void *sys) POKEBW_PP_WEAK;
extern void    *ov010_FLDMMDL_SysGetBlActCont(void *sys) POKEBW_PP_WEAK;
extern int      ov010_FLDMMDL_CheckSameObjCodeOther(void *mmdl, uint32_t objCode) POKEBW_PP_WEAK;
extern int      ov021_FLDMMDL_BLACT_FindRes(void *cont, uint32_t code, uint16_t *slotIndex, uint16_t *flags) POKEBW_PP_WEAK;
extern int      ov021_FLDMMDL_BLACT_CancelReservedRes(void *cont, uint32_t code) POKEBW_PP_WEAK;
extern void     ov021_FLDMMDL_BLACT_DeleteRes(void *cont, uint16_t code) POKEBW_PP_WEAK;
extern void    *ARC_TOOL_CreateHandle(uint32_t archiveID, uint32_t heapID) POKEBW_PP_WEAK;
extern void     ARC_TOOL_DeleteHandle(void *handle) POKEBW_PP_WEAK;

extern void *STRBUF_Create(uint32_t capacity, uint32_t heapId) POKEBW_PP_WEAK;
extern void  STRBUF_Delete(void *strbuf) POKEBW_PP_WEAK;
extern uint16_t *STRBUF_GetChars(void *strbuf) POKEBW_PP_WEAK;
extern void  STRBUF_SetChars(void *strbuf, const void *srcChars, uint32_t charCount) POKEBW_PP_WEAK;

extern void *__real_MSGDATA_AllocString(void *bank, uint32_t index);
extern void  __real_MSGDATA_ReadUnits(void *bank, uint32_t msgIndex, uint16_t *str, uint32_t maxLen);

static uint16_t rd16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr16_le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static int parse_btx_tex_size(const uint8_t *btx, uint32_t n, uint8_t *out_tex_size)
{
    uint32_t tex_off = 0u, tex0_avail, td_off, td_avail, ofs_entries;
    uint16_t params;
    uint32_t s_code, t_code;

    if (btx == NULL || n < 0x54u) {
        return 0;
    }
    if (memcmp(btx, "TEX0", 4) == 0) {
        tex_off = 0u;
    } else if (memcmp(btx, "BTX0", 4) == 0) {
        uint32_t sec_off = rd32_le(btx + 0x10u);
        if (sec_off >= 0x10u && sec_off + 0x3Cu <= n &&
            memcmp(btx + sec_off, "TEX0", 4) == 0) {
            tex_off = sec_off;
        } else {
            uint16_t hdr_size = rd16_le(btx + 0x0Cu);
            uint32_t nblk = rd16_le(btx + 0x0Eu);
            uint32_t i;
            if (hdr_size < 0x10u || nblk == 0u) {
                return 0;
            }
            for (i = 0u; i < nblk && hdr_size + (i + 1u) * 4u <= n; i++) {
                uint32_t blk_off = rd32_le(btx + hdr_size + i * 4u);
                if (blk_off + 4u <= n && memcmp(btx + blk_off, "TEX0", 4) == 0) {
                    tex_off = blk_off;
                    break;
                }
            }
            if (tex_off == 0u) {
                return 0;
            }
        }
    } else {
        return 0;
    }

    if (tex_off + 0x3Cu > n) {
        return 0;
    }
    tex0_avail = n - tex_off;
    td_off = rd16_le(btx + tex_off + 0x0Eu);
    if (td_off < 0x3Cu || td_off + 24u > tex0_avail) {
        return 0;
    }
    td_avail = tex0_avail - td_off;
    ofs_entries = rd16_le(btx + tex_off + td_off + 6u);
    if (ofs_entries < 8u || ofs_entries + 8u > td_avail) {
        return 0;
    }
    params = rd16_le(btx + tex_off + td_off + ofs_entries + 6u);
    s_code = (params >> 4) & 7u;
    t_code = (params >> 7) & 7u;
    if ((8u << s_code) < 32u || (8u << t_code) < 32u) {
        return 0;
    }
    *out_tex_size = (uint8_t)(s_code * 8u + t_code);
    return 1;
}

static uint8_t *read_raw_file(const char *path, uint32_t *out_size)
{
    FILE *f;
    long sz;
    uint8_t *buf;

    if (path == NULL || path[0] == '\0') {
        return NULL;
    }
    f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    sz = ftell(f);
    if (sz <= 0 || (uint64_t)sz > BWPP_MAX_FILE) {
        fclose(f);
        return NULL;
    }
    rewind(f);
    buf = (uint8_t *)malloc((size_t)sz);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1u, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *out_size = (uint32_t)sz;
    return buf;
}

static void free_pack_set(struct PokebwPackSet *set)
{
    uint32_t i;
    for (i = 0u; i < POKEBW_PP_SLOT_COUNT; i++) {
        free(set->slots[i].data);
        set->slots[i].data = NULL;
        set->slots[i].size = 0u;
        set->slots[i].ow_has_tex = 0u;
        set->slots[i].ow_tex_size = 0u;
    }
    set->loaded = 0;
}

static int load_bwpp_file(const char *path, struct PokebwPackSet *set)
{
    uint32_t fsize = 0u, count, i;
    uint8_t *raw;

    raw = read_raw_file(path, &fsize);
    if (raw == NULL) {
        return -1;
    }
    if (fsize < BWPP_HEADER_SIZE ||
        raw[0] != BWPP_MAGIC_0 || raw[1] != BWPP_MAGIC_1 ||
        raw[2] != BWPP_MAGIC_2 || raw[3] != BWPP_MAGIC_3 ||
        rd16_le(raw + 4u) != BWPP_VERSION) {
        free(raw);
        return -1;
    }
    count = rd16_le(raw + 6u);
    if (BWPP_HEADER_SIZE + count * BWPP_ENTRY_SIZE > fsize) {
        free(raw);
        return -1;
    }

    for (i = 0u; i < count; i++) {
        const uint8_t *ent = raw + BWPP_HEADER_SIZE + i * BWPP_ENTRY_SIZE;
        uint16_t slot = rd16_le(ent + 0u);
        uint32_t doff = rd32_le(ent + 4u);
        uint32_t dsz = rd32_le(ent + 8u);
        uint8_t *copy;

        if (slot >= POKEBW_PP_SLOT_COUNT || dsz == 0u ||
            (uint64_t)doff + (uint64_t)dsz > fsize) {
            continue;
        }
        copy = (uint8_t *)malloc(dsz);
        if (copy == NULL) {
            continue;
        }
        memcpy(copy, raw + doff, dsz);
        free(set->slots[slot].data);
        set->slots[slot].data = copy;
        set->slots[slot].size = dsz;
        if (slot < POKEBW_PP_OW_SLOTS) {
            set->slots[slot].ow_has_tex = (uint8_t)parse_btx_tex_size(
                copy, dsz, &set->slots[slot].ow_tex_size);
        }
        set->loaded = 1;
    }

    free(raw);
    return set->loaded ? 0 : -1;
}

static int load_pack_from_dir_or_file(const char *path, struct PokebwPackSet *set)
{
    uint32_t i;
    char child[1200];

    free_pack_set(set);
    if (path == NULL || path[0] == '\0') {
        return -1;
    }

    /* Direct .bwpp file */
    if (load_bwpp_file(path, set) == 0) {
        return 0;
    }

    /* <dir>/pack.bwpp */
    snprintf(child, sizeof(child), "%s/pack.bwpp", path);
    if (load_bwpp_file(child, set) == 0) {
        return 0;
    }

    /* Loose slot files inside <dir>/ */
    for (i = 0u; i < POKEBW_PP_SLOT_COUNT; i++) {
        uint32_t dsz = 0u;
        uint8_t *copy;
        snprintf(child, sizeof(child), "%s/%s", path, k_slot_filenames[i]);
        copy = read_raw_file(child, &dsz);
        if (copy == NULL) {
            continue;
        }
        set->slots[i].data = copy;
        set->slots[i].size = dsz;
        if (i < POKEBW_PP_OW_SLOTS) {
            set->slots[i].ow_has_tex = (uint8_t)parse_btx_tex_size(
                copy, dsz, &set->slots[i].ow_tex_size);
        }
        set->loaded = 1;
    }
    return set->loaded ? 0 : -1;
}

static uint32_t count_loaded_slots(const struct PokebwPackSet *set)
{
    uint32_t i, cnt = 0u;
    for (i = 0u; i < POKEBW_PP_SLOT_COUNT; i++) {
        if (set->slots[i].data != NULL && set->slots[i].size > 0u) {
            cnt++;
        }
    }
    return cnt;
}

static int try_load_pack_path(const char *path, struct PokebwPackSet *out)
{
    if (path != NULL && path[0] != '\0' && load_bwpp_file(path, out) == 0) {
        fprintf(stderr, "eidos: player_pack: loaded %s (%u slots)\n",
                path, (unsigned)count_loaded_slots(out));
        return 1;
    }
    return 0;
}

static void find_and_load_bundled_bwpp_named(
    const char *env_var, const char *filename, struct PokebwPackSet *out)
{
    const char *env = (env_var != NULL) ? getenv(env_var) : NULL;
    const char *save_dir = bw_save_dir();
    const char *root = bw_data_root();
    char cand[1024];
    char p[1152];

    if (try_load_pack_path(env, out)) {
        return;
    }
#if defined(__wasm__)
    if (bw_host_os_path(BW_HOST_PATH_APP_HOME, cand, sizeof(cand)) == 0 && cand[0] != '\0') {
        snprintf(p, sizeof(p), "%s/%s", cand, filename);
        if (try_load_pack_path(p, out)) {
            return;
        }
    }
#endif
    if (save_dir != NULL && save_dir[0] != '\0') {
        snprintf(p, sizeof(p), "%s/%s", save_dir, filename);
        if (try_load_pack_path(p, out)) {
            return;
        }
    }
#if defined(__wasm__)
    if (bw_host_os_path(BW_HOST_PATH_SAVE_DIR, cand, sizeof(cand)) == 0 && cand[0] != '\0') {
        snprintf(p, sizeof(p), "%s/%s", cand, filename);
        if (try_load_pack_path(p, out)) {
            return;
        }
    }
#endif
    (void)cand;
    if (root != NULL && root[0] != '\0') {
        snprintf(p, sizeof(p), "%s/%s", root, filename);
        if (try_load_pack_path(p, out)) {
            return;
        }
        snprintf(p, sizeof(p), "%s/../%s", root, filename);
        if (try_load_pack_path(p, out)) {
            return;
        }
        snprintf(p, sizeof(p), "%s/../../%s", root, filename);
        if (try_load_pack_path(p, out)) {
            return;
        }
    }
    fprintf(stderr, "eidos: player_pack: bundled %s not found\n", filename);
}

static void backup_arc_member(const char *arc_path, uint32_t member, struct PokebwVfsBackup *out)
{
    BwArcFile arc;
    long n;
    uint8_t *buf;

    if (out == NULL || out->valid) {
        return;
    }
    if (bw_arc_open(&arc, arc_path) != 0) {
        return;
    }
    n = (member < arc.count) ? bw_arc_member_size(&arc, member) : -1;
    if (n > 0) {
        buf = (uint8_t *)malloc((size_t)n);
        if (buf != NULL && bw_arc_read_member(&arc, member, buf, (uint32_t)n) == n) {
            out->data = buf;
            out->size = (uint32_t)n;
            out->valid = 1;
        } else {
            free(buf);
        }
    }
    bw_arc_close(&arc);
}

static void push_ow_set_to_vfs(struct PokebwPackSet *set, uint32_t base_member)
{
    uint32_t i;
    int any = 0;

    for (i = 0u; i < POKEBW_PP_OW_SLOTS; i++) {
        set->slots[i].ow_member = (uint16_t)(base_member + i);
        if (set->slots[i].data != NULL && set->slots[i].size > 0u) {
            if (bw_vfs_mem_set("", "a/0/4/9", base_member + i,
                               set->slots[i].data, set->slots[i].size) == 0) {
                any = 1;
            }
        }
    }
    if (any) {
        bw_vfs_flush_path("a/0/4/9");
    }
}

static const struct PokebwPackSlot *pick_slot(int pack_mode, uint32_t slot)
{
    if (slot >= POKEBW_PP_SLOT_COUNT) {
        return NULL;
    }
    if (pack_mode >= 3) {
        if (g_user.slots[slot].data != NULL && g_user.slots[slot].size > 0u) {
            return &g_user.slots[slot];
        }
        return NULL;
    }
    if (pack_mode == 2 && g_bundled_v2.slots[slot].data != NULL && g_bundled_v2.slots[slot].size > 0u) {
        return &g_bundled_v2.slots[slot];
    }
    if (pack_mode >= 1 && g_bundled.slots[slot].data != NULL && g_bundled.slots[slot].size > 0u) {
        return &g_bundled.slots[slot];
    }
    return NULL;
}

static int slot_is_64x64(const struct PokebwPackSlot *s)
{
    if (s == NULL || !s->ow_has_tex) {
        return 0;
    }
    return ((s->ow_tex_size >> 3) & 7u) >= 3u && (s->ow_tex_size & 7u) >= 3u;
}

static const struct PokebwPackSlot *pick_ow_slot_for_objcode(
    uint32_t objCode, int pack_mode, int skate_mode)
{
    const struct PokebwPackSlot *s = NULL;

    switch (objCode) {
    case 1u: /* Male Walk / Run */
    case 4u: /* Female Walk / Run (uses Custom Boy when pack_mode > 0) */
        if (pack_mode > 0) {
            s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_WALK);
        }
        break;
    case 2u: /* Male Cycle / Skateboard */
        if (pack_mode > 0 && skate_mode) {
            s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_SKATEBOARD);
            if (s == NULL && g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HERO_SKATE].data != NULL) {
                s = &g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HERO_SKATE];
            }
            if (s == NULL) {
                s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BIKE);
            }
        } else if (pack_mode > 0) {
            s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BIKE);
        } else if (skate_mode) {
            if (g_user.slots[POKEBW_PP_SLOT_VANILLA_HERO_SKATE].data != NULL) {
                s = &g_user.slots[POKEBW_PP_SLOT_VANILLA_HERO_SKATE];
            } else if (g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HERO_SKATE].data != NULL) {
                s = &g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HERO_SKATE];
            }
        }
        break;
    case 5u: /* Female Cycle / Skateboard */
        if (pack_mode > 0 && skate_mode) {
            s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_SKATEBOARD);
            if (s == NULL && g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HEROINE_SKATE].data != NULL) {
                s = &g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HEROINE_SKATE];
            }
            if (s == NULL) {
                s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BIKE);
            }
        } else if (pack_mode > 0) {
            s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BIKE);
        } else if (skate_mode) {
            if (g_user.slots[POKEBW_PP_SLOT_VANILLA_HEROINE_SKATE].data != NULL) {
                s = &g_user.slots[POKEBW_PP_SLOT_VANILLA_HEROINE_SKATE];
            } else if (g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HEROINE_SKATE].data != NULL) {
                s = &g_bundled.slots[POKEBW_PP_SLOT_VANILLA_HEROINE_SKATE];
            }
        }
        break;
    case 3u:    /* Male Surf / Dive */
    case 6u:    /* Female Surf / Dive */
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_SURF);
        break;
    case 0x88u: /* Hero Item-get / action 4 */
    case 0x89u: /* Heroine Item-get / action 4 */
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION4);
        break;
    case 0x8Au: /* Hero Save / Report (32x32, form slot 5) */
    case 0x8Bu: /* Heroine Save / Report (32x32, form slot 5) */
        if (pack_mode > 0) {
            s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION5);
            if (slot_is_64x64(s)) {
                /* Legacy user pack safety: never bind 64x64 fishing sheet to 32x32 Save slot */
                const struct PokebwPackSlot *s8 = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION8);
                if (s8 != NULL && !slot_is_64x64(s8)) {
                    s = s8;
                } else {
                    s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION4);
                }
            }
        }
        break;
    case 0x8Cu:
    case 0x8Du:
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION6);
        break;
    case 0x9Eu:
    case 0x9Fu:
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION7);
        break;
    case 0xA0u: /* Hero Fishing (64x64, form slot 8) */
    case 0xA1u: /* Heroine Fishing (64x64, form slot 8) */
        if (pack_mode > 0) {
            s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION8);
            if (!slot_is_64x64(s)) {
                /* Legacy user pack safety: fall back to ACTION5 if it holds the 64x64 fishing sheet */
                const struct PokebwPackSlot *s5 = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION5);
                if (slot_is_64x64(s5)) {
                    s = s5;
                }
            }
        }
        break;
    case 0x9Cu: /* Hero Sweet Scent / HM (32x32, form slot 9) */
    case 0x9Du: /* Heroine Sweet Scent / HM (32x32, form slot 9) */
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION9);
        break;
    default:
        break;
    }
    return s;
}

static void apply_vfs_member(
    const char *arc, uint32_t member,
    const struct PokebwPackSlot *override_slot,
    const struct PokebwVfsBackup *backup)
{
    if (override_slot != NULL && override_slot->data != NULL && override_slot->size > 0u) {
        (void)bw_vfs_mem_set("", arc, member, override_slot->data, override_slot->size);
    } else if (backup != NULL && backup->valid && backup->data != NULL) {
        (void)bw_vfs_mem_set("", arc, member, backup->data, backup->size);
    }
}

/*
 * Wrap raw uncompressed RGCN blobs into valid DS LZ10 (0x10 header + 0x00 literal
 * flag blocks) at runtime so user-supplied uncompressed .ncgr/.ncbr packs never
 * cause ARC_UTIL_LoadMember(..., decompress=1) to misinterpret "RGCN" as 5.1 MB.
 */
static void apply_vfs_member_lz10(
    const char *arc, uint32_t member,
    const struct PokebwPackSlot *override_slot,
    const struct PokebwVfsBackup *backup)
{
    if (override_slot != NULL && override_slot->data != NULL && override_slot->size > 0u) {
        const uint8_t *src = override_slot->data;
        uint32_t sz = override_slot->size;
        if (sz >= 4u && memcmp(src, "RGCN", 4) == 0 && sz < (1u << 24)) {
            uint32_t blocks = (sz + 7u) / 8u;
            uint32_t out_sz = 4u + sz + blocks;
            uint8_t *lz = (uint8_t *)malloc(out_sz);
            if (lz != NULL) {
                uint32_t s = 0u, d = 4u;
                lz[0] = 0x10u;
                lz[1] = (uint8_t)(sz & 0xFFu);
                lz[2] = (uint8_t)((sz >> 8) & 0xFFu);
                lz[3] = (uint8_t)((sz >> 16) & 0xFFu);
                while (s < sz) {
                    uint32_t chunk = sz - s;
                    if (chunk > 8u) chunk = 8u;
                    lz[d++] = 0x00u;
                    memcpy(lz + d, src + s, chunk);
                    s += chunk;
                    d += chunk;
                }
                (void)bw_vfs_mem_set("", arc, member, lz, d);
                free(lz);
                return;
            }
        }
        (void)bw_vfs_mem_set("", arc, member, src, sz);
    } else if (backup != NULL && backup->valid && backup->data != NULL) {
        (void)bw_vfs_mem_set("", arc, member, backup->data, backup->size);
    }
}

/* Forward declarations for runtime asset patchers defined below */
static uint8_t *decompress_lz10_buf(const uint8_t *src, uint32_t src_len, uint32_t *out_len);
static const uint8_t *find_nitro_section(const uint8_t *buf, uint32_t size, const char *magic, uint32_t *out_sec_size);
static void apply_fly_name_menu_intro_patches(int pack_mode);

static uint8_t *wrap_lz10_literal(const uint8_t *src, uint32_t sz, uint32_t *out_sz)
{
    uint32_t blocks, total, s = 0u, d = 4u;
    uint8_t *lz;
    if (src == NULL || sz == 0u || sz >= (1u << 24)) {
        return NULL;
    }
    blocks = (sz + 7u) / 8u;
    total = 4u + sz + blocks;
    lz = (uint8_t *)malloc(total);
    if (lz == NULL) {
        return NULL;
    }
    lz[0] = 0x10u;
    lz[1] = (uint8_t)(sz & 0xFFu);
    lz[2] = (uint8_t)((sz >> 8) & 0xFFu);
    lz[3] = (uint8_t)((sz >> 16) & 0xFFu);
    while (s < sz) {
        uint32_t chunk = sz - s;
        if (chunk > 8u) chunk = 8u;
        lz[d++] = 0x00u;
        memcpy(lz + d, src + s, chunk);
        s += chunk;
        d += chunk;
    }
    *out_sz = d;
    return lz;
}

static void apply_non_ow_vfs(int pack_mode, int skate_mode)
{
    static const uint16_t k_player_codes[18] = {
        1u, 2u, 3u, 4u, 5u, 6u,
        0x88u, 0x89u, 0x8Au, 0x8Bu, 0x8Cu, 0x8Du,
        0x9Cu, 0x9Du, 0x9Eu, 0x9Fu, 0xA0u, 0xA1u
    };
    const struct PokebwPackSlot *icon_ncgr = NULL;
    const struct PokebwPackSlot *icon_nclr = NULL;

    /* Battle Back (a/0/7/3: block 0 members 0,1,7 + block 1 members 8,9,15) */
    apply_vfs_member_lz10("a/0/7/3", 0u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BACK_NCGR), &g_orig_back[0]);
    apply_vfs_member_lz10("a/0/7/3", 1u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BACK_NCBR), &g_orig_back[1]);
    apply_vfs_member     ("a/0/7/3", 7u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BACK_NCLR), &g_orig_back[2]);
    apply_vfs_member_lz10("a/0/7/3", 8u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BACK_NCGR), &g_orig_back_f[0]);
    apply_vfs_member_lz10("a/0/7/3", 9u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BACK_NCBR), &g_orig_back_f[1]);
    apply_vfs_member     ("a/0/7/3", 15u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_BACK_NCLR), &g_orig_back_f[2]);
    bw_vfs_flush_path("a/0/7/3");

    /* Battle Front / Trainer Card (a/0/7/2: block 0 members 0,1,7 + block 1 members 8,9,15) */
    apply_vfs_member_lz10("a/0/7/2", 0u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCGR), &g_orig_front[0]);
    apply_vfs_member_lz10("a/0/7/2", 1u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCBR), &g_orig_front[1]);
    apply_vfs_member     ("a/0/7/2", 7u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCLR), &g_orig_front[2]);
    apply_vfs_member_lz10("a/0/7/2", 8u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCGR), &g_orig_front_f[0]);
    apply_vfs_member_lz10("a/0/7/2", 9u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCBR), &g_orig_front_f[1]);
    apply_vfs_member     ("a/0/7/2", 15u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCLR), &g_orig_front_f[2]);
    bw_vfs_flush_path("a/0/7/2");

    g_pack_version++;

    /* Fly (a/1/1/5), Name Entry (a/0/4/9 6/9), Start Menu/GTS (a/0/3/1), New Game Intro (a/1/7/0) */
    apply_fly_name_menu_intro_patches(pack_mode);

    /* Explicit user-pack override for DS-mode Start Menu male sprite (a/0/3/1: 5 NCGR, 4 NCLR) */
    if (pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_TITLE_NCGR) != NULL) {
        apply_vfs_member("a/0/3/1", 5u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_TITLE_NCGR), &g_orig_title[0]);
        apply_vfs_member("a/0/3/1", 4u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_TITLE_NCLR), &g_orig_title[1]);
        bw_vfs_flush_path("a/0/3/1");
    }

    /* VS Cut-In mugshot (ov021 FLD3D_CI a/1/8/0: 0,1 LZ10 NCGR + 22,23 NCLR) */
    apply_vfs_member_lz10("a/1/8/0", 0u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_VS_NCGR), &g_orig_vs[0]);
    apply_vfs_member_lz10("a/1/8/0", 1u,  pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_VS_NCGR), &g_orig_vs[1]);
    apply_vfs_member     ("a/1/8/0", 22u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_VS_NCLR), &g_orig_vs[2]);
    apply_vfs_member     ("a/1/8/0", 23u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_VS_NCLR), &g_orig_vs[3]);
    bw_vfs_flush_path("a/1/8/0");

    /* Bag Bicycle -> Skateboard Icon (a/0/2/5) */
    if (g_bike_icon_known) {
        if (skate_mode) {
            icon_ncgr = pick_slot(pack_mode > 0 ? pack_mode : 1, POKEBW_PP_SLOT_SKATEBOARD_ICON_NCGR);
            icon_nclr = pick_slot(pack_mode > 0 ? pack_mode : 1, POKEBW_PP_SLOT_SKATEBOARD_ICON_NCLR);
            if (icon_ncgr == NULL || icon_nclr == NULL) {
                icon_ncgr = pick_slot(2, POKEBW_PP_SLOT_SKATEBOARD_ICON_NCGR);
                icon_nclr = pick_slot(2, POKEBW_PP_SLOT_SKATEBOARD_ICON_NCLR);
            }
            if (icon_ncgr == NULL || icon_nclr == NULL) {
                icon_ncgr = pick_slot(1, POKEBW_PP_SLOT_SKATEBOARD_ICON_NCGR);
                icon_nclr = pick_slot(1, POKEBW_PP_SLOT_SKATEBOARD_ICON_NCLR);
            }
        }
        apply_vfs_member("a/0/2/5", g_bike_icon_ncgr, icon_ncgr, &g_orig_icon[0]);
        apply_vfs_member("a/0/2/5", g_bike_icon_nclr, icon_nclr, &g_orig_icon[1]);
        bw_vfs_flush_path("a/0/2/5");
    }

    /* Update a/0/4/8 player rows so One-Screen world & newly opened maps match. */
    if (g_orig_table.valid && g_orig_table.data != NULL && g_orig_table.size > 4u) {
        uint8_t *patched = (uint8_t *)malloc(g_orig_table.size);
        if (patched != NULL) {
            uint32_t rows = (g_orig_table.size - 4u) / PARAM_RECORD_SIZE;
            size_t k;
            memcpy(patched, g_orig_table.data, g_orig_table.size);
            for (k = 0u; k < sizeof(k_player_codes) / sizeof(k_player_codes[0]); k++) {
                uint32_t code = k_player_codes[k];
                const struct PokebwPackSlot *s = pick_ow_slot_for_objcode(code, pack_mode, skate_mode);
                if (s != NULL && code < rows) {
                    struct PokebwMmdlParamView *row =
                        (struct PokebwMmdlParamView *)(patched + 4u + code * PARAM_RECORD_SIZE);
                    wr16_le(row->resource, s->ow_member);
                    if (s->ow_has_tex) {
                        row->texSize = s->ow_tex_size;
                    }
                }
            }
            (void)bw_vfs_mem_set("", "a/0/4/8", 0u, patched, g_orig_table.size);
            bw_vfs_flush_path("a/0/4/8");
            free(patched);
        }
    }

    if (ui_assets_reset != NULL) {
        ui_assets_reset();
    } else {
        if (ui_icons_reset != NULL) ui_icons_reset();
        if (ui_sprites_reset != NULL) ui_sprites_reset();
    }
}

int pokebw_player_pack_register(void)
{
    BwArcFile arc_spr;
    char user_path[1024];

    if (g_registered) {
        return 0;
    }
    g_registered = 1;

    memset(&g_bundled, 0, sizeof(g_bundled));
    memset(&g_bundled_v2, 0, sizeof(g_bundled_v2));
    memset(&g_user, 0, sizeof(g_user));
    user_path[0] = '\0';

    if (bw_arc_open(&arc_spr, "a/0/4/9") == 0) {
        g_bundled_ow_base = arc_spr.count;
        bw_arc_close(&arc_spr);
    } else {
        g_bundled_ow_base = 800u;
    }
    g_bundled_v2_ow_base = g_bundled_ow_base + POKEBW_PP_OW_SLOTS;
    g_user_ow_base = g_bundled_v2_ow_base + POKEBW_PP_OW_SLOTS;

    /* Ensure engine/avatar caches vanilla Hilbert/Hilda palettes before any VFS override */
    if (avatar_init != NULL) {
        (void)avatar_init();
    }

    /* Back up vanilla assets so toggling back to Vanilla/Bicycle is lossless */
    backup_arc_member("a/0/4/8", 0u, &g_orig_table);
    backup_arc_member("a/0/4/9", 6u, &g_orig_ow_walk[0]);
    backup_arc_member("a/0/4/9", 9u, &g_orig_ow_walk[1]);
    backup_arc_member("a/0/7/3", 0u,  &g_orig_back[0]);
    backup_arc_member("a/0/7/3", 1u,  &g_orig_back[1]);
    backup_arc_member("a/0/7/3", 7u,  &g_orig_back[2]);
    backup_arc_member("a/0/7/3", 8u,  &g_orig_back_f[0]);
    backup_arc_member("a/0/7/3", 9u,  &g_orig_back_f[1]);
    backup_arc_member("a/0/7/3", 15u, &g_orig_back_f[2]);
    backup_arc_member("a/0/7/2", 0u,  &g_orig_front[0]);
    backup_arc_member("a/0/7/2", 1u,  &g_orig_front[1]);
    backup_arc_member("a/0/7/2", 7u,  &g_orig_front[2]);
    backup_arc_member("a/0/7/2", 8u,  &g_orig_front_f[0]);
    backup_arc_member("a/0/7/2", 9u,  &g_orig_front_f[1]);
    backup_arc_member("a/0/7/2", 15u, &g_orig_front_f[2]);
    backup_arc_member("a/0/3/1", 5u, &g_orig_title[0]);
    backup_arc_member("a/0/3/1", 4u, &g_orig_title[1]);
    backup_arc_member("a/0/3/1", 7u, &g_orig_menu_f[0]);
    backup_arc_member("a/0/3/1", 6u, &g_orig_menu_f[1]);
    backup_arc_member("a/0/3/1", 0x0Eu, &g_orig_gts[0]);
    backup_arc_member("a/0/3/1", 0x11u, &g_orig_gts[1]);
    backup_arc_member("a/0/3/1", 0u,    &g_orig_menu_meta[0]);
    backup_arc_member("a/0/3/1", 1u,    &g_orig_menu_meta[1]);
    backup_arc_member("a/0/3/1", 2u,    &g_orig_menu_meta[2]);
    backup_arc_member("a/0/3/1", 3u,    &g_orig_menu_meta[3]);
    backup_arc_member("a/0/3/1", 0x0Cu, &g_orig_menu_meta[4]);
    backup_arc_member("a/0/3/1", 0x0Du, &g_orig_menu_meta[5]);
    backup_arc_member("a/0/3/1", 0x0Fu, &g_orig_menu_meta[6]);
    backup_arc_member("a/0/3/1", 0x10u, &g_orig_menu_meta[7]);
    backup_arc_member("a/1/7/0", 6u,  &g_orig_intro[0]);
    backup_arc_member("a/1/7/0", 7u,  &g_orig_intro[1]);
    backup_arc_member("a/1/7/0", 10u, &g_orig_intro[2]);
    backup_arc_member("a/1/7/0", 11u, &g_orig_intro[3]);
    backup_arc_member("a/1/7/0", 5u,  &g_orig_intro_meta[0]);
    backup_arc_member("a/1/7/0", 9u,  &g_orig_intro_meta[1]);
    backup_arc_member("a/1/8/0", 0u,  &g_orig_vs[0]);
    backup_arc_member("a/1/8/0", 1u,  &g_orig_vs[1]);
    backup_arc_member("a/1/8/0", 22u, &g_orig_vs[2]);
    backup_arc_member("a/1/8/0", 23u, &g_orig_vs[3]);

    /* Extract vanilla Hilbert/Hilda overworld 16-color BGR555 palettes for Fly texture matching */
    {
        int vi;
        for (vi = 0; vi < 2; vi++) {
            const uint8_t *btx = g_orig_ow_walk[vi].data;
            uint32_t sz = g_orig_ow_walk[vi].size;
            uint32_t tex_off = 0u;
            if (!g_orig_ow_walk[vi].valid || btx == NULL || sz < 0x54u) {
                continue;
            }
            if (memcmp(btx, "TEX0", 4) == 0) {
                tex_off = 0u;
            } else if (memcmp(btx, "BTX0", 4) == 0) {
                uint32_t sec = rd32_le(btx + 0x10u);
                if (sec >= 0x10u && sec + 0x3Cu <= sz && memcmp(btx + sec, "TEX0", 4) == 0) {
                    tex_off = sec;
                }
            }
            if (tex_off + 0x3Cu <= sz) {
                uint32_t pal_ofs = tex_off + rd32_le(btx + tex_off + 0x38u);
                if (pal_ofs + 32u <= sz) {
                    int c;
                    for (c = 0; c < 16; c++) {
                        g_vanilla_ow_pal[vi][c] = rd16_le(btx + pal_ofs + (uint32_t)c * 2u);
                    }
                    g_vanilla_ow_pal_valid[vi] = 1;
                }
            }
        }
    }

    /* Discover HM Fly cut-in BMD0/TEX0 members from a/1/1/7 (sequences 11, 12, 18, 19) */
    {
        static const struct { uint32_t seq_id; uint8_t is_landing; uint8_t is_female; } k_fly_seqs[4] = {
            { 11u, 0u, 0u }, /* male takeoff */
            { 12u, 1u, 0u }, /* male landing */
            { 18u, 0u, 1u }, /* female takeoff */
            { 19u, 1u, 1u }, /* female landing */
        };
        BwArcFile arc_seq;
        g_fly_member_count = 0;
        memset(g_fly_members, 0, sizeof(g_fly_members));
        if (bw_arc_open(&arc_seq, "a/1/1/7") == 0) {
            size_t si;
            for (si = 0u; si < 4u; si++) {
                uint32_t seq_id = k_fly_seqs[si].seq_id;
                uint8_t rec[36];
                int ti;
                if (seq_id >= arc_seq.count) continue;
                if (bw_arc_read_member(&arc_seq, seq_id, rec, sizeof(rec)) < 36) continue;
                fprintf(stderr,
                        "eidos: player_pack: a/1/1/7[%u] eff=%u A=[%u,%u] B=[%u,%u,%u,%u] C=[%u,%u,%u,%u]\n",
                        (unsigned)seq_id,
                        (unsigned)rd32_le(rec + 0u),
                        (unsigned)rd16_le(rec + 8u),  (unsigned)rd16_le(rec + 10u),
                        (unsigned)rd16_le(rec + 16u), (unsigned)rd16_le(rec + 18u),
                        (unsigned)rd16_le(rec + 20u), (unsigned)rd16_le(rec + 22u),
                        (unsigned)rd16_le(rec + 24u), (unsigned)rd16_le(rec + 26u),
                        (unsigned)rd16_le(rec + 28u), (unsigned)rd16_le(rec + 30u));
                for (ti = 0; ti < 2; ti++) {
                    uint16_t mid = rd16_le(rec + 8u + (uint32_t)ti * 2u);
                    uint32_t anim_base = (ti == 0) ? 16u : 24u;
                    int exists = -1, ei, ai;
                    if (mid == 0xFFFFu) continue;
                    for (ei = 0; ei < g_fly_member_count; ei++) {
                        if (g_fly_members[ei].member == mid) {
                            exists = ei;
                            break;
                        }
                    }
                    if (exists >= 0) {
                        for (ai = 0; ai < 4; ai++) {
                            uint16_t amid = rd16_le(rec + anim_base + (uint32_t)ai * 2u);
                            if (g_fly_members[exists].anim_members[ai] == 0xFFFFu && amid != 0xFFFFu) {
                                g_fly_members[exists].anim_members[ai] = amid;
                            }
                        }
                    } else if (g_fly_member_count < FLY_MEMBER_MAX) {
                        struct PokebwFlyMember *fm = &g_fly_members[g_fly_member_count++];
                        fm->member = mid;
                        fm->is_landing = k_fly_seqs[si].is_landing;
                        fm->is_female = k_fly_seqs[si].is_female;
                        for (ai = 0; ai < 4; ai++) {
                            fm->anim_members[ai] = rd16_le(rec + anim_base + (uint32_t)ai * 2u);
                        }
                        backup_arc_member("a/1/1/5", mid, &fm->backup);
                        fm->valid = (uint8_t)fm->backup.valid;
                        fprintf(stderr, "eidos: player_pack: fly seq %u trackA[%d] -> a/1/1/5[%u] (%s/%s, %u bytes)\n",
                                (unsigned)seq_id, ti, (unsigned)mid,
                                fm->is_female ? "female" : "male",
                                fm->is_landing ? "land" : "takeoff",
                                (unsigned)fm->backup.size);
                    }
                }
            }
            bw_arc_close(&arc_seq);
        }
    }

    if (bw_arm9_rodata != NULL) {
        const uint8_t *tab = (const uint8_t *)bw_arm9_rodata(
            ITEM_TABLE_ADDR, ITEM_LAST_VANILLA * 4u);
        if (tab != NULL) {
            g_bike_icon_ncgr = rd16_le(tab + ITEM_BICYCLE_ID * 4u);
            g_bike_icon_nclr = rd16_le(tab + ITEM_BICYCLE_ID * 4u + 2u);
            g_bike_icon_known = 1;
            backup_arc_member("a/0/2/5", g_bike_icon_ncgr, &g_orig_icon[0]);
            backup_arc_member("a/0/2/5", g_bike_icon_nclr, &g_orig_icon[1]);
        }
    }

    /* Load optional bundled packs (v3 Slim + v2 Classic) and active user pack (if selected) */
    find_and_load_bundled_bwpp_named("BW_PLAYER_SPRITE_PACK", "pokebw_player_sprites.bwpp", &g_bundled);
    if (g_bundled.loaded) {
        push_ow_set_to_vfs(&g_bundled, g_bundled_ow_base);
    }
    find_and_load_bundled_bwpp_named("BW_PLAYER_SPRITE_PACK_V2", "pokebw_player_sprites_v2.bwpp", &g_bundled_v2);
    if (g_bundled_v2.loaded) {
        push_ow_set_to_vfs(&g_bundled_v2, g_bundled_v2_ow_base);
    }

    g_applied_pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
    g_applied_skate_mode = bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE);
    g_applied_pack_gen = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK_GEN);
#if defined(__wasm__)
    (void)bw_host_player_pack_path(user_path, (unsigned)sizeof(user_path));
#endif
    if (g_applied_pack_mode >= 3 && user_path[0] != '\0') {
        snprintf(g_user_path, sizeof(g_user_path), "%s", user_path);
        snprintf(g_applied_user_path, sizeof(g_applied_user_path), "%s", user_path);
        if (load_pack_from_dir_or_file(user_path, &g_user) == 0) {
            push_ow_set_to_vfs(&g_user, g_user_ow_base);
        }
    }
    apply_non_ow_vfs(g_applied_pack_mode, g_applied_skate_mode);
    return 0;
}

static int is_player_objcode(uint32_t objCode)
{
    switch (objCode) {
    case 1u:
    case 2u:
    case 3u:
    case 4u:
    case 5u:
    case 6u:
    case 0x88u:
    case 0x89u:
    case 0x8Au:
    case 0x8Bu:
    case 0x8Cu:
    case 0x8Du:
    case 0x9Cu:
    case 0x9Du:
    case 0x9Eu:
    case 0x9Fu:
    case 0xA0u:
    case 0xA1u:
        return 1;
    default:
        return 0;
    }
}

void pokebw_player_pack_patch_objcode_param(uint32_t objCode, void *out)
{
    struct PokebwMmdlParamView *p = (struct PokebwMmdlParamView *)out;
    int pack_mode;
    int skate_mode;
    const struct PokebwPackSlot *s;

    if (!g_registered || p == NULL) {
        return;
    }
    pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
    skate_mode = bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE);
    s = pick_ow_slot_for_objcode(objCode, pack_mode, skate_mode);
    if (s != NULL) {
        wr16_le(p->resource, s->ow_member);
        if (s->ow_has_tex) {
            p->texSize = s->ow_tex_size;
        }
        return;
    }
    if (is_player_objcode(objCode) && g_orig_table.valid &&
        g_orig_table.data != NULL && g_orig_table.size > 4u) {
        uint32_t rows = (g_orig_table.size - 4u) / PARAM_RECORD_SIZE;
        if (objCode < rows) {
            const struct PokebwMmdlParamView *orig =
                (const struct PokebwMmdlParamView *)(g_orig_table.data + 4u + objCode * PARAM_RECORD_SIZE);
            memcpy(p->resource, orig->resource, sizeof(p->resource));
            p->texSize = orig->texSize;
        }
    }
}

static void sync_pack_mode_if_changed(void)
{
    int pack_mode;
    int skate_mode;
    int pack_gen;
    char user_path[1024];

    if (!g_registered) {
        return;
    }
    pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
    skate_mode = bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE);
    pack_gen = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK_GEN);
    user_path[0] = '\0';
#if defined(__wasm__)
    (void)bw_host_player_pack_path(user_path, (unsigned)sizeof(user_path));
#endif

    if (pack_mode != g_applied_pack_mode ||
        skate_mode != g_applied_skate_mode ||
        pack_gen != g_applied_pack_gen ||
        (pack_mode >= 3 && strcmp(user_path, g_applied_user_path) != 0)) {
        if (pack_mode >= 3 && user_path[0] != '\0' &&
            (strcmp(user_path, g_user_path) != 0 || pack_gen != g_applied_pack_gen)) {
            snprintf(g_user_path, sizeof(g_user_path), "%s", user_path);
            if (load_pack_from_dir_or_file(user_path, &g_user) == 0) {
                push_ow_set_to_vfs(&g_user, g_user_ow_base);
                g_need_res_arc_reopen = 1;
            }
        }
        g_applied_pack_mode = pack_mode;
        g_applied_skate_mode = skate_mode;
        g_applied_pack_gen = pack_gen;
        snprintf(g_applied_user_path, sizeof(g_applied_user_path), "%s", user_path);
        apply_non_ow_vfs(pack_mode, skate_mode);
        g_need_mmdl_refresh = 1;
    }
}

void pokebw_player_pack_on_field_tick(void *gameSystem, void *fieldMap)
{
    if (!g_registered) {
        return;
    }
    sync_pack_mode_if_changed();

    if (g_need_mmdl_refresh && gameSystem != NULL && fieldMap != NULL &&
        ov021_FIELDMAP_GetFieldPlayer != NULL && ov021_FIELD_PLAYER_GetMmdl != NULL &&
        ov010_FLDMMDL_GetObjCode != NULL && ov010_FLDMMDL_ChangeObjCode != NULL) {
        void *comm = (GAMESYSTEM_GetGameComm != NULL) ? GAMESYSTEM_GetGameComm(gameSystem) : NULL;
        void *player = ov021_FIELDMAP_GetFieldPlayer(fieldMap);

        if ((comm == NULL || GAME_COMM_GetKind == NULL || GAME_COMM_GetKind(comm) == 0u) &&
            (GAMESYSTEM_IsEventActive == NULL || !GAMESYSTEM_IsEventActive(gameSystem)) &&
            (ov021_FIELDMAP_IsEventActive == NULL || !ov021_FIELDMAP_IsEventActive(fieldMap)) &&
            (WIPE_SYS_EndCheck == NULL || WIPE_SYS_EndCheck() != 0u) &&
            player != NULL &&
            (ov021_FIELD_PLAYER_CheckMoveBusy == NULL || ov021_FIELD_PLAYER_CheckMoveBusy(player) == 0u)) {
            void *mmdl = ov021_FIELD_PLAYER_GetMmdl(player);
            void *mmdlSys = (ov021_FIELDMAP_GetMmdlSys != NULL) ? ov021_FIELDMAP_GetMmdlSys(fieldMap) : NULL;
            if (mmdl != NULL) {
                uint16_t cur = ov010_FLDMMDL_GetObjCode(mmdl);
                uint16_t tmp = (cur == 1u) ? 4u : 1u;
                void *cont = (mmdlSys != NULL && ov010_FLDMMDL_SysGetBlActCont != NULL)
                                 ? ov010_FLDMMDL_SysGetBlActCont(mmdlSys)
                                 : NULL;

                if (mmdlSys != NULL && ARC_TOOL_DeleteHandle != NULL && ARC_TOOL_CreateHandle != NULL) {
                    struct PokebwPlayerMmdlSysArcView *sv = (struct PokebwPlayerMmdlSysArcView *)mmdlSys;
                    if (sv->objCodeArcHandle != NULL) {
                        ARC_TOOL_DeleteHandle(sv->objCodeArcHandle);
                        sv->objCodeArcHandle = ARC_TOOL_CreateHandle(0x30u, (uint32_t)sv->sysHeapId);
                    }
                    if (g_need_res_arc_reopen && sv->resArcHandle != NULL) {
                        ARC_TOOL_DeleteHandle(sv->resArcHandle);
                        sv->resArcHandle = ARC_TOOL_CreateHandle(0x31u, (uint32_t)sv->heapId);
                        g_need_res_arc_reopen = 0;
                    }
                }

                ov010_FLDMMDL_ChangeObjCode(mmdl, tmp);
                if (cont != NULL &&
                    ov021_FLDMMDL_BLACT_FindRes != NULL &&
                    ov021_FLDMMDL_BLACT_DeleteRes != NULL) {
                    const uint16_t k_evict_codes[19] = {
                        cur, 1u, 2u, 3u, 4u, 5u, 6u,
                        0x88u, 0x89u, 0x8Au, 0x8Bu, 0x8Cu, 0x8Du,
                        0x9Cu, 0x9Du, 0x9Eu, 0x9Fu, 0xA0u, 0xA1u
                    };
                    size_t ei;
                    for (ei = 0u; ei < sizeof(k_evict_codes) / sizeof(k_evict_codes[0]); ei++) {
                        uint16_t code = k_evict_codes[ei];
                        uint16_t slot = 0xFFFFu, flags = 0u;
                        if (code == tmp) {
                            continue;
                        }
                        if (ov010_FLDMMDL_CheckSameObjCodeOther != NULL &&
                            ov010_FLDMMDL_CheckSameObjCodeOther(mmdl, code) != 0) {
                            continue;
                        }
                        if (ov021_FLDMMDL_BLACT_CancelReservedRes != NULL) {
                            (void)ov021_FLDMMDL_BLACT_CancelReservedRes(cont, code);
                        }
                        if (ov021_FLDMMDL_BLACT_FindRes(cont, code, &slot, &flags) != 0 &&
                            slot != 0xFFFFu) {
                            ov021_FLDMMDL_BLACT_DeleteRes(cont, code);
                        }
                    }
                }
                ov010_FLDMMDL_ChangeObjCode(mmdl, cur);
                if (cont != NULL && tmp != cur &&
                    ov021_FLDMMDL_BLACT_FindRes != NULL &&
                    ov021_FLDMMDL_BLACT_DeleteRes != NULL &&
                    (ov010_FLDMMDL_CheckSameObjCodeOther == NULL ||
                     ov010_FLDMMDL_CheckSameObjCodeOther(mmdl, tmp) == 0)) {
                    uint16_t tslot = 0xFFFFu, tflags = 0u;
                    if (ov021_FLDMMDL_BLACT_CancelReservedRes != NULL) {
                        (void)ov021_FLDMMDL_BLACT_CancelReservedRes(cont, tmp);
                    }
                    if (ov021_FLDMMDL_BLACT_FindRes(cont, tmp, &tslot, &tflags) != 0 &&
                        tslot != 0xFFFFu) {
                        ov021_FLDMMDL_BLACT_DeleteRes(cont, tmp);
                    }
                }
                if (mmdlSys != NULL && ov010_FLDMMDL_SysWaitBlActResLoad != NULL) {
                    ov010_FLDMMDL_SysWaitBlActResLoad(mmdlSys);
                }
                g_need_mmdl_refresh = 0;
            }
        }
    }
}

void pokebw_player_pack_stats(uint32_t *out_bundled_slots, uint32_t *out_user_slots)
{
    uint32_t i, bc = 0u, uc = 0u;
    for (i = 0u; i < POKEBW_PP_SLOT_COUNT; i++) {
        if (g_bundled.slots[i].data != NULL) bc++;
        if (g_user.slots[i].data != NULL) uc++;
    }
    if (out_bundled_slots != NULL) *out_bundled_slots = bc;
    if (out_user_slots != NULL) *out_user_slots = uc;
}

uint32_t pokebw_player_pack_version(void)
{
    sync_pack_mode_if_changed();
    return g_pack_version;
}

static uint8_t *decompress_lz10_buf(const uint8_t *src, uint32_t src_len, uint32_t *out_len)
{
    uint32_t size, sp = 4u, dp = 0u;
    uint8_t *dst;

    if (src == NULL || src_len < 4u || (src[0] & 0x0Fu) != 0u) {
        return NULL;
    }
    size = rd32_le(src) >> 8;
    if (size == 0u || size > 256u * 1024u) {
        return NULL;
    }
    dst = (uint8_t *)malloc(size);
    if (dst == NULL) {
        return NULL;
    }
    while (dp < size) {
        uint8_t flags;
        int bit;
        if (sp >= src_len) {
            free(dst);
            return NULL;
        }
        flags = src[sp++];
        for (bit = 0; bit < 8 && dp < size; bit++) {
            if ((flags & 0x80u) == 0u) {
                if (sp >= src_len) {
                    free(dst);
                    return NULL;
                }
                dst[dp++] = src[sp++];
            } else {
                uint32_t b0, b1, len, disp, k;
                if (sp + 1u >= src_len) {
                    free(dst);
                    return NULL;
                }
                b0 = src[sp++];
                b1 = src[sp++];
                len = (b0 >> 4) + 3u;
                disp = (((b0 & 0x0Fu) << 8) | b1) + 1u;
                if (disp > dp) {
                    free(dst);
                    return NULL;
                }
                for (k = 0u; k < len && dp < size; k++) {
                    dst[dp] = dst[dp - disp];
                    dp++;
                }
            }
            flags = (uint8_t)(flags << 1);
        }
    }
    if (out_len != NULL) {
        *out_len = size;
    }
    return dst;
}

static const uint8_t *find_nitro_section(
    const uint8_t *buf, uint32_t size, const char *magic, uint32_t *out_sec_size)
{
    uint32_t off;

    if (buf == NULL || size < 16u) {
        return NULL;
    }
    off = rd16_le(buf + 12u);
    if (off < 16u) {
        off = 16u;
    }
    while (off + 8u <= size) {
        uint32_t sec_sz = rd32_le(buf + off + 4u);
        if (sec_sz < 8u || sec_sz > size - off) {
            break;
        }
        if (memcmp(buf + off, magic, 4) == 0) {
            if (out_sec_size != NULL) {
                *out_sec_size = sec_sz;
            }
            return buf + off;
        }
        off += sec_sz;
    }
    return NULL;
}

int pokebw_player_pack_get_front_rgba80(uint8_t out_rgba[80 * 80 * 4])
{
    int pack_mode;
    const struct PokebwPackSlot *ncgr;
    const struct PokebwPackSlot *nclr;
    uint8_t *dec_buf = NULL;
    const uint8_t *char_buf = NULL;
    uint32_t char_size = 0u;
    const uint8_t *rahc;
    const uint8_t *ttlp;
    uint32_t rahc_sz = 0u, ttlp_sz = 0u;
    uint32_t tw, linear, data_off, px_avail;
    const uint8_t *px;
    uint32_t cofs, col_avail, n_cols;
    uint16_t pal[16];
    uint32_t x, y, i;

    if (!g_registered || out_rgba == NULL) {
        return 0;
    }
    sync_pack_mode_if_changed();
    pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
    if (pack_mode <= 0) {
        return 0;
    }
    ncgr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCGR);
    nclr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCLR);
    if (ncgr == NULL || ncgr->data == NULL || ncgr->size < 16u ||
        nclr == NULL || nclr->data == NULL || nclr->size < 32u) {
        return 0;
    }

    if (memcmp(ncgr->data, "RGCN", 4) == 0) {
        char_buf = ncgr->data;
        char_size = ncgr->size;
    } else if (ncgr->data[0] == 0x10u) {
        dec_buf = decompress_lz10_buf(ncgr->data, ncgr->size, &char_size);
        if (dec_buf == NULL || char_size < 16u || memcmp(dec_buf, "RGCN", 4) != 0) {
            free(dec_buf);
            return 0;
        }
        char_buf = dec_buf;
    } else {
        return 0;
    }

    rahc = find_nitro_section(char_buf, char_size, "RAHC", &rahc_sz);
    ttlp = find_nitro_section(nclr->data, nclr->size, "TTLP", &ttlp_sz);
    if (rahc == NULL || rahc_sz < 0x20u || ttlp == NULL || ttlp_sz < 0x18u) {
        free(dec_buf);
        return 0;
    }

    tw = rd16_le(rahc + 0x0Au);
    if (tw == 0xFFFFu || tw == 0u) {
        tw = 32u;
    }
    if (rd32_le(rahc + 0x0Cu) != 3u || tw * 8u < 80u) {
        free(dec_buf);
        return 0;
    }
    linear = rd32_le(rahc + 0x14u);
    data_off = 8u + rd32_le(rahc + 0x1Cu);
    if (data_off >= rahc_sz) {
        free(dec_buf);
        return 0;
    }
    px = rahc + data_off;
    px_avail = rahc_sz - data_off;

    cofs = 8u + rd32_le(ttlp + 0x14u);
    if (cofs >= ttlp_sz) {
        free(dec_buf);
        return 0;
    }
    col_avail = (ttlp_sz - cofs) / 2u;
    n_cols = col_avail < 16u ? col_avail : 16u;
    memset(pal, 0, sizeof(pal));
    for (i = 0u; i < n_cols; i++) {
        pal[i] = rd16_le(ttlp + cofs + i * 2u);
    }

    for (y = 0u; y < 80u; y++) {
        for (x = 0u; x < 80u; x++) {
            uint32_t pid, byte_idx, pi;
            uint8_t *dst = out_rgba + (y * 80u + x) * 4u;

            if (linear != 0u) {
                pid = y * (tw * 8u) + x;
            } else {
                uint32_t tx = x >> 3;
                uint32_t ty = y >> 3;
                uint32_t tid = ty * tw + tx;
                pid = tid * 64u + (y & 7u) * 8u + (x & 7u);
            }
            byte_idx = pid >> 1;
            pi = (byte_idx < px_avail)
                     ? ((pid & 1u) ? (uint32_t)(px[byte_idx] >> 4)
                                   : (uint32_t)(px[byte_idx] & 0x0Fu))
                     : 0u;
            if (pi == 0u || pi >= n_cols) {
                dst[0] = dst[1] = dst[2] = dst[3] = 0u;
            } else {
                uint16_t c = pal[pi];
                dst[0] = (uint8_t)((c & 31u) * 255u / 31u);
                dst[1] = (uint8_t)(((c >> 5) & 31u) * 255u / 31u);
                dst[2] = (uint8_t)(((c >> 10) & 31u) * 255u / 31u);
                dst[3] = 255u;
            }
        }
    }

    free(dec_buf);
    return 1;
}

int pokebw_player_pack_get_walk_rgba32(int dir, int frame, uint8_t out_rgba[32 * 32 * 4])
{
    static const int k_stand_f[4] = { 3, 0, 6, 9 };
    static const int k_walk_f[4][4] = {
        { 4, 3, 5, 3 },   /* Down */
        { 1, 0, 2, 0 },   /* Up */
        { 7, 6, 8, 6 },   /* Left */
        { 10, 9, 11, 9 }, /* Right */
    };
    int pack_mode;
    const struct PokebwPackSlot *walk_slot;
    const uint8_t *btx;
    uint32_t n, tex_off = 0u, ofs_tex, ofs_pal, frame_idx, texel_off;
    uint16_t pal[16];
    uint32_t i;

    if (!g_registered || out_rgba == NULL || dir < 0 || dir >= 4) {
        return 0;
    }
    sync_pack_mode_if_changed();
    pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
    if (pack_mode <= 0) {
        return 0;
    }
    walk_slot = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_WALK);
    if (walk_slot == NULL || walk_slot->data == NULL || walk_slot->size < 0x54u) {
        return 0;
    }
    btx = walk_slot->data;
    n = walk_slot->size;
    if (memcmp(btx, "TEX0", 4) == 0) {
        tex_off = 0u;
    } else if (memcmp(btx, "BTX0", 4) == 0) {
        uint32_t sec_off = rd32_le(btx + 0x10u);
        if (sec_off >= 0x10u && sec_off + 0x3Cu <= n &&
            memcmp(btx + sec_off, "TEX0", 4) == 0) {
            tex_off = sec_off;
        } else {
            return 0;
        }
    } else {
        return 0;
    }
    if (tex_off + 0x3Cu > n) {
        return 0;
    }
    ofs_tex = tex_off + rd32_le(btx + tex_off + 0x14u);
    ofs_pal = tex_off + rd32_le(btx + tex_off + 0x38u);
    frame_idx = (frame < 0) ? (uint32_t)k_stand_f[dir]
                            : (uint32_t)k_walk_f[dir][frame & 3];
    texel_off = ofs_tex + frame_idx * 512u;
    if (texel_off + 512u > n || ofs_pal + 32u > n) {
        return 0;
    }
    for (i = 0u; i < 16u; i++) {
        pal[i] = rd16_le(btx + ofs_pal + i * 2u);
    }
    for (i = 0u; i < 1024u; i++) {
        uint8_t b = btx[texel_off + (i >> 1)];
        uint32_t pi = (i & 1u) ? (uint32_t)(b >> 4) : (uint32_t)(b & 0x0Fu);
        uint8_t *dst = out_rgba + i * 4u;
        if (pi == 0u) {
            dst[0] = dst[1] = dst[2] = dst[3] = 0u;
        } else {
            uint16_t c = pal[pi];
            dst[0] = (uint8_t)((c & 31u) * 255u / 31u);
            dst[1] = (uint8_t)(((c >> 5) & 31u) * 255u / 31u);
            dst[2] = (uint8_t)(((c >> 10) & 31u) * 255u / 31u);
            dst[3] = 255u;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Xtransceiver story call (ov174) Custom Boy portrait injection       */
/* ------------------------------------------------------------------ */

static uint8_t  g_xtrans_tiles[0x6000];
static uint16_t g_xtrans_pal[256];
static uint32_t g_xtrans_cache_ver = 0u;
static int      g_xtrans_cache_mode = -1;
static int      g_xtrans_cache_ok = 0;

static int build_xtrans_from_front_fallback(int pack_mode)
{
    const struct PokebwPackSlot *ncgr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCGR);
    const struct PokebwPackSlot *nclr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCLR);
    uint8_t *dec_buf = NULL;
    const uint8_t *char_buf = NULL;
    uint32_t char_size = 0u;
    const uint8_t *rahc, *ttlp, *px;
    uint32_t rahc_sz = 0u, ttlp_sz = 0u, tw, linear, data_off, px_avail, cofs, col_avail, n_cols;
    uint32_t x, y, i;

    if (ncgr == NULL || ncgr->data == NULL || ncgr->size < 16u ||
        nclr == NULL || nclr->data == NULL || nclr->size < 32u) {
        return 0;
    }
    if (memcmp(ncgr->data, "RGCN", 4) == 0) {
        char_buf = ncgr->data;
        char_size = ncgr->size;
    } else if (ncgr->data[0] == 0x10u) {
        dec_buf = decompress_lz10_buf(ncgr->data, ncgr->size, &char_size);
        if (dec_buf == NULL || char_size < 16u || memcmp(dec_buf, "RGCN", 4) != 0) {
            free(dec_buf);
            return 0;
        }
        char_buf = dec_buf;
    } else {
        return 0;
    }

    rahc = find_nitro_section(char_buf, char_size, "RAHC", &rahc_sz);
    ttlp = find_nitro_section(nclr->data, nclr->size, "TTLP", &ttlp_sz);
    if (rahc == NULL || rahc_sz < 0x20u || ttlp == NULL || ttlp_sz < 0x18u) {
        free(dec_buf);
        return 0;
    }
    tw = rd16_le(rahc + 0x0Au);
    if (tw == 0xFFFFu || tw == 0u) tw = 32u;
    if (rd32_le(rahc + 0x0Cu) != 3u || tw * 8u < 80u) {
        free(dec_buf);
        return 0;
    }
    linear = rd32_le(rahc + 0x14u);
    data_off = 8u + rd32_le(rahc + 0x1Cu);
    if (data_off >= rahc_sz) {
        free(dec_buf);
        return 0;
    }
    px = rahc + data_off;
    px_avail = rahc_sz - data_off;
    cofs = 8u + rd32_le(ttlp + 0x14u);
    if (cofs >= ttlp_sz) {
        free(dec_buf);
        return 0;
    }
    col_avail = (ttlp_sz - cofs) / 2u;
    n_cols = col_avail < 16u ? col_avail : 16u;
    memset(g_xtrans_pal, 0, sizeof(g_xtrans_pal));
    for (i = 0u; i < n_cols; i++) {
        g_xtrans_pal[i] = rd16_le(ttlp + cofs + i * 2u);
    }
    memset(g_xtrans_tiles, 0, sizeof(g_xtrans_tiles));
    for (y = 48u; y < 192u; y++) {
        uint32_t sy = (y - 48u) >> 1;
        if (sy > 56u) sy = 56u;
        for (x = 0u; x < 128u; x++) {
            uint32_t sx = 8u + (x >> 1);
            uint32_t spid, sbyte, pi, dtid, dpid;
            if (linear != 0u) {
                spid = sy * (tw * 8u) + sx;
            } else {
                spid = ((sy >> 3) * tw + (sx >> 3)) * 64u + (sy & 7u) * 8u + (sx & 7u);
            }
            sbyte = spid >> 1;
            pi = (sbyte < px_avail)
                     ? ((spid & 1u) ? (uint32_t)(px[sbyte] >> 4)
                                    : (uint32_t)(px[sbyte] & 0x0Fu))
                     : 0u;
            dtid = (y >> 3) * 16u + (x >> 3);
            dpid = dtid * 64u + (y & 7u) * 8u + (x & 7u);
            g_xtrans_tiles[dpid] = (uint8_t)(pi < n_cols ? pi : 0u);
        }
    }
    free(dec_buf);
    return 1;
}

static int prepare_xtrans_8bpp(int pack_mode, const uint8_t **out_tiles, const uint16_t **out_pal)
{
    const struct PokebwPackSlot *ncgr;
    const struct PokebwPackSlot *nclr;

    if (pack_mode <= 0) {
        return 0;
    }
    if (g_xtrans_cache_ver == g_pack_version && g_xtrans_cache_mode == pack_mode) {
        if (!g_xtrans_cache_ok) {
            return 0;
        }
        *out_tiles = g_xtrans_tiles;
        *out_pal = g_xtrans_pal;
        return 1;
    }

    g_xtrans_cache_ver = g_pack_version;
    g_xtrans_cache_mode = pack_mode;
    g_xtrans_cache_ok = 0;

    ncgr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_XTRANS_NCGR);
    nclr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_XTRANS_NCLR);
    if (ncgr != NULL && ncgr->data != NULL && ncgr->size >= 16u &&
        nclr != NULL && nclr->data != NULL && nclr->size >= 40u) {
        uint8_t *dec_buf = NULL;
        const uint8_t *char_buf = NULL;
        uint32_t char_size = 0u;

        if (memcmp(ncgr->data, "RGCN", 4) == 0) {
            char_buf = ncgr->data;
            char_size = ncgr->size;
        } else if (ncgr->data[0] == 0x10u) {
            dec_buf = decompress_lz10_buf(ncgr->data, ncgr->size, &char_size);
            if (dec_buf != NULL && char_size >= 16u && memcmp(dec_buf, "RGCN", 4) == 0) {
                char_buf = dec_buf;
            }
        }
        if (char_buf != NULL) {
            uint32_t rahc_sz = 0u, ttlp_sz = 0u;
            const uint8_t *rahc = find_nitro_section(char_buf, char_size, "RAHC", &rahc_sz);
            const uint8_t *ttlp = find_nitro_section(nclr->data, nclr->size, "TTLP", &ttlp_sz);
            if (rahc != NULL && rahc_sz >= 0x20u && ttlp != NULL && ttlp_sz >= 0x18u) {
                uint32_t data_off = 8u + rd32_le(rahc + 0x1Cu);
                uint32_t fmt = rd32_le(rahc + 0x0Cu);
                uint32_t cofs = 8u + rd32_le(ttlp + 0x14u);
                if (fmt == 4u && data_off + 0x6000u <= rahc_sz && cofs < ttlp_sz) {
                    uint32_t col_avail = (ttlp_sz - cofs) / 2u;
                    uint32_t n_cols = col_avail < 256u ? col_avail : 256u;
                    uint32_t i;
                    memcpy(g_xtrans_tiles, rahc + data_off, 0x6000u);
                    memset(g_xtrans_pal, 0, sizeof(g_xtrans_pal));
                    for (i = 0u; i < n_cols; i++) {
                        g_xtrans_pal[i] = rd16_le(ttlp + cofs + i * 2u);
                    }
                    g_xtrans_cache_ok = 1;
                }
            }
        }
        free(dec_buf);
    }

    if (!g_xtrans_cache_ok) {
        g_xtrans_cache_ok = build_xtrans_from_front_fallback(pack_mode);
    }
    if (!g_xtrans_cache_ok) {
        return 0;
    }
    *out_tiles = g_xtrans_tiles;
    *out_pal = g_xtrans_pal;
    return 1;
}

static void xtrans_copy_vram(uint32_t dst_addr, const uint8_t *src, uint32_t bytes)
{
    uint32_t off = 0u;
    if (bw_ds_ptr == NULL || src == NULL || bytes == 0u) {
        return;
    }
    while (off < bytes) {
        uint32_t cur = dst_addr + off;
        uint32_t page_rem = 0x1000u - (cur & 0xFFFu);
        uint32_t chunk = bytes - off;
        void *dst;
        if (chunk > page_rem) {
            chunk = page_rem;
        }
        dst = bw_ds_ptr(cur);
        if (dst != NULL) {
            memcpy(dst, src + off, chunk);
        }
        off += chunk;
    }
}

char *__wrap_ov174_LOCAL_TVT_CHARA_Create(char *p, int index)
{
    char *q;
    int pack_mode;
    const uint8_t *tiles = NULL;
    const uint16_t *pal = NULL;
    uint8_t char_id;

    if (__real_ov174_LOCAL_TVT_CHARA_Create == NULL) {
        return NULL;
    }
    q = __real_ov174_LOCAL_TVT_CHARA_Create(p, index);

    if (!g_registered || q == NULL || p == NULL) {
        return q;
    }
    sync_pack_mode_if_changed();
    pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
    if (pack_mode <= 0) {
        return q;
    }
    char_id = ((const uint8_t *)q)[0x02];
    if (char_id != 0u && char_id != 5u) {
        return q;
    }
    if (!prepare_xtrans_8bpp(pack_mode, &tiles, &pal)) {
        return q;
    }

    if (CLACT_SetActorDrawEnable != NULL) {
        void *actorA = *(void **)(q + 0x28);
        void *actorB = *(void **)(q + 0x2C);
        if (actorA != NULL) CLACT_SetActorDrawEnable(actorA, 0u);
        if (actorB != NULL) CLACT_SetActorDrawEnable(actorB, 0u);
    }
    if (GX_BeginLoadBGExtPltt != NULL &&
        GX_LoadBGExtPltt != NULL &&
        GX_EndLoadBGExtPltt != NULL) {
        GX_BeginLoadBGExtPltt();
        GX_LoadBGExtPltt(pal, 0x4000u + (uint32_t)index * 0x200u, 0x200u);
        GX_EndLoadBGExtPltt();
    }
    {
        int chara_count = *(const int *)(p + 0x08);
        uint32_t step = (chara_count == 2) ? 0x6000u : 0x3000u;
        uint32_t base = (chara_count == 2) ? 0u : 0x1C00u;
        if (base + step <= 0x6000u) {
            xtrans_copy_vram(0x06010000u + step * (uint32_t)index, tiles + base, step);
            xtrans_copy_vram(0x0601C000u + step * (uint32_t)index, tiles + base, step);
        }
    }
    return q;
}

void __wrap_ov174_LOCAL_TVT_CHARA_Update(uint8_t *p, uint8_t *q)
{
    uint32_t prev_state = 0u;
    uint8_t prev_step = 0u;
    uint8_t index = 0u;
    uint8_t char_id = 0xFFu;
    int chara_count = 2;
    uint8_t high_base = 0u;

    if (p != NULL && q != NULL) {
        prev_state = *(const uint32_t *)(q + 0x08);
        prev_step = q[0x01];
        index = q[0x00];
        char_id = q[0x02];
        chara_count = *(const int *)(p + 0x08);
        high_base = p[0x0D];
    }

    if (__real_ov174_LOCAL_TVT_CHARA_Update == NULL) {
        return;
    }
    __real_ov174_LOCAL_TVT_CHARA_Update(p, q);

    if (!g_registered || p == NULL || q == NULL) {
        return;
    }
    if (char_id != 0u && char_id != 5u) {
        return;
    }
    {
        int pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
        const uint8_t *tiles = NULL;
        const uint16_t *pal = NULL;
        if (!prepare_xtrans_8bpp(pack_mode, &tiles, &pal)) {
            return;
        }
        if (CLACT_SetActorDrawEnable != NULL) {
            void *actorA = *(void **)(q + 0x28);
            void *actorB = *(void **)(q + 0x2C);
            if (actorA != NULL) CLACT_SetActorDrawEnable(actorA, 0u);
            if (actorB != NULL) CLACT_SetActorDrawEnable(actorB, 0u);
        }
        if (prev_state == 2u) {
            uint32_t size = (chara_count == 2) ? 0x6000u : 0x3000u;
            uint32_t base = (chara_count == 2) ? 0u : 0x1C00u;
            uint32_t pal_ofs = (high_base == 0u) ? 0u : 0xC000u;
            uint32_t step_off = (uint32_t)prev_step * 0x3000u;
            if (base + step_off + 0x3000u <= 0x6000u) {
                xtrans_copy_vram(
                    0x06010000u + pal_ofs + step_off + size * (uint32_t)index,
                    tiles + base + step_off,
                    0x3000u);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Runtime patchers: Fly (a/1/1/5), Name Entry (a/0/4/9 6/9),          */
/* Start Menu & GTS (a/0/3/1), and New Game Intro (a/1/7/0)            */
/* ------------------------------------------------------------------ */

struct Btx0IndexedView {
    const uint8_t *texels;
    uint32_t       n_frames;
    uint16_t       pal[16];
};

static int decode_btx0_indexed(const struct PokebwPackSlot *slot, struct Btx0IndexedView *out)
{
    const uint8_t *btx;
    uint32_t n, tex_off = 0u, ofs_tex, ofs_pal, texel_bytes, i;

    if (slot == NULL || slot->data == NULL || slot->size < 0x54u || out == NULL) {
        return 0;
    }
    btx = slot->data;
    n = slot->size;
    if (memcmp(btx, "TEX0", 4) == 0) {
        tex_off = 0u;
    } else if (memcmp(btx, "BTX0", 4) == 0) {
        uint32_t sec_off = rd32_le(btx + 0x10u);
        if (sec_off >= 0x10u && sec_off + 0x3Cu <= n &&
            memcmp(btx + sec_off, "TEX0", 4) == 0) {
            tex_off = sec_off;
        } else {
            return 0;
        }
    } else {
        return 0;
    }
    ofs_tex = tex_off + rd32_le(btx + tex_off + 0x14u);
    ofs_pal = tex_off + rd32_le(btx + tex_off + 0x38u);
    if (ofs_tex >= n || ofs_pal <= ofs_tex || ofs_pal + 32u > n) {
        return 0;
    }
    texel_bytes = ofs_pal - ofs_tex;
    if (texel_bytes < 512u) {
        return 0;
    }
    out->texels = btx + ofs_tex;
    out->n_frames = texel_bytes / 512u;
    for (i = 0u; i < 16u; i++) {
        out->pal[i] = rd16_le(btx + ofs_pal + i * 2u);
    }
    return 1;
}

/* Minimal Nitro G3D dictionary parser (TEX0 tex_dict / pal_dict) */
struct NitroDictView {
    uint32_t       count;
    uint32_t       entry_size;
    const uint8_t *records;
    const uint8_t *names;
};

static int parse_nitro_dict(const uint8_t *base, uint32_t size, uint32_t off, struct NitroDictView *out)
{
    uint32_t count, dict_size, ofs_entry, dict_end, sub, entry_size, raw_ofs, names_off;
    if (base == NULL || off + 16u > size) {
        return 0;
    }
    count = base[off + 1u];
    dict_size = rd16_le(base + off + 2u);
    ofs_entry = rd16_le(base + off + 6u);
    if (ofs_entry < 8u) {
        ofs_entry = 8u + (count + 1u) * 4u;
    }
    dict_end = (dict_size >= 12u && off + dict_size <= size) ? (off + dict_size) : size;
    sub = off + ofs_entry;
    if (sub + 4u > dict_end) {
        return 0;
    }
    out->count = count;
    entry_size = rd16_le(base + sub);
    raw_ofs = rd16_le(base + sub + 2u);
    if (entry_size == 0u) {
        return 0;
    }
    out->entry_size = entry_size;
    /* Official NNS_G3d spec: NNSG3dResDictEntryHdr.ofsName is relative to hdr (sub). */
    names_off = sub + raw_ofs;
    if (sub + 4u + count * entry_size <= names_off && names_off + count * 16u <= dict_end) {
        out->records = base + sub + 4u;
        out->names = base + names_off;
        return 1;
    }
    /* Legacy fallback for custom BTX0 packers that wrote ofsName relative to dict start (off). */
    {
        uint32_t alt = off + raw_ofs;
        if (sub + 4u + count * entry_size <= alt && alt + count * 16u <= dict_end) {
            out->records = base + sub + 4u;
            out->names = base + alt;
            return 1;
        }
    }
    return 0;
}

static void nitro_dict_name(const struct NitroDictView *d, uint32_t idx, char out[17])
{
    uint32_t j;
    out[0] = '\0';
    if (d == NULL || idx >= d->count) {
        return;
    }
    for (j = 0u; j < 16u; j++) {
        char c = (char)d->names[idx * 16u + j];
        out[j] = c;
        if (c == '\0') {
            return;
        }
    }
    out[16] = '\0';
}

static int ascii_strcasestr(const char *hay, const char *needle)
{
    size_t nl;
    if (hay == NULL || needle == NULL) {
        return 0;
    }
    nl = strlen(needle);
    if (nl == 0u) {
        return 1;
    }
    for (; *hay != '\0'; hay++) {
        size_t i;
        for (i = 0u; i < nl && hay[i] != '\0'; i++) {
            unsigned char a = (unsigned char)hay[i];
            unsigned char b = (unsigned char)needle[i];
            if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32u);
            if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + 32u);
            if (a != b) break;
        }
        if (i == nl) {
            return 1;
        }
    }
    return 0;
}

/* 1. Name Entry direct a/0/4/9 members 6 & 9 in-place TEX0 patcher */
static void patch_btx0_walk_inplace(
    const char *arc, uint32_t member,
    const struct PokebwVfsBackup *backup,
    const struct Btx0IndexedView *walk)
{
    uint8_t *buf;
    uint32_t sz, tex_off = 0u, tex_sz, tex_dict_ofs, tex_data_ofs, pal_data_ofs, pal_dict_ofs, ti, pi;
    struct NitroDictView td, pd;

    if (backup == NULL || !backup->valid || backup->data == NULL || backup->size < 0x54u || walk == NULL) {
        return;
    }
    sz = backup->size;
    buf = (uint8_t *)malloc(sz);
    if (buf == NULL) {
        return;
    }
    memcpy(buf, backup->data, sz);

    if (memcmp(buf, "TEX0", 4) == 0) {
        tex_off = 0u;
    } else if (memcmp(buf, "BTX0", 4) == 0) {
        uint32_t sec = rd32_le(buf + 0x10u);
        if (sec >= 0x10u && sec + 0x3Cu <= sz && memcmp(buf + sec, "TEX0", 4) == 0) {
            tex_off = sec;
        } else {
            free(buf);
            return;
        }
    } else {
        free(buf);
        return;
    }
    tex_sz = sz - tex_off;
    if (tex_sz < 0x3Cu) {
        free(buf);
        return;
    }
    tex_dict_ofs = rd16_le(buf + tex_off + 0x0Eu);
    if (tex_dict_ofs < 0x3Cu || tex_dict_ofs >= tex_sz) tex_dict_ofs = 0x3Cu;
    tex_data_ofs = rd32_le(buf + tex_off + 0x14u);
    pal_data_ofs = rd32_le(buf + tex_off + 0x38u);
    if (!parse_nitro_dict(buf + tex_off, tex_sz, tex_dict_ofs, &td) || td.entry_size != 8u) {
        free(buf);
        return;
    }
    for (ti = 0u; ti < td.count; ti++) {
        const uint8_t *rec = td.records + ti * 8u;
        uint32_t e_off = tex_data_ofs + (uint32_t)rd16_le(rec) * 8u;
        uint16_t params = rd16_le(rec + 2u);
        uint32_t w = 8u << ((params >> 4) & 7u);
        uint32_t h = 8u << ((params >> 7) & 7u);
        uint32_t fmt = (params >> 10) & 7u;
        if (fmt != 3u) {
            continue;
        }
        if (td.count >= 4u && w == 32u && h == 32u && e_off + 512u <= tex_sz) {
            uint32_t fi = ti % walk->n_frames;
            memcpy(buf + tex_off + e_off, walk->texels + fi * 512u, 512u);
        } else if (td.count == 1u && w == 32u && h >= 32u) {
            uint32_t frames = h / 32u;
            if (frames > walk->n_frames) frames = walk->n_frames;
            if (e_off + frames * 512u <= tex_sz) {
                memcpy(buf + tex_off + e_off, walk->texels, frames * 512u);
            }
        }
    }
    if (pal_data_ofs + 32u <= tex_sz) {
        uint32_t c;
        for (c = 0u; c < 16u; c++) {
            wr16_le(buf + tex_off + pal_data_ofs + c * 2u, walk->pal[c]);
        }
    }
    pal_dict_ofs = rd16_le(buf + tex_off + 0x34u);
    if (pal_dict_ofs < 0x3Cu || pal_dict_ofs >= tex_sz) {
        pal_dict_ofs = tex_dict_ofs + rd16_le(buf + tex_off + tex_dict_ofs + 2u);
    }
    if (parse_nitro_dict(buf + tex_off, tex_sz, pal_dict_ofs, &pd) && pd.entry_size == 4u) {
        for (pi = 0u; pi < pd.count; pi++) {
            uint32_t po = pal_data_ofs + (uint32_t)rd16_le(pd.records + pi * 4u) * 8u;
            if (po + 32u <= tex_sz) {
                uint32_t c;
                for (c = 0u; c < 16u; c++) {
                    wr16_le(buf + tex_off + po + c * 2u, walk->pal[c]);
                }
            }
        }
    }

    (void)bw_vfs_mem_set("", arc, member, buf, sz);
    free(buf);
}

/* 2. HM Fly cut-in a/1/1/5 BMD0/BTX0/BTP0 in-place TEX0 patcher */
#define FLY_PAIR_MAX 64u
#define FLY_PAL_MAX  64u

struct FlyTexPalPair {
    char tex[17];
    char pal[17];
};

static void add_fly_tex_pal_pair(
    struct FlyTexPalPair *pairs, uint32_t *io_count, uint32_t max_pairs,
    const char *tex, const char *pal)
{
    uint32_t i;
    if (pairs == NULL || io_count == NULL || tex == NULL || pal == NULL ||
        tex[0] == '\0' || pal[0] == '\0' || *io_count >= max_pairs) {
        return;
    }
    for (i = 0u; i < *io_count; i++) {
        if (strcmp(pairs[i].tex, tex) == 0 && strcmp(pairs[i].pal, pal) == 0) {
            return;
        }
    }
    snprintf(pairs[*io_count].tex, sizeof(pairs[0].tex), "%s", tex);
    snprintf(pairs[*io_count].pal, sizeof(pairs[0].pal), "%s", pal);
    (*io_count)++;
}

static void collect_mdl0_tex_pal_pairs(
    const uint8_t *mdl0, uint32_t mdl_sz,
    struct FlyTexPalPair *pairs, uint32_t *io_count, uint32_t max_pairs)
{
    struct NitroDictView models;
    uint32_t mi;

    if (mdl0 == NULL || mdl_sz < 16u || memcmp(mdl0, "MDL0", 4) != 0) {
        return;
    }
    if (!parse_nitro_dict(mdl0, mdl_sz, 8u, &models) || models.entry_size < 4u) {
        return;
    }
    for (mi = 0u; mi < models.count; mi++) {
        uint32_t model_off = rd32_le(models.records + mi * models.entry_size);
        const uint8_t *model, *b;
        uint32_t model_avail, mat_off, b_avail, nmats, t2m_off, p2m_off, id;
        struct NitroDictView mat_dict, t2m, p2m;
        char mat_tex[64][17], mat_pal[64][17];
        uint32_t i, k;

        if (model_off + 16u > mdl_sz) continue;
        model = mdl0 + model_off;
        model_avail = mdl_sz - model_off;
        mat_off = rd32_le(model + 8u);
        if (mat_off + 16u > model_avail) continue;
        b = model + mat_off;
        b_avail = model_avail - mat_off;
        if (!parse_nitro_dict(b, b_avail, 4u, &mat_dict)) continue;
        nmats = mat_dict.count;
        if (nmats > 64u) nmats = 64u;
        memset(mat_tex, 0, sizeof(mat_tex));
        memset(mat_pal, 0, sizeof(mat_pal));

        t2m_off = rd16_le(b + 0u);
        p2m_off = rd16_le(b + 2u);
        if (t2m_off >= 8u && parse_nitro_dict(b, b_avail, t2m_off, &t2m) && t2m.entry_size >= 4u) {
            for (i = 0u; i < t2m.count; i++) {
                const uint8_t *r = t2m.records + i * t2m.entry_size;
                uint32_t list = rd16_le(r);
                uint32_t cnt = r[2];
                char nm[17];
                nitro_dict_name(&t2m, i, nm);
                for (k = 0u; k < cnt && list + k < b_avail; k++) {
                    id = b[list + k];
                    if (id < nmats) snprintf(mat_tex[id], 17u, "%s", nm);
                }
            }
        }
        if (p2m_off >= 8u && parse_nitro_dict(b, b_avail, p2m_off, &p2m) && p2m.entry_size >= 4u) {
            for (i = 0u; i < p2m.count; i++) {
                const uint8_t *r = p2m.records + i * p2m.entry_size;
                uint32_t list = rd16_le(r);
                uint32_t cnt = r[2];
                char nm[17];
                nitro_dict_name(&p2m, i, nm);
                for (k = 0u; k < cnt && list + k < b_avail; k++) {
                    id = b[list + k];
                    if (id < nmats) snprintf(mat_pal[id], 17u, "%s", nm);
                }
            }
        }
        for (id = 0u; id < nmats; id++) {
            add_fly_tex_pal_pair(pairs, io_count, max_pairs, mat_tex[id], mat_pal[id]);
        }
    }
}

static void parse_pat0_block_pairs(
    const uint8_t *pat0, uint32_t pat_sz,
    struct FlyTexPalPair *pairs, uint32_t *io_count, uint32_t max_pairs)
{
    struct NitroDictView anms;
    uint32_t ai;

    if (pat0 == NULL || pat_sz < 16u || memcmp(pat0, "PAT0", 4) != 0) {
        return;
    }
    if (!parse_nitro_dict(pat0, pat_sz, 8u, &anms) || anms.entry_size < 4u) {
        return;
    }
    for (ai = 0u; ai < anms.count; ai++) {
        uint32_t rel = rd32_le(anms.records + ai * anms.entry_size);
        const uint8_t *panm = NULL;
        uint32_t avail = 0u, ntex, npltt, ofs_tex, ofs_pltt, ti;
        struct NitroDictView tracks;

        if (rel + 20u <= pat_sz && pat0[rel + 6u] > 0u && pat0[rel + 7u] > 0u &&
            rd16_le(pat0 + rel + 8u) >= 0x10u) {
            panm = pat0 + rel;
            avail = pat_sz - rel;
        } else if (8u + rel + 20u <= pat_sz && pat0[8u + rel + 6u] > 0u && pat0[8u + rel + 7u] > 0u &&
                   rd16_le(pat0 + 8u + rel + 8u) >= 0x10u) {
            panm = pat0 + 8u + rel;
            avail = pat_sz - (8u + rel);
        }
        if (panm == NULL) continue;
        ntex = panm[6];
        npltt = panm[7];
        ofs_tex = rd16_le(panm + 8u);
        ofs_pltt = rd16_le(panm + 10u);
        if (ofs_tex + ntex * 16u > avail || ofs_pltt + npltt * 16u > avail) continue;
        if (!parse_nitro_dict(panm, avail, 12u, &tracks) || tracks.entry_size < 8u) continue;
        for (ti = 0u; ti < tracks.count; ti++) {
            const uint8_t *tr = tracks.records + ti * tracks.entry_size;
            uint16_t nfv = rd16_le(tr + 0u);
            uint16_t ofs_fv = rd16_le(tr + 6u);
            uint32_t fi;
            if ((uint32_t)ofs_fv + (uint32_t)nfv * 4u > avail) continue;
            for (fi = 0u; fi < nfv; fi++) {
                const uint8_t *fv = panm + ofs_fv + fi * 4u;
                uint8_t id_tex = fv[2];
                uint8_t id_pltt = fv[3];
                if (id_tex < ntex && id_pltt < npltt) {
                    char tnm[17], pnm[17];
                    memcpy(tnm, panm + ofs_tex + (uint32_t)id_tex * 16u, 16u);
                    memcpy(pnm, panm + ofs_pltt + (uint32_t)id_pltt * 16u, 16u);
                    tnm[16] = '\0';
                    pnm[16] = '\0';
                    add_fly_tex_pal_pair(pairs, io_count, max_pairs, tnm, pnm);
                }
            }
        }
    }
}

static void collect_btp0_tex_pal_pairs(
    const struct PokebwFlyMember *fm,
    struct FlyTexPalPair *pairs, uint32_t *io_count, uint32_t max_pairs)
{
    BwArcFile arc;
    int ai;
    if (fm == NULL || bw_arc_open(&arc, "a/1/1/5") != 0) {
        return;
    }
    for (ai = 0; ai < 4; ai++) {
        uint16_t mid = fm->anim_members[ai];
        long sz;
        uint8_t *raw, *work = NULL;
        uint32_t work_sz = 0u, pat_sz = 0u;
        const uint8_t *pat0;

        if (mid == 0xFFFFu || (uint32_t)mid >= arc.count) continue;
        sz = bw_arc_member_size(&arc, mid);
        if (sz <= 16) continue;
        raw = (uint8_t *)malloc((size_t)sz);
        if (raw == NULL) continue;
        if (bw_arc_read_member(&arc, mid, raw, (uint32_t)sz) == sz) {
            if (raw[0] == 0x10u && memcmp(raw, "BTP0", 4) != 0) {
                work = decompress_lz10_buf(raw, (uint32_t)sz, &work_sz);
            } else {
                work = raw;
                raw = NULL;
                work_sz = (uint32_t)sz;
            }
            if (work != NULL && work_sz >= 24u && memcmp(work, "BTP0", 4) == 0 &&
                rd16_le(work + 4u) == 0xFEFFu) {
                uint16_t hsz = rd16_le(work + 12u);
                uint16_t nblk = rd16_le(work + 14u);
                uint32_t bi;
                if (hsz >= 16u && nblk > 0u && nblk <= 8u && (uint32_t)hsz + (uint32_t)nblk * 4u <= work_sz) {
                    for (bi = 0u; bi < nblk; bi++) {
                        uint32_t boff = rd32_le(work + hsz + bi * 4u);
                        if (boff + 16u <= work_sz && memcmp(work + boff, "PAT0", 4) == 0) {
                            pat0 = work + boff;
                            pat_sz = rd32_le(pat0 + 4u);
                            if (pat_sz == 0u || boff + pat_sz > work_sz) {
                                pat_sz = work_sz - boff;
                            }
                            parse_pat0_block_pairs(pat0, pat_sz, pairs, io_count, max_pairs);
                        }
                    }
                }
            }
            free(work);
        }
        free(raw);
    }
    bw_arc_close(&arc);
}

static int bgr555_dist(uint16_t a, uint16_t b)
{
    int dr = (int)(a & 31u) - (int)(b & 31u);
    int dg = (int)((a >> 5) & 31u) - (int)((b >> 5) & 31u);
    int db = (int)((a >> 10) & 31u) - (int)((b >> 10) & 31u);
    if (dr < 0) dr = -dr;
    if (dg < 0) dg = -dg;
    if (db < 0) db = -db;
    return dr + dg + db;
}

static int fly_name_hard_rejected(const char *name)
{
    static const char *const k_hard_reject[] = {
        "kage", "shadow", "hane", "feather",
        "kaze", "wind", "smoke", "kemuri", "cloud", "kumo",
        "aura", "ring", "star", "obi", "band",
        "hikari", "light", "mask"
    };
    size_t i;
    if (name == NULL || name[0] == '\0') return 0;
    for (i = 0u; i < sizeof(k_hard_reject) / sizeof(k_hard_reject[0]); i++) {
        if (ascii_strcasestr(name, k_hard_reject[i])) {
            return 1;
        }
    }
    return 0;
}

static int fly_name_rejected(const char *name)
{
    static const char *const k_scene_reject[] = {
        "bird", "tori", "line", "sky"
    };
    size_t i;
    if (fly_name_hard_rejected(name)) return 1;
    if (name == NULL || name[0] == '\0') return 0;
    for (i = 0u; i < sizeof(k_scene_reject) / sizeof(k_scene_reject[0]); i++) {
        if (ascii_strcasestr(name, k_scene_reject[i])) {
            return 1;
        }
    }
    return 0;
}

static int fly_name_hero_keyword(const char *name)
{
    static const char *const k_accept[] = {
        "hero", "boy", "girl", "player", "pl_",
        "h01", "h02", "f01", "m01", "w01",
        "shujin", "chara", "tr_", "pc_"
    };
    size_t i;
    if (name == NULL || name[0] == '\0') return 0;
    for (i = 0u; i < sizeof(k_accept) / sizeof(k_accept[0]); i++) {
        if (ascii_strcasestr(name, k_accept[i])) {
            return 1;
        }
    }
    return 0;
}

static int tex_name_indicates_up(const char *name)
{
    size_t len;
    if (name == NULL || name[0] == '\0') return 0;
    if (ascii_strcasestr(name, "_up") || ascii_strcasestr(name, "back") ||
        ascii_strcasestr(name, "ushiro")) {
        return 1;
    }
    len = strlen(name);
    if (len >= 2u && name[len - 2u] == '_' && (name[len - 1u] == 'u' || name[len - 1u] == 'U')) {
        return 1;
    }
    if (len >= 3u && name[len - 3u] == '_' && (name[len - 2u] == 'u' || name[len - 2u] == 'U') &&
        name[len - 1u] >= '0' && name[len - 1u] <= '9') {
        return 1;
    }
    return 0;
}

static int tex_name_indicates_leap(const char *name)
{
    if (name == NULL || name[0] == '\0') return 0;
    return ascii_strcasestr(name, "ball") || ascii_strcasestr(name, "throw") ||
           ascii_strcasestr(name, "cast") || ascii_strcasestr(name, "jump");
}

static int score_pal_against_vanilla(const uint16_t *cols, uint32_t n_cols)
{
    int vi;
    if (cols == NULL || n_cols < 4u) return 0;
    for (vi = 0; vi < 2; vi++) {
        uint32_t matched = 0u, ci, vc;
        int has_skin = 0;
        if (!g_vanilla_ow_pal_valid[vi]) continue;
        for (ci = 1u; ci < n_cols && ci < 32u; ci++) {
            uint16_t c = cols[ci];
            int r = (int)(c & 31u);
            int g = (int)((c >> 5) & 31u);
            int b = (int)((c >> 10) & 31u);
            if ((r <= 2 && g <= 2 && b <= 2) || (r >= 29 && g >= 29 && b >= 29)) {
                continue;
            }
            if (r >= 17 && g >= 11 && b >= 7 && r > b) {
                has_skin = 1;
            }
            for (vc = 1u; vc < 16u; vc++) {
                uint16_t v = g_vanilla_ow_pal[vi][vc];
                int vr = (int)(v & 31u);
                int vg = (int)((v >> 5) & 31u);
                int vb = (int)((v >> 10) & 31u);
                if ((vr <= 2 && vg <= 2 && vb <= 2) || (vr >= 29 && vg >= 29 && vb >= 29)) {
                    continue;
                }
                if (bgr555_dist(c, v) <= 5) {
                    matched++;
                    break;
                }
            }
        }
        /* Match front/side sprites with skin (3+ colors) or back/silhouette sprites (5+ colors). */
        if ((matched >= 3u && has_skin) || matched >= 5u) {
            return 1;
        }
    }
    return 0;
}

static int score_fmt7_against_vanilla(const uint8_t *tx, uint32_t w, uint32_t h)
{
    uint16_t uniq[32];
    uint32_t n_uniq = 0u, n = w * h, i;
    for (i = 0u; i < n && n_uniq < 32u; i++) {
        uint16_t v = rd16_le(tx + i * 2u);
        uint32_t j;
        int found = 0;
        if ((v & 0x8000u) == 0u) continue;
        v &= 0x7FFFu;
        for (j = 0u; j < n_uniq; j++) {
            if (uniq[j] == v) { found = 1; break; }
        }
        if (!found) uniq[n_uniq++] = v;
    }
    return score_pal_against_vanilla(uniq, n_uniq);
}

static uint32_t find_pal_index_by_name(const struct NitroDictView *pd, const char *name)
{
    uint32_t pi;
    if (pd == NULL || pd->count == 0u || name == NULL || name[0] == '\0') {
        return 0xFFFFFFFFu;
    }
    for (pi = 0u; pi < pd->count; pi++) {
        char cand[17];
        nitro_dict_name(pd, pi, cand);
        if (strcmp(cand, name) == 0) {
            return pi;
        }
    }
    return 0xFFFFFFFFu;
}

static void extract_tex_stem(const char *tname, char out_stem[17])
{
    uint32_t len;
    snprintf(out_stem, 17u, "%s", tname != NULL ? tname : "");
    len = (uint32_t)strlen(out_stem);
    while (len > 1u &&
           ((out_stem[len - 1u] >= '0' && out_stem[len - 1u] <= '9') || out_stem[len - 1u] == '_')) {
        out_stem[--len] = '\0';
    }
}

static uint32_t resolve_fly_tex_palette(
    const char *tname, uint32_t ti,
    const struct NitroDictView *pd,
    const struct FlyTexPalPair *pairs, uint32_t pair_count,
    const uint8_t *pal_is_hero)
{
    uint32_t pi;
    char want[24], stem[17];

    if (pd == NULL || pd->count == 0u) {
        return 0xFFFFFFFFu;
    }
    for (pi = 0u; pi < pair_count; pi++) {
        if (strcmp(pairs[pi].tex, tname) == 0) {
            uint32_t found = find_pal_index_by_name(pd, pairs[pi].pal);
            if (found != 0xFFFFFFFFu) return found;
        }
    }
    snprintf(want, sizeof(want), "%s_pl", tname);
    pi = find_pal_index_by_name(pd, want);
    if (pi != 0xFFFFFFFFu) return pi;

    pi = find_pal_index_by_name(pd, tname);
    if (pi != 0xFFFFFFFFu) return pi;

    /* Stem match for animated frames (e.g. hero_01 -> hero_pl, hero, or sibling pair hero_02) */
    extract_tex_stem(tname, stem);
    if (strlen(stem) >= 2u) {
        snprintf(want, sizeof(want), "%s_pl", stem);
        pi = find_pal_index_by_name(pd, want);
        if (pi != 0xFFFFFFFFu) return pi;
        pi = find_pal_index_by_name(pd, stem);
        if (pi != 0xFFFFFFFFu) return pi;
        for (pi = 0u; pi < pair_count; pi++) {
            char pstem[17];
            extract_tex_stem(pairs[pi].tex, pstem);
            if (strcmp(pstem, stem) == 0) {
                uint32_t found = find_pal_index_by_name(pd, pairs[pi].pal);
                if (found != 0xFFFFFFFFu) return found;
            }
        }
    }

    if (pd->count == 1u) return 0u;
    if (pal_is_hero != NULL && fly_name_hero_keyword(tname) && !fly_name_hard_rejected(tname)) {
        for (pi = 0u; pi < pd->count && pi < FLY_PAL_MAX; pi++) {
            if (pal_is_hero[pi]) return pi;
        }
    }
    return (ti < pd->count) ? ti : 0u;
}

static uint32_t nitro_tex_bytes(uint32_t fmt, uint32_t w, uint32_t h)
{
    uint32_t n = w * h;
    switch (fmt) {
    case 2u: return n / 4u;
    case 3u: return n / 2u;
    case 1u: case 4u: case 6u: return n;
    case 7u: return n * 2u;
    default: return 0u;
    }
}

static uint32_t read_tex_pixel_idx(const uint8_t *tx, uint32_t fmt, uint32_t w, uint32_t x, uint32_t y)
{
    uint32_t px = y * w + x;
    switch (fmt) {
    case 3u: {
        uint8_t b = tx[px >> 1];
        return (px & 1u) ? (uint32_t)(b >> 4) : (uint32_t)(b & 0x0Fu);
    }
    case 4u: return (uint32_t)tx[px];
    case 1u: return (uint32_t)(tx[px] & 0x1Fu);
    case 6u: return (uint32_t)(tx[px] & 7u);
    case 7u: return (uint32_t)(rd16_le(tx + px * 2u) & 0x8000u) ? 1u : 0u;
    default: return 0u;
    }
}

static void write_tex_pixel(uint8_t *tx, uint32_t fmt, uint32_t w, uint32_t x, uint32_t y, uint32_t pi, uint16_t bgr)
{
    uint32_t px = y * w + x;
    switch (fmt) {
    case 3u: {
        uint8_t *bp = &tx[px >> 1];
        if ((px & 1u) != 0u) {
            *bp = (uint8_t)((*bp & 0x0Fu) | ((pi & 0x0Fu) << 4));
        } else {
            *bp = (uint8_t)((*bp & 0xF0u) | (pi & 0x0Fu));
        }
        break;
    }
    case 4u:
        tx[px] = (uint8_t)(pi & 0xFFu);
        break;
    case 1u:
        tx[px] = (pi == 0u) ? 0u : (uint8_t)((7u << 5) | (pi & 0x1Fu));
        break;
    case 6u:
        tx[px] = (pi == 0u) ? 0u : (uint8_t)((31u << 3) | (pi & 0x07u));
        break;
    case 7u:
        wr16_le(tx + px * 2u, (pi == 0u) ? 0u : (uint16_t)(0x8000u | (bgr & 0x7FFFu)));
        break;
    default:
        break;
    }
}

static void blit_view_frame_to_tex(
    uint8_t *tx, uint32_t fmt, uint32_t tw, uint32_t th,
    uint32_t dx, uint32_t dy, uint32_t dw, uint32_t dh,
    const struct Btx0IndexedView *view, uint32_t pose_idx)
{
    uint32_t fidx = (view->n_frames > 0u) ? (pose_idx % view->n_frames) : 0u;
    const uint8_t *src = view->texels + fidx * 512u;
    uint32_t x, y;
    for (y = 0u; y < dh && dy + y < th; y++) {
        uint32_t sy = (dh == 32u) ? y : ((y * 32u) / dh);
        for (x = 0u; x < dw && dx + x < tw; x++) {
            uint32_t sx = (dw == 32u) ? x : ((x * 32u) / dw);
            uint32_t spi = sy * 32u + sx;
            uint8_t sb = src[spi >> 1];
            uint32_t pi = (spi & 1u) ? (uint32_t)(sb >> 4) : (uint32_t)(sb & 0x0Fu);
            if (fmt == 6u && pi > 7u) {
                pi = 1u + (pi % 7u);
            }
            write_tex_pixel(tx, fmt, tw, dx + x, dy + y, pi, view->pal[pi & 15u]);
        }
    }
}

static int patch_fly_tex0_block(
    uint8_t *tex0, uint32_t tex_sz,
    const struct Btx0IndexedView *fly,
    const struct Btx0IndexedView *walk,
    const struct FlyTexPalPair *pairs, uint32_t pair_count,
    uint32_t member, int is_landing, int *io_match_counter)
{
    static const uint8_t k_takeoff_seq[4] = { 0u, 1u, 2u, 2u };
    static const uint8_t k_landing_seq[4] = { 2u, 3u, 3u, 0u };
    struct NitroDictView td, pd;
    uint32_t tex_dict_ofs, tex_data_ofs, pal_data_ofs, pal_dict_ofs, ti, pi;
    uint8_t pal_is_hero[FLY_PAL_MAX];
    uint8_t pal_matched_colors[FLY_PAL_MAX];
    uint8_t pal_write_cols[FLY_PAL_MAX];
    uint32_t pal_offs[FLY_PAL_MAX];
    uint32_t pal_ncols[FLY_PAL_MAX];
    int patched_any = 0;

    memset(&td, 0, sizeof(td));
    memset(&pd, 0, sizeof(pd));

    if (tex0 == NULL || tex_sz < 0x3Cu || memcmp(tex0, "TEX0", 4) != 0) {
        return 0;
    }
    tex_dict_ofs = rd16_le(tex0 + 0x0Eu);
    if (tex_dict_ofs < 0x3Cu || tex_dict_ofs >= tex_sz) {
        tex_dict_ofs = 0x3Cu;
    }
    tex_data_ofs = rd32_le(tex0 + 0x14u);
    pal_data_ofs = rd32_le(tex0 + 0x38u);
    if (tex_data_ofs >= tex_sz || pal_data_ofs > tex_sz) {
        if (!g_fly_logged) {
            fprintf(stderr, "eidos: player_pack: fly a/1/1/5[%u] TEX0 bad offsets tex=%u pal=%u sz=%u\n",
                    (unsigned)member, (unsigned)tex_data_ofs, (unsigned)pal_data_ofs, (unsigned)tex_sz);
        }
        return 0;
    }
    if (!parse_nitro_dict(tex0, tex_sz, tex_dict_ofs, &td) || td.entry_size != 8u) {
        if (!g_fly_logged) {
            fprintf(stderr, "eidos: player_pack: fly a/1/1/5[%u] TEX0 dict parse failed (sz=%u ofs=%u cnt=%u esz=%u)\n",
                    (unsigned)member, (unsigned)tex_sz, (unsigned)tex_dict_ofs,
                    (unsigned)td.count, (unsigned)td.entry_size);
        }
        return 0;
    }
    pal_dict_ofs = rd16_le(tex0 + 0x34u);
    if (pal_dict_ofs < 0x3Cu || pal_dict_ofs >= tex_sz) {
        pal_dict_ofs = tex_dict_ofs + rd16_le(tex0 + tex_dict_ofs + 2u);
    }
    if (!parse_nitro_dict(tex0, tex_sz, pal_dict_ofs, &pd) || pd.entry_size != 4u) {
        memset(&pd, 0, sizeof(pd));
    }

    /* Pass 1: snapshot original palettes BEFORE mutating any palette bytes */
    memset(pal_is_hero, 0, sizeof(pal_is_hero));
    memset(pal_matched_colors, 0, sizeof(pal_matched_colors));
    memset(pal_write_cols, 0, sizeof(pal_write_cols));
    memset(pal_offs, 0, sizeof(pal_offs));
    memset(pal_ncols, 0, sizeof(pal_ncols));
    for (pi = 0u; pi < pd.count && pi < FLY_PAL_MAX; pi++) {
        char pname[17];
        uint16_t orig_cols[32];
        uint32_t poff = pal_data_ofs + (uint32_t)rd16_le(pd.records + pi * 4u) * 8u;
        uint32_t pend = tex_sz, pj, ncols = 0u, ci;
        int col_match;
        nitro_dict_name(&pd, pi, pname);
        for (pj = 0u; pj < pd.count; pj++) {
            uint32_t other = pal_data_ofs + (uint32_t)rd16_le(pd.records + pj * 4u) * 8u;
            if (other > poff && other < pend) {
                pend = other;
            }
        }
        if (poff < pend) {
            ncols = (pend - poff) / 2u;
            if (ncols > 32u) ncols = 32u;
            for (ci = 0u; ci < ncols; ci++) {
                orig_cols[ci] = rd16_le(tex0 + poff + ci * 2u);
            }
        }
        pal_offs[pi] = poff;
        pal_ncols[pi] = ncols;
        col_match = score_pal_against_vanilla(orig_cols, ncols);
        if (col_match) {
            pal_matched_colors[pi] = 1u;
            pal_is_hero[pi] = 1u;
        } else if (fly_name_hero_keyword(pname) && !fly_name_hard_rejected(pname)) {
            pal_is_hero[pi] = 1u;
        }
    }

    /* Pass 2: match & patch textures cleanly without touching palettes yet */
    for (ti = 0u; ti < td.count; ti++) {
        const uint8_t *rec = td.records + ti * 8u;
        char tname[17], pname[17];
        uint32_t off = tex_data_ofs + (uint32_t)rd16_le(rec) * 8u;
        uint16_t params = rd16_le(rec + 2u);
        uint32_t w = 8u << ((params >> 4) & 7u);
        uint32_t h = 8u << ((params >> 7) & 7u);
        uint32_t fmt = (params >> 10) & 7u;
        uint32_t tbytes = nitro_tex_bytes(fmt, w, h);
        uint32_t chosen_pi;
        int match = 0;

        nitro_dict_name(&td, ti, tname);
        pname[0] = '\0';
        if (tbytes == 0u || off + tbytes > tex_sz) {
            continue;
        }
        chosen_pi = (fmt != 7u) ? resolve_fly_tex_palette(tname, ti, &pd, pairs, pair_count, pal_is_hero) : 0xFFFFFFFFu;
        if (chosen_pi < pd.count) {
            nitro_dict_name(&pd, chosen_pi, pname);
        }

        if (w >= 16u && h >= 16u) {
            if (fly_name_hard_rejected(tname) || fly_name_hard_rejected(pname)) {
                match = 0;
            } else if (fly_name_hero_keyword(tname)) {
                match = 1;
            } else if (chosen_pi < FLY_PAL_MAX && chosen_pi < pd.count && pal_matched_colors[chosen_pi]) {
                match = 1;
            } else if (fly_name_rejected(tname) || fly_name_rejected(pname)) {
                match = 0;
            } else if (fmt == 7u) {
                match = score_fmt7_against_vanilla(tex0 + off, w, h);
            } else if (chosen_pi < FLY_PAL_MAX && chosen_pi < pd.count && pal_is_hero[chosen_pi]) {
                match = 1;
            }
        }
        if (!g_fly_logged) {
            fprintf(stderr, "eidos: player_pack: fly a/1/1/5[%u] tex[%u] '%s' %ux%u fmt=%u pal='%s' -> %s\n",
                    (unsigned)member, (unsigned)ti, tname,
                    (unsigned)w, (unsigned)h, (unsigned)fmt, pname,
                    match ? "PATCH" : "skip");
        }
        if (!match) {
            continue;
        }
        if (fmt != 3u && fmt != 4u && fmt != 1u && fmt != 6u && fmt != 7u) {
            continue;
        }

        {
            uint8_t *tx = tex0 + off;
            const uint8_t *seq = is_landing ? k_landing_seq : k_takeoff_seq;
            const struct Btx0IndexedView *src_view = fly;
            uint32_t base_pose;

            if (walk != NULL && tex_name_indicates_up(tname)) {
                src_view = walk;
                base_pose = 0u; /* Custom Boy Stand Up */
            } else if (tex_name_indicates_leap(tname)) {
                base_pose = 1u; /* Custom Boy Leap / Throw */
            } else {
                base_pose = seq[(*io_match_counter) & 3];
            }
            (*io_match_counter)++;

            if (w == 32u && h == 32u) {
                memset(tx, 0, tbytes);
                blit_view_frame_to_tex(tx, fmt, w, h, 0u, 0u, 32u, 32u, src_view, base_pose);
            } else if (w == 32u && h >= 64u) {
                uint32_t rows = h / 32u, ri;
                memset(tx, 0, tbytes);
                for (ri = 0u; ri < rows; ri++) {
                    uint32_t f = (src_view == walk) ? 0u : seq[ri & 3u];
                    blit_view_frame_to_tex(tx, fmt, w, h, 0u, ri * 32u, 32u, 32u, src_view, f);
                }
            } else {
                /* Multi-cell sheet vs single large sprite */
                uint32_t gx = w / 32u, gy = h / 32u, cy, cx;
                uint32_t occ_count = 0u;
                uint32_t bmin_x = w, bmin_y = h, bmax_x = 0u, bmax_y = 0u;
                int any_px = 0;

                for (cy = 0u; cy < gy; cy++) {
                    for (cx = 0u; cx < gx; cx++) {
                        int cell_occ = 0;
                        uint32_t ly, lx;
                        for (ly = 0u; ly < 32u && !cell_occ; ly++) {
                            for (lx = 0u; lx < 32u; lx++) {
                                if (read_tex_pixel_idx(tx, fmt, w, cx * 32u + lx, cy * 32u + ly) != 0u) {
                                    cell_occ = 1;
                                    break;
                                }
                            }
                        }
                        if (cell_occ) occ_count++;
                    }
                }
                if (occ_count >= 2u) {
                    uint32_t ci_idx = 0u;
                    for (cy = 0u; cy < gy; cy++) {
                        for (cx = 0u; cx < gx; cx++) {
                            int cell_occ = 0;
                            uint32_t ly, lx;
                            for (ly = 0u; ly < 32u && !cell_occ; ly++) {
                                for (lx = 0u; lx < 32u; lx++) {
                                    if (read_tex_pixel_idx(tx, fmt, w, cx * 32u + lx, cy * 32u + ly) != 0u) {
                                        cell_occ = 1;
                                        break;
                                    }
                                }
                            }
                            if (cell_occ) {
                                uint32_t f = (src_view == walk) ? 0u : seq[ci_idx & 3u];
                                for (ly = 0u; ly < 32u; ly++) {
                                    for (lx = 0u; lx < 32u; lx++) {
                                        write_tex_pixel(tx, fmt, w, cx * 32u + lx, cy * 32u + ly, 0u, 0u);
                                    }
                                }
                                blit_view_frame_to_tex(tx, fmt, w, h, cx * 32u, cy * 32u, 32u, 32u, src_view, f);
                                ci_idx++;
                            }
                        }
                    }
                } else {
                    uint32_t y, x;
                    for (y = 0u; y < h; y++) {
                        for (x = 0u; x < w; x++) {
                            if (read_tex_pixel_idx(tx, fmt, w, x, y) != 0u) {
                                if (x < bmin_x) bmin_x = x;
                                if (x > bmax_x) bmax_x = x;
                                if (y < bmin_y) bmin_y = y;
                                if (y > bmax_y) bmax_y = y;
                                any_px = 1;
                            }
                        }
                    }
                    memset(tx, 0, tbytes);
                    if (any_px && bmax_x >= bmin_x && bmax_y >= bmin_y) {
                        uint32_t bw = bmax_x - bmin_x + 1u;
                        uint32_t bh = bmax_y - bmin_y + 1u;
                        uint32_t sz_sq = (bw < bh) ? bw : bh;
                        uint32_t dx = bmin_x + (bw - sz_sq) / 2u;
                        uint32_t dy = bmax_y + 1u - sz_sq;
                        if (sz_sq < 8u) { dx = 0u; dy = 0u; sz_sq = (w < h) ? w : h; }
                        blit_view_frame_to_tex(tx, fmt, w, h, dx, dy, sz_sq, sz_sq, src_view, base_pose);
                    } else {
                        uint32_t sz_sq = (w < h) ? w : h;
                        blit_view_frame_to_tex(tx, fmt, w, h, (w - sz_sq) / 2u, (h - sz_sq) / 2u, sz_sq, sz_sq, src_view, base_pose);
                    }
                }
            }
        }

        if (fmt != 7u && chosen_pi < FLY_PAL_MAX && chosen_pi < pd.count) {
            uint8_t want_cols = (fmt == 6u) ? 8u : 16u;
            if (want_cols > pal_write_cols[chosen_pi]) {
                pal_write_cols[chosen_pi] = want_cols;
            }
        }
        patched_any = 1;
    }

    /* Pass 3: update all matched hero palettes cleanly at the end */
    for (pi = 0u; pi < pd.count && pi < FLY_PAL_MAX; pi++) {
        uint32_t write_cols = pal_write_cols[pi];
        uint32_t ci;
        if (write_cols < 2u || pal_offs[pi] == 0u || pal_ncols[pi] < 2u) {
            continue;
        }
        if (write_cols > pal_ncols[pi]) write_cols = pal_ncols[pi];
        for (ci = 1u; ci < write_cols; ci++) {
            wr16_le(tex0 + pal_offs[pi] + ci * 2u, fly->pal[ci]);
        }
    }

    return patched_any;
}

static void patch_fly_bmd0_inplace(
    const struct PokebwFlyMember *fm,
    const struct Btx0IndexedView *fly,
    const struct Btx0IndexedView *walk)
{
    uint8_t *work = NULL;
    uint32_t work_sz = 0u, pair_count = 0u;
    int was_lz10 = 0;
    uint32_t at = 0u;
    int patched = 0, match_counter = 0;
    struct FlyTexPalPair pairs[FLY_PAIR_MAX];

    if (fm == NULL || !fm->valid || fm->backup.data == NULL || fm->backup.size < 16u || fly == NULL) {
        return;
    }
    if (fm->backup.data[0] == 0x10u && memcmp(fm->backup.data, "BMD0", 4) != 0 &&
        memcmp(fm->backup.data, "BTX0", 4) != 0) {
        work = decompress_lz10_buf(fm->backup.data, fm->backup.size, &work_sz);
        was_lz10 = 1;
    } else {
        work_sz = fm->backup.size;
        work = (uint8_t *)malloc(work_sz);
        if (work != NULL) {
            memcpy(work, fm->backup.data, work_sz);
        }
    }
    if (work == NULL || work_sz < 16u) {
        free(work);
        return;
    }

    /* Collect MDL0 & companion BTP0 (PAT0) texture->palette pairings before patching TEX0 */
    memset(pairs, 0, sizeof(pairs));
    at = 0u;
    while (at + 16u <= work_sz) {
        if (memcmp(work + at, "BMD0", 4) == 0 && rd16_le(work + at + 4u) == 0xFEFFu) {
            uint32_t fsz = rd32_le(work + at + 8u);
            uint16_t hsz = rd16_le(work + at + 12u);
            uint16_t nblk = rd16_le(work + at + 14u);
            if (fsz == 0u || at + fsz > work_sz) fsz = work_sz - at;
            if (hsz >= 16u && nblk > 0u && nblk <= 8u && hsz + (uint32_t)nblk * 4u <= fsz) {
                uint32_t bi;
                for (bi = 0u; bi < nblk; bi++) {
                    uint32_t boff = rd32_le(work + at + hsz + bi * 4u);
                    if (boff + 16u <= fsz && memcmp(work + at + boff, "MDL0", 4) == 0) {
                        uint32_t bsz = rd32_le(work + at + boff + 4u);
                        if (bsz == 0u || boff + bsz > fsz) bsz = fsz - boff;
                        collect_mdl0_tex_pal_pairs(work + at + boff, bsz, pairs, &pair_count, FLY_PAIR_MAX);
                    }
                }
                at += fsz;
                continue;
            }
        }
        at += 4u;
    }
    collect_btp0_tex_pal_pairs(fm, pairs, &pair_count, FLY_PAIR_MAX);

    at = 0u;
    while (at + 16u <= work_sz) {
        if ((memcmp(work + at, "BMD0", 4) == 0 || memcmp(work + at, "BTX0", 4) == 0) &&
            rd16_le(work + at + 4u) == 0xFEFFu) {
            uint32_t fsz = rd32_le(work + at + 8u);
            uint16_t hsz = rd16_le(work + at + 12u);
            uint16_t nblk = rd16_le(work + at + 14u);
            if (fsz == 0u || at + fsz > work_sz) fsz = work_sz - at;
            if (hsz >= 16u && nblk > 0u && nblk <= 8u && hsz + (uint32_t)nblk * 4u <= fsz) {
                uint32_t bi;
                for (bi = 0u; bi < nblk; bi++) {
                    uint32_t boff = rd32_le(work + at + hsz + bi * 4u);
                    if (boff + 0x3Cu <= fsz && memcmp(work + at + boff, "TEX0", 4) == 0) {
                        uint32_t bsz = rd32_le(work + at + boff + 4u);
                        if (bsz == 0u || boff + bsz > fsz) bsz = fsz - boff;
                        if (patch_fly_tex0_block(work + at + boff, bsz, fly, walk,
                                                 pairs, pair_count,
                                                 fm->member, fm->is_landing, &match_counter)) {
                            patched = 1;
                        }
                    }
                }
                at += fsz;
                continue;
            }
        }
        at += 4u;
    }

    if (patched) {
        if (was_lz10) {
            uint32_t lz_sz = 0u;
            uint8_t *lz = wrap_lz10_literal(work, work_sz, &lz_sz);
            if (lz != NULL) {
                (void)bw_vfs_mem_set("", "a/1/1/5", fm->member, lz, lz_sz);
                free(lz);
            }
        } else {
            (void)bw_vfs_mem_set("", "a/1/1/5", fm->member, work, work_sz);
        }
    }
    free(work);
}

/* 3. NCER / NANR-aware NCGR+NCLR patcher for a/0/3/1 (Start Menu/GTS) & a/1/7/0 (New Game Intro) */
static void ds_oam_size(int shape, int size, int *out_w, int *out_h)
{
    static const uint8_t k_w[3][4] = {
        { 8, 16, 32, 64 },
        { 16, 32, 32, 64 },
        { 8, 8, 16, 32 },
    };
    static const uint8_t k_h[3][4] = {
        { 8, 16, 32, 64 },
        { 8, 8, 16, 32 },
        { 16, 32, 32, 64 },
    };
    if (shape < 0 || shape > 2 || size < 0 || size > 3) {
        *out_w = 0; *out_h = 0;
        return;
    }
    *out_w = k_w[shape][size];
    *out_h = k_h[shape][size];
}

static int parse_cell_dir_frame_from_nanr(
    const uint8_t *nanr, uint32_t nanr_sz,
    uint32_t ncells, uint8_t *out_dir, int8_t *out_frm)
{
    uint32_t knba_sz = 0u, lbal_sz = 0u;
    const uint8_t *knba = find_nitro_section(nanr, nanr_sz, "KNBA", &knba_sz);
    const uint8_t *lbal = find_nitro_section(nanr, nanr_sz, "LBAL", &lbal_sz);
    uint32_t nseq, nelem, seq_off, elem_off, frm_off, s;

    if (knba == NULL || knba_sz < 0x1Cu || lbal == NULL || lbal_sz < 12u) {
        return 0;
    }
    nseq = rd16_le(knba + 8u);
    nelem = rd16_le(knba + 10u);
    seq_off = 8u + rd32_le(knba + 12u);
    elem_off = 8u + rd32_le(knba + 16u);
    frm_off = 8u + rd32_le(knba + 20u);
    if (seq_off + nseq * 16u > knba_sz || elem_off + nelem * 8u > knba_sz || frm_off > knba_sz) {
        return 0;
    }

    for (s = 0u; s < nseq; s++) {
        uint32_t nm_off, first, last, e, step = 0u;
        const char *name;
        int dir = -1, is_loop = 0;

        if (8u + (s + 1u) * 4u > lbal_sz) break;
        nm_off = 8u + rd32_le(lbal + 8u + s * 4u);
        if (nm_off >= lbal_sz) continue;
        name = (const char *)(lbal + nm_off);

        if (ascii_strcasestr(name, "bottom") || ascii_strcasestr(name, "down")) dir = 0;
        else if (ascii_strcasestr(name, "top") || ascii_strcasestr(name, "up")) dir = 1;
        else if (ascii_strcasestr(name, "left")) dir = 2;
        else if (ascii_strcasestr(name, "right")) dir = 3;
        if (dir < 0) continue;
        if (ascii_strcasestr(name, "loop") || ascii_strcasestr(name, "dash") || ascii_strcasestr(name, "run")) {
            is_loop = 1;
        }

        first = rd32_le(knba + seq_off + s * 16u + 12u) / 8u;
        last = (s + 1u < nseq) ? (rd32_le(knba + seq_off + (s + 1u) * 16u + 12u) / 8u) : nelem;
        if (last > nelem) last = nelem;
        for (e = first; e < last && step < 8u; e++, step++) {
            uint32_t fdata = rd32_le(knba + elem_off + e * 8u);
            if (frm_off + fdata + 2u <= knba_sz) {
                uint16_t cell_id = rd16_le(knba + frm_off + fdata);
                if (cell_id < ncells) {
                    out_dir[cell_id] = (uint8_t)dir;
                    out_frm[cell_id] = is_loop ? (int8_t)(step & 3u) : (int8_t)-1;
                }
            }
        }
    }
    return 1;
}

static void write_ncgr_4bpp_oam_from_canvas(
    uint8_t *px_dst, uint32_t px_avail, int tx_cnt, int linear, uint32_t mapping,
    const uint8_t *canvas, int cw, int ch, int min_x, int min_y,
    int ox, int oy, int ow, int oh, int hflip, int vflip, int tile)
{
    int y, x;
    int block_byte = (tile << mapping) * 32;
    int row_tiles = (tx_cnt == 0xFFFF || tx_cnt == 0) ? (ow / 8) : tx_cnt;

    for (y = 0; y < oh; y++) {
        int sy_c = vflip ? (oh - 1 - y) : y;
        int cy = oy + sy_c - min_y;
        for (x = 0; x < ow; x++) {
            int sx_c = hflip ? (ow - 1 - x) : x;
            int cx = ox + sx_c - min_x;
            uint32_t pi = 0u;
            uint32_t byte_idx, nibble;

            if (cx >= 0 && cx < cw && cy >= 0 && cy < ch) {
                pi = canvas[cy * cw + cx] & 0x0Fu;
            }
            if (linear) {
                uint32_t start_x = (uint32_t)((tile << mapping) % (uint32_t)(row_tiles > 0 ? row_tiles : 1)) * 8u;
                uint32_t start_y = (uint32_t)((tile << mapping) / (uint32_t)(row_tiles > 0 ? row_tiles : 1)) * 8u;
                uint32_t pid = (start_y + (uint32_t)y) * (uint32_t)(row_tiles * 8) + (start_x + (uint32_t)x);
                byte_idx = pid >> 1;
                nibble = pid & 1u;
            } else {
                uint32_t tile_x = (uint32_t)(x >> 3);
                uint32_t tile_y = (uint32_t)(y >> 3);
                uint32_t t_off = (uint32_t)block_byte + (tile_y * (uint32_t)row_tiles + tile_x) * 32u;
                uint32_t pid = (uint32_t)(y & 7) * 8u + (uint32_t)(x & 7);
                byte_idx = t_off + (pid >> 1);
                nibble = pid & 1u;
            }
            if (byte_idx < px_avail) {
                if (nibble != 0u) {
                    px_dst[byte_idx] = (uint8_t)((px_dst[byte_idx] & 0x0Fu) | (pi << 4));
                } else {
                    px_dst[byte_idx] = (uint8_t)((px_dst[byte_idx] & 0xF0u) | pi);
                }
            }
        }
    }
}

static void patch_nclr_row0(const char *arc, uint32_t member, const struct PokebwVfsBackup *bak, const uint16_t pal16[16])
{
    uint8_t *buf;
    uint32_t ttlp_sz = 0u, cofs, i;
    const uint8_t *ttlp;
    if (bak == NULL || !bak->valid || bak->data == NULL || bak->size < 0x28u) {
        return;
    }
    buf = (uint8_t *)malloc(bak->size);
    if (buf == NULL) return;
    memcpy(buf, bak->data, bak->size);
    ttlp = find_nitro_section(buf, bak->size, "TTLP", &ttlp_sz);
    if (ttlp != NULL && ttlp_sz >= 0x18u) {
        uint32_t ttlp_off = (uint32_t)(ttlp - buf);
        cofs = 8u + rd32_le(ttlp + 0x14u);
        if (cofs + 32u <= ttlp_sz) {
            for (i = 0u; i < 16u; i++) {
                wr16_le(buf + ttlp_off + cofs + i * 2u, pal16[i]);
            }
        }
    }
    (void)bw_vfs_mem_set("", arc, member, buf, bak->size);
    free(buf);
}

static void patch_sprite_bundle_from_walk(
    const char *arc, uint32_t ncgr_member,
    const struct PokebwVfsBackup *ncer_bak,
    const struct PokebwVfsBackup *nanr_bak,
    const struct PokebwVfsBackup *ncgr_bak,
    const struct Btx0IndexedView *walk)
{
    static const uint8_t k_dir_map[4] = { 1u, 0u, 2u, 3u }; /* 0=down->walk3, 1=up->walk0, 2=left->walk6, 3=right->walk9 */
    static const uint8_t k_walk_seq[4][4] = {
        { 4u, 3u, 5u, 3u },   /* Down */
        { 1u, 0u, 2u, 0u },   /* Up */
        { 7u, 6u, 8u, 6u },   /* Left */
        { 10u, 9u, 11u, 9u }, /* Right */
    };
    uint32_t kbec_sz = 0u, rahc_sz = 0u, work_sz = 0u;
    const uint8_t *kbec, *rahc;
    uint8_t *work = NULL;
    int was_lz10 = 0;
    uint32_t ncells, ctype, rec_off, mapping, cell_sz, oam_base, ci;
    uint32_t tx_cnt, linear, data_off, px_avail;
    uint8_t *px_dst;
    uint8_t cell_dir[64];
    int8_t  cell_frm[64];

    if (ncer_bak == NULL || !ncer_bak->valid || ncgr_bak == NULL || !ncgr_bak->valid || walk == NULL) {
        return;
    }
    kbec = find_nitro_section(ncer_bak->data, ncer_bak->size, "KBEC", &kbec_sz);
    if (kbec == NULL || kbec_sz < 24u) {
        return;
    }
    ncells = rd16_le(kbec + 8u);
    ctype = rd16_le(kbec + 10u);
    rec_off = 8u + rd32_le(kbec + 12u);
    mapping = rd32_le(kbec + 16u);
    cell_sz = (ctype == 1u) ? 16u : 8u;
    oam_base = rec_off + ncells * cell_sz;
    if (ncells == 0u || ncells > 64u || oam_base > kbec_sz) {
        return;
    }

    if (ncgr_bak->data[0] == 0x10u && memcmp(ncgr_bak->data, "RGCN", 4) != 0) {
        work = decompress_lz10_buf(ncgr_bak->data, ncgr_bak->size, &work_sz);
        was_lz10 = 1;
    } else {
        work_sz = ncgr_bak->size;
        work = (uint8_t *)malloc(work_sz);
        if (work != NULL) memcpy(work, ncgr_bak->data, work_sz);
    }
    if (work == NULL) return;
    rahc = find_nitro_section(work, work_sz, "RAHC", &rahc_sz);
    if (rahc == NULL || rahc_sz < 0x20u || rd32_le(rahc + 0x0Cu) != 3u) {
        free(work);
        return;
    }
    tx_cnt = rd16_le(rahc + 0x0Au);
    linear = rd32_le(rahc + 0x14u);
    data_off = 8u + rd32_le(rahc + 0x1Cu);
    if (data_off >= rahc_sz) {
        free(work);
        return;
    }
    px_dst = work + (uint32_t)(rahc - work) + data_off;
    px_avail = rahc_sz - data_off;

    memset(cell_dir, 0, sizeof(cell_dir));
    memset(cell_frm, -1, sizeof(cell_frm));
    if (nanr_bak != NULL && nanr_bak->valid) {
        (void)parse_cell_dir_frame_from_nanr(nanr_bak->data, nanr_bak->size, ncells, cell_dir, cell_frm);
    }

    for (ci = 0u; ci < ncells; ci++) {
        const uint8_t *cell = kbec + rec_off + ci * cell_sz;
        uint32_t noam = rd16_le(cell);
        uint32_t oam_off = oam_base + rd32_le(cell + 4u);
        int min_x = 1000, min_y = 1000, max_x = -1000, max_y = -1000;
        uint32_t oi, fidx;
        uint8_t canvas[32 * 32];
        int cw, ch, dx, dy;

        if (noam == 0u || oam_off + noam * 6u > kbec_sz) continue;
        for (oi = 0u; oi < noam; oi++) {
            const uint8_t *o = kbec + oam_off + oi * 6u;
            uint16_t a0 = rd16_le(o), a1 = rd16_le(o + 2u);
            int y = (int)(int8_t)(a0 & 0xFFu);
            int x = (int)(a1 & 0x1FFu);
            int ow = 0, oh = 0;
            if (x >= 256) x -= 512;
            ds_oam_size((int)((a0 >> 14) & 3u), (int)((a1 >> 14) & 3u), &ow, &oh);
            if (ow <= 0 || oh <= 0) continue;
            if (x < min_x) min_x = x;
            if (y < min_y) min_y = y;
            if (x + ow > max_x) max_x = x + ow;
            if (y + oh > max_y) max_y = y + oh;
        }
        if (max_x <= min_x || max_y <= min_y) continue;
        cw = max_x - min_x;
        ch = max_y - min_y;
        if (cw > 64 || ch > 64) continue;

        {
            uint32_t dir = cell_dir[ci] & 3u;
            int8_t frm = cell_frm[ci];
            if (frm < 0) {
                fidx = (uint32_t)(k_dir_map[dir] * 3u);
            } else {
                fidx = (uint32_t)k_walk_seq[dir][frm & 3];
            }
            if (fidx >= walk->n_frames) fidx = 3u % walk->n_frames;
        }
        memset(canvas, 0, sizeof(canvas));
        /* Center 32x32 sprite horizontally and align bottom to cell bottom */
        dx = (32 - cw) / 2;
        dy = (32 - ch);
        if (dy < 0) dy = 0;
        if (dx < 0) dx = 0;
        {
            const uint8_t *src = walk->texels + fidx * 512u;
            int y, x;
            for (y = 0; y < 32 && y < ch; y++) {
                int sy = (ch >= 32) ? y : (y + dy);
                if (sy >= 32) continue;
                for (x = 0; x < 32 && x < cw; x++) {
                    int sx = (cw >= 32) ? x : (x + dx);
                    if (sx >= 32) continue;
                    {
                        uint32_t spi = (uint32_t)(sy * 32 + sx);
                        uint8_t sb = src[spi >> 1];
                        canvas[y * 32 + x] = (spi & 1u) ? (uint8_t)(sb >> 4) : (uint8_t)(sb & 0x0Fu);
                    }
                }
            }
        }

        for (oi = 0u; oi < noam; oi++) {
            const uint8_t *o = kbec + oam_off + oi * 6u;
            uint16_t a0 = rd16_le(o), a1 = rd16_le(o + 2u), a2 = rd16_le(o + 4u);
            int y = (int)(int8_t)(a0 & 0xFFu);
            int affine = (int)((a0 >> 8) & 1u);
            int x = (int)(a1 & 0x1FFu);
            int hflip = affine ? 0 : (int)((a1 >> 12) & 1u);
            int vflip = affine ? 0 : (int)((a1 >> 13) & 1u);
            int ow = 0, oh = 0;
            int tile = (int)(a2 & 0x3FFu);
            if (x >= 256) x -= 512;
            ds_oam_size((int)((a0 >> 14) & 3u), (int)((a1 >> 14) & 3u), &ow, &oh);
            if (ow <= 0 || oh <= 0) continue;
            write_ncgr_4bpp_oam_from_canvas(
                px_dst, px_avail, (int)tx_cnt, (int)linear, mapping,
                canvas, 32, 32, min_x, min_y,
                x, y, ow, oh, hflip, vflip, tile);
        }
    }

    if (was_lz10) {
        uint32_t lz_sz = 0u;
        uint8_t *lz = wrap_lz10_literal(work, work_sz, &lz_sz);
        if (lz != NULL) {
            (void)bw_vfs_mem_set("", arc, ncgr_member, lz, lz_sz);
            free(lz);
        }
    } else {
        (void)bw_vfs_mem_set("", arc, ncgr_member, work, work_sz);
    }
    free(work);
}

static int decode_front_indexed80(int pack_mode, uint8_t out_idx[80 * 80], uint16_t out_pal[16])
{
    const struct PokebwPackSlot *ncgr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCGR);
    const struct PokebwPackSlot *nclr = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FRONT_NCLR);
    uint8_t *dec_buf = NULL;
    const uint8_t *char_buf = NULL;
    uint32_t char_size = 0u, rahc_sz = 0u, ttlp_sz = 0u;
    const uint8_t *rahc, *ttlp, *px;
    uint32_t tw, linear, data_off, px_avail, cofs, col_avail, n_cols, i, x, y;

    if (ncgr == NULL || ncgr->data == NULL || nclr == NULL || nclr->data == NULL) {
        return 0;
    }
    if (memcmp(ncgr->data, "RGCN", 4) == 0) {
        char_buf = ncgr->data;
        char_size = ncgr->size;
    } else if (ncgr->data[0] == 0x10u) {
        dec_buf = decompress_lz10_buf(ncgr->data, ncgr->size, &char_size);
        if (dec_buf == NULL || char_size < 16u || memcmp(dec_buf, "RGCN", 4) != 0) {
            free(dec_buf);
            return 0;
        }
        char_buf = dec_buf;
    } else {
        return 0;
    }
    rahc = find_nitro_section(char_buf, char_size, "RAHC", &rahc_sz);
    ttlp = find_nitro_section(nclr->data, nclr->size, "TTLP", &ttlp_sz);
    if (rahc == NULL || rahc_sz < 0x20u || ttlp == NULL || ttlp_sz < 0x18u) {
        free(dec_buf);
        return 0;
    }
    tw = rd16_le(rahc + 0x0Au);
    if (tw == 0xFFFFu || tw == 0u) tw = 32u;
    if (rd32_le(rahc + 0x0Cu) != 3u || tw * 8u < 80u) {
        free(dec_buf);
        return 0;
    }
    linear = rd32_le(rahc + 0x14u);
    data_off = 8u + rd32_le(rahc + 0x1Cu);
    cofs = 8u + rd32_le(ttlp + 0x14u);
    if (data_off >= rahc_sz || cofs >= ttlp_sz) {
        free(dec_buf);
        return 0;
    }
    px = rahc + data_off;
    px_avail = rahc_sz - data_off;
    col_avail = (ttlp_sz - cofs) / 2u;
    n_cols = (col_avail < 16u) ? col_avail : 16u;
    memset(out_pal, 0, 16u * sizeof(uint16_t));
    for (i = 0u; i < n_cols; i++) {
        out_pal[i] = rd16_le(ttlp + cofs + i * 2u);
    }
    for (y = 0u; y < 80u; y++) {
        for (x = 0u; x < 80u; x++) {
            uint32_t pid = (linear != 0u)
                               ? (y * (tw * 8u) + x)
                               : (((y >> 3) * tw + (x >> 3)) * 64u + (y & 7u) * 8u + (x & 7u));
            uint32_t byte_idx = pid >> 1;
            out_idx[y * 80u + x] = (byte_idx < px_avail)
                                       ? ((pid & 1u) ? (uint8_t)(px[byte_idx] >> 4)
                                                     : (uint8_t)(px[byte_idx] & 0x0Fu))
                                       : 0u;
        }
    }
    free(dec_buf);
    return 1;
}

static void patch_sprite_bundle_from_front(
    const char *arc, uint32_t ncgr_member,
    const struct PokebwVfsBackup *ncer_bak,
    const struct PokebwVfsBackup *ncgr_bak,
    const uint8_t front_idx[80 * 80])
{
    uint32_t kbec_sz = 0u, rahc_sz = 0u, work_sz = 0u;
    const uint8_t *kbec, *rahc;
    uint8_t *work = NULL;
    int was_lz10 = 0;
    uint32_t ncells, ctype, rec_off, mapping, cell_sz, oam_base, ci;
    uint32_t tx_cnt, linear, data_off, px_avail;
    uint8_t *px_dst;

    if (ncer_bak == NULL || !ncer_bak->valid || ncgr_bak == NULL || !ncgr_bak->valid) {
        return;
    }
    kbec = find_nitro_section(ncer_bak->data, ncer_bak->size, "KBEC", &kbec_sz);
    if (kbec == NULL || kbec_sz < 24u) return;
    ncells = rd16_le(kbec + 8u);
    ctype = rd16_le(kbec + 10u);
    rec_off = 8u + rd32_le(kbec + 12u);
    mapping = rd32_le(kbec + 16u);
    cell_sz = (ctype == 1u) ? 16u : 8u;
    oam_base = rec_off + ncells * cell_sz;
    if (ncells == 0u || ncells > 64u || oam_base > kbec_sz) return;

    if (ncgr_bak->data[0] == 0x10u && memcmp(ncgr_bak->data, "RGCN", 4) != 0) {
        work = decompress_lz10_buf(ncgr_bak->data, ncgr_bak->size, &work_sz);
        was_lz10 = 1;
    } else {
        work_sz = ncgr_bak->size;
        work = (uint8_t *)malloc(work_sz);
        if (work != NULL) memcpy(work, ncgr_bak->data, work_sz);
    }
    if (work == NULL) return;
    rahc = find_nitro_section(work, work_sz, "RAHC", &rahc_sz);
    if (rahc == NULL || rahc_sz < 0x20u || rd32_le(rahc + 0x0Cu) != 3u) {
        free(work);
        return;
    }
    tx_cnt = rd16_le(rahc + 0x0Au);
    linear = rd32_le(rahc + 0x14u);
    data_off = 8u + rd32_le(rahc + 0x1Cu);
    if (data_off >= rahc_sz) {
        free(work);
        return;
    }
    px_dst = work + (uint32_t)(rahc - work) + data_off;
    px_avail = rahc_sz - data_off;

    for (ci = 0u; ci < ncells; ci++) {
        const uint8_t *cell = kbec + rec_off + ci * cell_sz;
        uint32_t noam = rd16_le(cell);
        uint32_t oam_off = oam_base + rd32_le(cell + 4u);
        int min_x = 1000, min_y = 1000, max_x = -1000, max_y = -1000;
        uint32_t oi;
        int cw, ch, sz_sq, dx, dy, y, x;
        uint8_t *canvas;

        if (noam == 0u || oam_off + noam * 6u > kbec_sz) continue;
        for (oi = 0u; oi < noam; oi++) {
            const uint8_t *o = kbec + oam_off + oi * 6u;
            uint16_t a0 = rd16_le(o), a1 = rd16_le(o + 2u);
            int y0 = (int)(int8_t)(a0 & 0xFFu);
            int x0 = (int)(a1 & 0x1FFu);
            int ow = 0, oh = 0;
            if (x0 >= 256) x0 -= 512;
            ds_oam_size((int)((a0 >> 14) & 3u), (int)((a1 >> 14) & 3u), &ow, &oh);
            if (ow <= 0 || oh <= 0) continue;
            if (x0 < min_x) min_x = x0;
            if (y0 < min_y) min_y = y0;
            if (x0 + ow > max_x) max_x = x0 + ow;
            if (y0 + oh > max_y) max_y = y0 + oh;
        }
        if (max_x <= min_x || max_y <= min_y) continue;
        cw = max_x - min_x;
        ch = max_y - min_y;
        if (cw > 256 || ch > 256) continue;
        canvas = (uint8_t *)calloc((size_t)(cw * ch), 1u);
        if (canvas == NULL) continue;
        sz_sq = (cw < ch) ? cw : ch;
        dx = (cw - sz_sq) / 2;
        dy = ch - sz_sq;
        for (y = 0; y < sz_sq; y++) {
            int sy = (y * 80) / sz_sq;
            for (x = 0; x < sz_sq; x++) {
                int sx = (x * 80) / sz_sq;
                canvas[(dy + y) * cw + (dx + x)] = front_idx[sy * 80 + sx];
            }
        }
        for (oi = 0u; oi < noam; oi++) {
            const uint8_t *o = kbec + oam_off + oi * 6u;
            uint16_t a0 = rd16_le(o), a1 = rd16_le(o + 2u), a2 = rd16_le(o + 4u);
            int y0 = (int)(int8_t)(a0 & 0xFFu);
            int affine = (int)((a0 >> 8) & 1u);
            int x0 = (int)(a1 & 0x1FFu);
            int hflip = affine ? 0 : (int)((a1 >> 12) & 1u);
            int vflip = affine ? 0 : (int)((a1 >> 13) & 1u);
            int ow = 0, oh = 0;
            int tile = (int)(a2 & 0x3FFu);
            if (x0 >= 256) x0 -= 512;
            ds_oam_size((int)((a0 >> 14) & 3u), (int)((a1 >> 14) & 3u), &ow, &oh);
            if (ow <= 0 || oh <= 0) continue;
            write_ncgr_4bpp_oam_from_canvas(
                px_dst, px_avail, (int)tx_cnt, (int)linear, mapping,
                canvas, cw, ch, min_x, min_y,
                x0, y0, ow, oh, hflip, vflip, tile);
        }
        free(canvas);
    }

    if (was_lz10) {
        uint32_t lz_sz = 0u;
        uint8_t *lz = wrap_lz10_literal(work, work_sz, &lz_sz);
        if (lz != NULL) {
            (void)bw_vfs_mem_set("", arc, ncgr_member, lz, lz_sz);
            free(lz);
        }
    } else {
        (void)bw_vfs_mem_set("", arc, ncgr_member, work, work_sz);
    }
    free(work);
}

static void apply_fly_name_menu_intro_patches(int pack_mode)
{
    int i;
    if (pack_mode > 0) {
        struct Btx0IndexedView walk_view, fly_view;
        int has_walk = decode_btx0_indexed(pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_WALK), &walk_view);
        int has_fly = decode_btx0_indexed(pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_FLY), &fly_view);
        uint8_t front_idx[80 * 80];
        uint16_t front_pal[16];
        int has_front = decode_front_indexed80(pack_mode, front_idx, front_pal);

        if (!has_fly && has_walk) {
            fly_view = walk_view;
            has_fly = 1;
        }

        /* 1. Name Entry direct a/0/4/9 members 6 (male) & 9 (female) */
        if (has_walk) {
            patch_btx0_walk_inplace("a/0/4/9", 6u, &g_orig_ow_walk[0], &walk_view);
            patch_btx0_walk_inplace("a/0/4/9", 9u, &g_orig_ow_walk[1], &walk_view);
            bw_vfs_flush_path("a/0/4/9");
        }

        /* 2. HM Fly cut-in a/1/1/5 BMD0/TEX0 */
        if (has_fly && g_fly_member_count > 0) {
            for (i = 0; i < g_fly_member_count; i++) {
                patch_fly_bmd0_inplace(&g_fly_members[i], &fly_view, has_walk ? &walk_view : NULL);
            }
            bw_vfs_flush_path("a/1/1/5");
            g_fly_logged = 1;
        }

        /* 3. DS Start Menu & GTS (a/0/3/1: male 0,1,4,5 + GTS 0xC,0xD,4,0xE; female 2,3,6,7 + GTS 0xF,0x10,6,0x11) */
        if (has_walk) {
            patch_sprite_bundle_from_walk("a/0/3/1", 5u,     &g_orig_menu_meta[0], &g_orig_menu_meta[1], &g_orig_title[0], &walk_view);
            patch_sprite_bundle_from_walk("a/0/3/1", 7u,     &g_orig_menu_meta[2], &g_orig_menu_meta[3], &g_orig_menu_f[0], &walk_view);
            patch_sprite_bundle_from_walk("a/0/3/1", 0x0Eu,  &g_orig_menu_meta[4], &g_orig_menu_meta[5], &g_orig_gts[0], &walk_view);
            patch_sprite_bundle_from_walk("a/0/3/1", 0x11u,  &g_orig_menu_meta[6], &g_orig_menu_meta[7], &g_orig_gts[1], &walk_view);
            patch_nclr_row0("a/0/3/1", 4u, &g_orig_title[1],  walk_view.pal);
            patch_nclr_row0("a/0/3/1", 6u, &g_orig_menu_f[1], walk_view.pal);
            bw_vfs_flush_path("a/0/3/1");
        }

        /* 4. New Game Prof. Juniper Intro (a/1/7/0: male 5,6,7; female 9,10,11) */
        if (has_front) {
            patch_sprite_bundle_from_front("a/1/7/0", 6u,  &g_orig_intro_meta[0], &g_orig_intro[0], front_idx);
            patch_nclr_row0("a/1/7/0", 7u,  &g_orig_intro[1], front_pal);
            patch_sprite_bundle_from_front("a/1/7/0", 10u, &g_orig_intro_meta[1], &g_orig_intro[2], front_idx);
            patch_nclr_row0("a/1/7/0", 11u, &g_orig_intro[3], front_pal);
            bw_vfs_flush_path("a/1/7/0");
        }
    } else {
        /* Restore vanilla backups cleanly */
        apply_vfs_member("a/0/4/9", 6u, NULL, &g_orig_ow_walk[0]);
        apply_vfs_member("a/0/4/9", 9u, NULL, &g_orig_ow_walk[1]);
        bw_vfs_flush_path("a/0/4/9");

        for (i = 0; i < g_fly_member_count; i++) {
            apply_vfs_member("a/1/1/5", g_fly_members[i].member, NULL, &g_fly_members[i].backup);
        }
        bw_vfs_flush_path("a/1/1/5");

        apply_vfs_member("a/0/3/1", 5u,    NULL, &g_orig_title[0]);
        apply_vfs_member("a/0/3/1", 4u,    NULL, &g_orig_title[1]);
        apply_vfs_member("a/0/3/1", 7u,    NULL, &g_orig_menu_f[0]);
        apply_vfs_member("a/0/3/1", 6u,    NULL, &g_orig_menu_f[1]);
        apply_vfs_member("a/0/3/1", 0x0Eu, NULL, &g_orig_gts[0]);
        apply_vfs_member("a/0/3/1", 0x11u, NULL, &g_orig_gts[1]);
        bw_vfs_flush_path("a/0/3/1");

        apply_vfs_member("a/1/7/0", 6u,  NULL, &g_orig_intro[0]);
        apply_vfs_member("a/1/7/0", 7u,  NULL, &g_orig_intro[1]);
        apply_vfs_member("a/1/7/0", 10u, NULL, &g_orig_intro[2]);
        apply_vfs_member("a/1/7/0", 11u, NULL, &g_orig_intro[3]);
        bw_vfs_flush_path("a/1/7/0");
    }
}

/* ------------------------------------------------------------------ */
/* Live "Bicycle" / "Bike" / "Cycling" -> "Skateboard" text engine    */
/* ------------------------------------------------------------------ */

struct TextWordRule {
    const char *src;
    size_t      src_len;
    const char *dst;
    size_t      dst_len;
};

static const struct TextWordRule k_word_rules[] = {
    { "BICYCLES", 8u, "SKATEBOARDS", 11u },
    { "Bicycles", 8u, "Skateboards", 11u },
    { "bicycles", 8u, "skateboards", 11u },
    { "BICYCLE",  7u, "SKATEBOARD",  10u },
    { "Bicycle",  7u, "Skateboard",  10u },
    { "bicycle",  7u, "skateboard",  10u },
    { "BIKES",    5u, "SKATEBOARDS", 11u },
    { "Bikes",    5u, "Skateboards", 11u },
    { "bikes",    5u, "skateboards", 11u },
    { "BIKE",     4u, "SKATEBOARD",  10u },
    { "Bike",     4u, "Skateboard",  10u },
    { "bike",     4u, "skateboard",  10u },
    { "CYCLING",  7u, "SKATING",      7u },
    { "Cycling",  7u, "Skating",      7u },
    { "cycling",  7u, "skating",      7u },
    { "CYCLIST",  7u, "SKATER",       6u },
    { "Cyclist",  7u, "Skater",       6u },
    { "cyclist",  7u, "skater",       6u },
};

static int is_ascii_word_char(uint32_t ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
}

static int match_rule_u16(const uint16_t *u, uint32_t pos, uint32_t len, const struct TextWordRule *r)
{
    uint32_t i;

    if (pos + (uint32_t)r->src_len > len) {
        return 0;
    }
    if (pos > 0u && is_ascii_word_char(u[pos - 1u])) {
        return 0;
    }
    if (pos + (uint32_t)r->src_len < len && is_ascii_word_char(u[pos + (uint32_t)r->src_len])) {
        return 0;
    }
    for (i = 0u; i < (uint32_t)r->src_len; i++) {
        if (u[pos + i] != (uint16_t)(unsigned char)r->src[i]) {
            return 0;
        }
    }
    return 1;
}

static uint32_t transform_u16_buf(const uint16_t *in, uint32_t in_len, uint16_t *out, uint32_t out_cap)
{
    uint32_t i = 0u, o = 0u;

    while (i < in_len && in[i] != MSG_EOS_CHAR) {
        if (in[i] == MSG_CONTROL_CHAR) {
            uint32_t tag_words = (i + 2u < in_len) ? (3u + (uint32_t)in[i + 2u]) : 1u;
            uint32_t k;
            if (i + tag_words > in_len) {
                tag_words = in_len - i;
            }
            for (k = 0u; k < tag_words; k++) {
                if (out != NULL && o + 1u < out_cap) {
                    out[o] = in[i + k];
                }
                o++;
            }
            i += tag_words;
            continue;
        }

        size_t r;
        int matched = 0;
        for (r = 0u; r < sizeof(k_word_rules) / sizeof(k_word_rules[0]); r++) {
            if (match_rule_u16(in, i, in_len, &k_word_rules[r])) {
                size_t k;
                for (k = 0u; k < k_word_rules[r].dst_len; k++) {
                    if (out != NULL && o + 1u < out_cap) {
                        out[o] = (uint16_t)(unsigned char)k_word_rules[r].dst[k];
                    }
                    o++;
                }
                i += (uint32_t)k_word_rules[r].src_len;
                matched = 1;
                break;
            }
        }
        if (!matched) {
            if (out != NULL && o + 1u < out_cap) {
                out[o] = in[i];
            }
            o++;
            i++;
        }
    }
    if (out != NULL && out_cap > 0u) {
        uint32_t term = (o < out_cap) ? o : (out_cap - 1u);
        out[term] = MSG_EOS_CHAR;
        return term;
    }
    return o;
}

static int u16_needs_patch(const uint16_t *u, uint32_t max_scan)
{
    uint32_t i = 0u;
    uint32_t len = 0u;

    while (len < max_scan && u[len] != MSG_EOS_CHAR) {
        len++;
    }
    while (i < len) {
        size_t r;
        if (u[i] == MSG_CONTROL_CHAR) {
            uint32_t tag_words = (i + 2u < len) ? (3u + (uint32_t)u[i + 2u]) : 1u;
            i += tag_words;
            continue;
        }
        for (r = 0u; r < sizeof(k_word_rules) / sizeof(k_word_rules[0]); r++) {
            if (match_rule_u16(u, i, len, &k_word_rules[r])) {
                return 1;
            }
        }
        i++;
    }
    return 0;
}

void pokebw_skateboard_patch_units(uint16_t *units, uint32_t maxLen)
{
    uint32_t len = 0u;
    uint16_t stack_buf[512];
    uint16_t *tmp = stack_buf;
    uint32_t out_len;

    if (units == NULL || maxLen <= 1u || !bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE)) {
        return;
    }
    if (!u16_needs_patch(units, maxLen)) {
        return;
    }
    while (len < maxLen && units[len] != MSG_EOS_CHAR) {
        len++;
    }
    if (maxLen > (uint32_t)(sizeof(stack_buf) / sizeof(stack_buf[0]))) {
        tmp = (uint16_t *)malloc((size_t)maxLen * sizeof(uint16_t));
        if (tmp == NULL) {
            return;
        }
    }
    out_len = transform_u16_buf(units, len, tmp, maxLen);
    memcpy(units, tmp, (size_t)(out_len + 1u) * sizeof(uint16_t));
    if (tmp != stack_buf) {
        free(tmp);
    }
}

void pokebw_skateboard_patch_strbuf(void *strbuf)
{
    struct PokebwStrbufView *sb = (struct PokebwStrbufView *)strbuf;
    uint16_t stack_buf[512];
    uint16_t *tmp = stack_buf;
    uint32_t len, out_len;

    if (g_in_alloc_string || sb == NULL || sb->capacity <= 1u ||
        !bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE)) {
        return;
    }
    len = sb->length;
    if (len >= sb->capacity) {
        len = sb->capacity - 1u;
    }
    if (!u16_needs_patch(sb->chars, len)) {
        return;
    }
    if (sb->capacity > (uint32_t)(sizeof(stack_buf) / sizeof(stack_buf[0]))) {
        tmp = (uint16_t *)malloc((size_t)sb->capacity * sizeof(uint16_t));
        if (tmp == NULL) {
            return;
        }
    }
    out_len = transform_u16_buf(sb->chars, len, tmp, sb->capacity);
    memcpy(sb->chars, tmp, (size_t)(out_len + 1u) * sizeof(uint16_t));
    sb->length = (uint16_t)out_len;
    if (tmp != stack_buf) {
        free(tmp);
    }
}

void pokebw_skateboard_patch_utf8(char *buf, size_t cap)
{
    size_t len, i = 0u, o = 0u;
    char stack_buf[1024];
    char *tmp = stack_buf;
    int any = 0;

    if (buf == NULL || cap <= 1u || !bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE)) {
        return;
    }
    len = strlen(buf);
    if (len == 0u) {
        return;
    }
    /* Quick pre-scan */
    for (i = 0u; i < len; i++) {
        if (buf[i] == 'B' || buf[i] == 'b' || buf[i] == 'C' || buf[i] == 'c') {
            any = 1;
            break;
        }
    }
    if (!any) {
        return;
    }
    if (cap > sizeof(stack_buf)) {
        tmp = (char *)malloc(cap);
        if (tmp == NULL) {
            return;
        }
    }

    i = 0u;
    while (i < len && o + 1u < cap) {
        size_t r;
        int matched = 0;
        for (r = 0u; r < sizeof(k_word_rules) / sizeof(k_word_rules[0]); r++) {
            const struct TextWordRule *rule = &k_word_rules[r];
            if (i + rule->src_len <= len &&
                (i == 0u || !is_ascii_word_char((unsigned char)buf[i - 1u])) &&
                (i + rule->src_len == len || !is_ascii_word_char((unsigned char)buf[i + rule->src_len])) &&
                memcmp(buf + i, rule->src, rule->src_len) == 0) {
                size_t k;
                for (k = 0u; k < rule->dst_len && o + 1u < cap; k++) {
                    tmp[o++] = rule->dst[k];
                }
                i += rule->src_len;
                matched = 1;
                break;
            }
        }
        if (!matched) {
            tmp[o++] = buf[i++];
        }
    }
    tmp[o] = '\0';
    memcpy(buf, tmp, o + 1u);
    if (tmp != stack_buf) {
        free(tmp);
    }
}

void *__wrap_MSGDATA_AllocString(void *bank, uint32_t index)
{
    void *orig;
    struct PokebwStrbufView *sb;
    uint32_t len, need;
    uint16_t *patched;
    void *bigger;
    uint32_t heap_id = 4u;

    g_in_alloc_string = 1;
    orig = __real_MSGDATA_AllocString(bank, index);
    g_in_alloc_string = 0;

    if (orig == NULL || !bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE) ||
        STRBUF_Create == NULL || STRBUF_Delete == NULL || STRBUF_SetChars == NULL) {
        return orig;
    }
    sb = (struct PokebwStrbufView *)orig;
    len = sb->length;
    if (len >= sb->capacity) {
        len = sb->capacity - 1u;
    }
    if (!u16_needs_patch(sb->chars, len)) {
        return orig;
    }
    need = transform_u16_buf(sb->chars, len, NULL, 0u);
    if (sizeof(void *) == 4u && bank != NULL) {
        const struct PokebwMsgBankView *bv = (const struct PokebwMsgBankView *)bank;
        if (bv->heapId < 0x200u) {
            heap_id = bv->heapId;
        }
    }
    bigger = STRBUF_Create(need + 16u, heap_id);
    if (bigger == NULL) {
        pokebw_skateboard_patch_strbuf(orig);
        return orig;
    }
    patched = (uint16_t *)malloc((size_t)(need + 2u) * sizeof(uint16_t));
    if (patched == NULL) {
        STRBUF_Delete(bigger);
        pokebw_skateboard_patch_strbuf(orig);
        return orig;
    }
    (void)transform_u16_buf(sb->chars, len, patched, need + 2u);
    STRBUF_SetChars(bigger, patched, need + 1u);
    free(patched);
    STRBUF_Delete(orig);
    return bigger;
}

void __wrap_MSGDATA_ReadUnits(void *bank, uint32_t msgIndex, uint16_t *str, uint32_t maxLen)
{
    __real_MSGDATA_ReadUnits(bank, msgIndex, str, maxLen);
    pokebw_skateboard_patch_units(str, maxLen);
}
