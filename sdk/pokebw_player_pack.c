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

static struct PokebwVfsBackup g_orig_table;
static struct PokebwVfsBackup g_orig_back[3];   /* a/0/7/3 block 0: 0, 1, 7 */
static struct PokebwVfsBackup g_orig_back_f[3]; /* a/0/7/3 block 1: 8, 9, 15 */
static struct PokebwVfsBackup g_orig_front[3];  /* a/0/7/2 block 0: 0, 1, 7 */
static struct PokebwVfsBackup g_orig_front_f[3];/* a/0/7/2 block 1: 8, 9, 15 */
static struct PokebwVfsBackup g_orig_title[2];  /* a/0/3/1: 5, 4 */
static struct PokebwVfsBackup g_orig_icon[2];   /* a/0/2/5: lo, hi */
static struct PokebwVfsBackup g_orig_vs[4];     /* a/1/8/0: 0, 1 (NCGR) + 22, 23 (NCLR) */

static int      g_applied_pack_mode = -1;
static int      g_applied_skate_mode = -1;
static char     g_applied_user_path[1024] = "";
static int      g_need_mmdl_refresh = 0;
static int      g_need_res_arc_reopen = 0;
static uint32_t g_pack_version = 1u;

static int  g_in_alloc_string = 0;

/* Weak engine/game references */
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
    if (pack_mode >= 3 && g_user.slots[slot].data != NULL && g_user.slots[slot].size > 0u) {
        return &g_user.slots[slot];
    }
    if (pack_mode == 2 && g_bundled_v2.slots[slot].data != NULL && g_bundled_v2.slots[slot].size > 0u) {
        return &g_bundled_v2.slots[slot];
    }
    if (pack_mode >= 1 && g_bundled.slots[slot].data != NULL && g_bundled.slots[slot].size > 0u) {
        return &g_bundled.slots[slot];
    }
    return NULL;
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
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_SURF);
        break;
    case 0x88u: /* Hero action 4 */
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION4);
        break;
    case 0x8Au: /* Hero fishing (action 5) */
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION5);
        break;
    case 0x8Cu:
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION6);
        break;
    case 0x9Eu:
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION7);
        break;
    case 0xA0u:
        if (pack_mode > 0) s = pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_ACTION8);
        break;
    case 0x9Cu:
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

static void apply_non_ow_vfs(int pack_mode, int skate_mode)
{
    static const uint16_t k_player_codes[11] = {
        1u, 2u, 3u, 4u, 5u, 0x88u, 0x8Au, 0x8Cu, 0x9Eu, 0xA0u, 0x9Cu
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

    /* Title / X-Menu small sprite (a/0/3/1: members 5 NCGR, 4 NCLR) */
    apply_vfs_member("a/0/3/1", 5u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_TITLE_NCGR), &g_orig_title[0]);
    apply_vfs_member("a/0/3/1", 4u, pick_slot(pack_mode, POKEBW_PP_SLOT_HERO_TITLE_NCLR), &g_orig_title[1]);
    bw_vfs_flush_path("a/0/3/1");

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

    /* Back up vanilla assets so toggling back to Vanilla/Bicycle is lossless */
    backup_arc_member("a/0/4/8", 0u, &g_orig_table);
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
    backup_arc_member("a/1/8/0", 0u,  &g_orig_vs[0]);
    backup_arc_member("a/1/8/0", 1u,  &g_orig_vs[1]);
    backup_arc_member("a/1/8/0", 22u, &g_orig_vs[2]);
    backup_arc_member("a/1/8/0", 23u, &g_orig_vs[3]);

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
    case 0x88u:
    case 0x8Au:
    case 0x8Cu:
    case 0x9Cu:
    case 0x9Eu:
    case 0xA0u:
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
    char user_path[1024];

    if (!g_registered) {
        return;
    }
    pack_mode = bw_pokebw_setting(POKEBW_SET_PLAYER_SPRITE_PACK);
    skate_mode = bw_pokebw_setting(POKEBW_SET_SKATEBOARD_MODE);
    user_path[0] = '\0';
#if defined(__wasm__)
    (void)bw_host_player_pack_path(user_path, (unsigned)sizeof(user_path));
#endif

    if (pack_mode != g_applied_pack_mode ||
        skate_mode != g_applied_skate_mode ||
        (pack_mode >= 3 && strcmp(user_path, g_applied_user_path) != 0)) {
        if (pack_mode >= 3 && user_path[0] != '\0' &&
            strcmp(user_path, g_user_path) != 0) {
            snprintf(g_user_path, sizeof(g_user_path), "%s", user_path);
            if (load_pack_from_dir_or_file(user_path, &g_user) == 0) {
                push_ow_set_to_vfs(&g_user, g_user_ow_base);
                g_need_res_arc_reopen = 1;
            }
        }
        g_applied_pack_mode = pack_mode;
        g_applied_skate_mode = skate_mode;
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
                    const uint16_t k_evict_codes[12] = {
                        cur, 1u, 2u, 3u, 4u, 5u, 0x88u, 0x8Au, 0x8Cu, 0x9Cu, 0x9Eu, 0xA0u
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
