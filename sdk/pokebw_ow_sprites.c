/*
 * sdk/pokebw_ow_sprites.c -- Phase 3.1: 649-Species Overworld Sprite Archive.
 *
 * Reads optional custom sprite packs (`pokebw_ow_sprites.bwsp`, produced by
 * tools/pack_ow_sprites.py) from BW_OW_SPRITE_PACK, <save_dir>, <app_home>,
 * or the extract parent folder, and injects BTX0 billboards for all 649
 * species (normal + shiny + alternate forms from a/0/1/6) into a/0/4/9 via
 * bw_vfs_mem_set("", "a/0/4/9", ...).
 *
 * Any species/form/shiny entry not supplied by a custom .bwsp pack is
 * synthesized automatically at boot from the player's own cartridge icons
 * (a/0/0/7) into a valid 32x256 8-frame animId=14 BTX0 billboard so all 649
 * species render out-of-the-box without external files.
 *
 * Linked into eidos_boot only (CMakeLists.txt).
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pokebw_ow_sprites.h"
#include "pokebw_settings_ids.h"
#include "port.h"
#include "save.h"
#include "vfs.h"

#if defined(__wasm__)
#include "wasm_host.h"
#endif

#define BWSP_MAGIC_0 'B'
#define BWSP_MAGIC_1 'W'
#define BWSP_MAGIC_2 'S'
#define BWSP_MAGIC_3 'P'
#define BWSP_VERSION 1u
#define BWSP_HEADER_SIZE 16u
#define BWSP_ENTRY_SIZE  20u

#define OW_MAX_SLOTS       2048u
#define PARAM_RECORD_SIZE  0x1Cu
#define WALK_TEMPLATE_CODE 1u
#define ANIM_ID_8FRAME     14u

#if defined(__GNUC__) || defined(__clang__)
#define POKEBW_OW_WEAK __attribute__((weak))
#else
#define POKEBW_OW_WEAK
#endif

#define ICON_PAL_ADDR      0x0209E474u
#define ICON_PAL_BYTES     0x300u
#define ICON_MEMBERS       1431u

#define BTX_W              32u
#define BTX_H              256u
#define BTX_TEXEL_BYTES    ((BTX_W * BTX_H) / 2u) /* 4096 */
#define BTX_PAL_BYTES      32u
#define BTX_TEX_DICT_SIZE  44u
#define BTX_PAL_DICT_SIZE  40u
#define BTX_TEX0_HDR_SIZE  0x3Cu
#define BTX_OFS_TEX        (BTX_TEX0_HDR_SIZE + BTX_TEX_DICT_SIZE + BTX_PAL_DICT_SIZE) /* 0x90 */
#define BTX_OFS_PAL        (BTX_OFS_TEX + BTX_TEXEL_BYTES)
#define BTX_TEX0_SIZE      (BTX_OFS_PAL + BTX_PAL_BYTES)
#define BTX_TOTAL_SIZE     (0x14u + BTX_TEX0_SIZE) /* 4292 */

/* ABI-matched view of aletheia/src/game/ov010/fldmmdl_types.h MmdlObjCodeParam. */
struct PokebwMmdlObjCodeParam {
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

typedef char pokebw_mmdl_param_size_check[
    sizeof(struct PokebwMmdlObjCodeParam) == PARAM_RECORD_SIZE ? 1 : -1];

struct PokebwMmdlSysArcView {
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

/* ABI-matched partial views of ov021/fldmmdl_blact_types.h. */
struct PokebwOwBlactAddRes {
    uint8_t  isReady;   /* 0x00 */
    uint8_t  pad_01[3]; /* 0x01 */
    uint32_t flags;     /* 0x04 */
    uint16_t code;      /* 0x08 */
    uint8_t  mdlSize;   /* 0x0A */
    uint8_t  texSize;   /* 0x0B */
    uint8_t  pad_0C[4]; /* 0x0C */
    void    *resHandle; /* 0x10 */
};

struct PokebwOwBlactReserve {
    uint32_t                   isActive;      /* 0x00 */
    uint16_t                   resReserveMax; /* 0x04 */
    uint16_t                   addResMax;     /* 0x06 */
    uint16_t                   actReserveMax; /* 0x08 */
    uint8_t                    pad_0A[2];     /* 0x0A */
    void                      *resReserve;    /* 0x0C */
    struct PokebwOwBlactAddRes *addRes;       /* 0x10 */
    void                      *actReserve;    /* 0x14 */
};

struct PokebwOwBlactSys {
    uint8_t                     entryHookFlag;   /* 0x00 */
    uint8_t                     pad_01;          /* 0x01 */
    uint16_t                    resMax;          /* 0x02 */
    void                       *bbdActSys;       /* 0x04 */
    uint16_t                    slotBase;        /* 0x08 */
    uint8_t                     pad_0A[6];       /* 0x0A */
    void                       *mmdlSys;         /* 0x10 */
    int                         resTableCount;   /* 0x14 */
    void                       *resTableEntries; /* 0x18 */
    struct PokebwOwBlactReserve *reserve;        /* 0x1C */
    void                       *codeChanges;     /* 0x20 */
};

#if defined(__wasm32__) || defined(__ILP32__)
typedef char pokebw_ow_mmdlsys_res_off_check[
    offsetof(struct PokebwMmdlSysArcView, resArcHandle) == 0x10u ? 1 : -1];
typedef char pokebw_ow_mmdlsys_obj_off_check[
    offsetof(struct PokebwMmdlSysArcView, objCodeArcHandle) == 0x14u ? 1 : -1];
typedef char pokebw_ow_blact_addres_size_check[
    sizeof(struct PokebwOwBlactAddRes) == 0x14u ? 1 : -1];
typedef char pokebw_ow_blact_addres_off_check[
    offsetof(struct PokebwOwBlactAddRes, resHandle) == 0x10u ? 1 : -1];
typedef char pokebw_ow_blact_reserve_size_check[
    sizeof(struct PokebwOwBlactReserve) == 0x18u ? 1 : -1];
typedef char pokebw_ow_blact_reserve_off_check[
    offsetof(struct PokebwOwBlactReserve, addRes) == 0x10u ? 1 : -1];
typedef char pokebw_ow_blact_sys_off_check[
    offsetof(struct PokebwOwBlactSys, reserve) == 0x1Cu ? 1 : -1];
#endif

struct PokebwOwEntry {
    uint16_t species;
    uint8_t  form;
    uint8_t  shiny;
    uint8_t  custom;
    uint8_t  active;
    uint16_t obj_code;
    struct PokebwMmdlObjCodeParam param;
};

static struct PokebwOwEntry g_entries[OW_MAX_SLOTS];
static struct PokebwOwEntry g_water_entries[POKEBW_OW_WATER_SLOTS];
static uint32_t g_entry_count = 0u;
static uint32_t g_custom_count = 0u;
static uint32_t g_form_count = 0u;
static int g_registered = 0;

static uint32_t g_ow_member_base = 0u;
static struct PokebwMmdlObjCodeParam g_tmpl;
static uint8_t  g_tmpl_tex_by_size[3] = { 21u, 12u, 30u };
static int      g_applied_pack_mode = -1;
static int      g_applied_pack_gen = -1;
static char     g_applied_user_path[1024] = "";

/* Fast lookup for normal/shiny base forms (1..649). */
static uint16_t g_base_objcode[POKEBW_OW_SPECIES_MAX + 1u][2];

extern void *G3D_SYSTEM_GetResourceFile(void *res) POKEBW_OW_WEAK;
extern void  pokebw_player_pack_patch_objcode_param(uint32_t objCode, void *out) POKEBW_OW_WEAK;
extern void *ARC_TOOL_CreateHandle(uint32_t archiveID, uint32_t heapID) POKEBW_OW_WEAK;
extern void  ARC_TOOL_DeleteHandle(void *handle) POKEBW_OW_WEAK;
extern void *ov010_FLDMMDL_SysGetBlActCont(void *sys) POKEBW_OW_WEAK;
extern int   ov021_FLDMMDL_BLACT_FindRes(void *cont, uint32_t code, uint16_t *slotIndex, uint16_t *flags) POKEBW_OW_WEAK;
extern int   ov021_FLDMMDL_BLACT_CancelReservedRes(void *cont, uint32_t code) POKEBW_OW_WEAK;
extern void  ov021_FLDMMDL_BLACT_DeleteRes(void *cont, uint16_t code) POKEBW_OW_WEAK;
extern void  pokebw_gear_mark_dirty(void) POKEBW_OW_WEAK;
extern void  __real_ov010_FLDMMDL_LoadObjCodeParam(const void *sys, uint32_t objCode, void *out);
extern void  __real_ov021_FLDMMDL_BLACT_RegisterLoadedRes(void *mmdlSys);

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

static void wr32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint8_t *read_arc_member(BwArcFile *arc, uint32_t member, uint32_t *out_size)
{
    long n;
    uint8_t *buf;

    if (arc == NULL || member >= arc->count) {
        return NULL;
    }
    n = bw_arc_member_size(arc, member);
    if (n <= 0) {
        return NULL;
    }
    buf = (uint8_t *)malloc((size_t)n);
    if (buf == NULL) {
        return NULL;
    }
    if (bw_arc_read_member(arc, member, buf, (uint32_t)n) != n) {
        free(buf);
        return NULL;
    }
    if (out_size != NULL) {
        *out_size = (uint32_t)n;
    }
    return buf;
}

static uint8_t *read_file_bytes(const char *path, uint32_t *out_size)
{
    FILE *f;
    long n;
    uint8_t *buf;

    if (path == NULL || path[0] == '\0') {
        return NULL;
    }
    f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 ||
        n > (64L * 1024L * 1024L) || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (uint8_t *)malloc((size_t)n);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    if (out_size != NULL) {
        *out_size = (uint32_t)n;
    }
    return buf;
}

static uint8_t *load_named_bwsp(
    const char *env_name,
    const char *filename,
    const char *direct_path,
    uint32_t *out_size)
{
    const char *env = (env_name != NULL) ? getenv(env_name) : NULL;
    const char *save_dir = bw_save_dir();
    const char *data_root = bw_data_root();
    char path[1152];
    uint8_t *buf;

    if (direct_path != NULL && direct_path[0] != '\0') {
        if ((buf = read_file_bytes(direct_path, out_size)) != NULL) {
            fprintf(stderr, "eidos: ow_sprites: loaded %s (%u bytes)\n",
                    direct_path, out_size != NULL ? (unsigned)*out_size : 0u);
            return buf;
        }
    }
    if (env != NULL && env[0] != '\0') {
        if ((buf = read_file_bytes(env, out_size)) != NULL) {
            fprintf(stderr, "eidos: ow_sprites: loaded %s (%u bytes)\n",
                    env, out_size != NULL ? (unsigned)*out_size : 0u);
            return buf;
        }
    }
    if (save_dir != NULL && save_dir[0] != '\0' && filename != NULL) {
        snprintf(path, sizeof(path), "%s/%s", save_dir, filename);
        if ((buf = read_file_bytes(path, out_size)) != NULL) {
            fprintf(stderr, "eidos: ow_sprites: loaded %s (%u bytes)\n",
                    path, out_size != NULL ? (unsigned)*out_size : 0u);
            return buf;
        }
    }
#if defined(__wasm__)
    if (filename != NULL) {
        char app_home[1024];
        if (bw_host_os_path(BW_HOST_PATH_APP_HOME, app_home, (unsigned)sizeof(app_home)) == 0 &&
            app_home[0] != '\0') {
            snprintf(path, sizeof(path), "%s/%s", app_home, filename);
            if ((buf = read_file_bytes(path, out_size)) != NULL) {
                fprintf(stderr, "eidos: ow_sprites: loaded %s (%u bytes)\n",
                        path, out_size != NULL ? (unsigned)*out_size : 0u);
                return buf;
            }
        }
    }
#endif
    if (data_root != NULL && data_root[0] != '\0' && filename != NULL) {
        snprintf(path, sizeof(path), "%s/../%s", data_root, filename);
        if ((buf = read_file_bytes(path, out_size)) != NULL) {
            fprintf(stderr, "eidos: ow_sprites: loaded %s (%u bytes)\n",
                    path, out_size != NULL ? (unsigned)*out_size : 0u);
            return buf;
        }
        snprintf(path, sizeof(path), "%s/../../%s", data_root, filename);
        if ((buf = read_file_bytes(path, out_size)) != NULL) {
            fprintf(stderr, "eidos: ow_sprites: loaded %s (%u bytes)\n",
                    path, out_size != NULL ? (unsigned)*out_size : 0u);
            return buf;
        }
    }
    return NULL;
}

static int find_entry_slot(uint16_t species, uint8_t form, int shiny)
{
    uint32_t i;

    if (species == 0u || species > POKEBW_OW_SPECIES_MAX) {
        return -1;
    }
    if (form == 0u && g_base_objcode[species][shiny ? 1 : 0] != 0u) {
        return (int)(g_base_objcode[species][shiny ? 1 : 0] - POKEBW_OW_OBJCODE_BASE);
    }
    for (i = 0u; i < g_entry_count; i++) {
        if (g_entries[i].active &&
            g_entries[i].species == species &&
            g_entries[i].form == form &&
            g_entries[i].shiny == (uint8_t)(shiny ? 1 : 0)) {
            return (int)i;
        }
    }
    return -1;
}

static void build_synthesized_btx0(
    const uint8_t *icon_chr,
    const uint8_t *pal_nclr,
    uint32_t pal_size,
    uint32_t pal_bank,
    int shiny,
    uint8_t out[BTX_TOTAL_SIZE])
{
    static const uint8_t frame_flip[8] = { 1, 1, 0, 0, 0, 0, 1, 1 };
    static const uint8_t frame_step[8] = { 0, 1, 0, 1, 0, 1, 0, 1 };
    uint8_t frame_px[2][32][32];
    uint8_t *tex0 = out + 0x14u;
    uint8_t *td = tex0 + BTX_TEX0_HDR_SIZE;
    uint8_t *pd = td + BTX_TEX_DICT_SIZE;
    uint8_t *texels = tex0 + BTX_OFS_TEX;
    uint8_t *pal_out = tex0 + BTX_OFS_PAL;
    uint32_t f, ty, tx, py, px, i;

    memset(out, 0, BTX_TOTAL_SIZE);

    /* BTX0 header */
    out[0] = 'B'; out[1] = 'T'; out[2] = 'X'; out[3] = '0';
    wr16_le(out + 0x04u, 0xFEFFu);
    wr16_le(out + 0x06u, 0x0001u);
    wr32_le(out + 0x08u, BTX_TOTAL_SIZE);
    wr16_le(out + 0x0Cu, 0x0010u);
    wr16_le(out + 0x0Eu, 0x0001u);
    wr32_le(out + 0x10u, 0x0014u);

    /* TEX0 header */
    tex0[0] = 'T'; tex0[1] = 'E'; tex0[2] = 'X'; tex0[3] = '0';
    wr32_le(tex0 + 0x04u, BTX_TEX0_SIZE);
    wr16_le(tex0 + 0x0Cu, (uint16_t)(BTX_TEXEL_BYTES >> 3));
    wr16_le(tex0 + 0x0Eu, BTX_TEX0_HDR_SIZE);
    wr32_le(tex0 + 0x14u, BTX_OFS_TEX);
    wr16_le(tex0 + 0x1Eu, BTX_TEX0_HDR_SIZE);
    wr32_le(tex0 + 0x24u, BTX_OFS_PAL);
    wr32_le(tex0 + 0x28u, BTX_OFS_PAL);
    wr16_le(tex0 + 0x30u, 4u);
    wr16_le(tex0 + 0x34u, BTX_TEX0_HDR_SIZE + BTX_TEX_DICT_SIZE);
    wr32_le(tex0 + 0x38u, BTX_OFS_PAL);

    /* Texture ResDict (count=1, 44 bytes): 32x256 PAL16 color0=1 */
    td[0] = 0u; td[1] = 1u;
    wr16_le(td + 2u, BTX_TEX_DICT_SIZE);
    wr16_le(td + 4u, 8u);
    wr16_le(td + 6u, 16u);
    td[8] = 0x7Fu; td[9] = 1u;
    td[12] = 0x00u; td[13] = 1u;
    wr16_le(td + 16u, 8u);
    wr16_le(td + 18u, 28u);
    wr16_le(td + 20u, 0u);
    /* s=2 (32px), t=5 (256px), fmt=3 (PAL16), c0=1 -> 0x2EA0 */
    wr16_le(td + 22u, (2u << 4) | (5u << 7) | (3u << 10) | (1u << 13));
    wr32_le(td + 24u, (BTX_W & 0x7FFu) | ((BTX_H & 0x7FFu) << 11) | (1u << 31));
    memcpy(td + 28u, "pk_ow", 5);

    /* Palette ResDict (count=1, 40 bytes) */
    pd[0] = 0u; pd[1] = 1u;
    wr16_le(pd + 2u, BTX_PAL_DICT_SIZE);
    wr16_le(pd + 4u, 8u);
    wr16_le(pd + 6u, 16u);
    pd[8] = 0x7Fu; pd[9] = 1u;
    pd[12] = 0x00u; pd[13] = 1u;
    wr16_le(pd + 16u, 4u);
    wr16_le(pd + 18u, 24u);
    wr16_le(pd + 20u, 0u);
    wr16_le(pd + 22u, 0u);
    memcpy(pd + 24u, "pk_ow_pl", 8);

    /* Decode both 32x32 OBJ-tiled icon frames from a/0/0/7 member */
    for (f = 0u; f < 2u; f++) {
        const uint8_t *src = icon_chr + 0x30u + f * 512u;
        for (ty = 0u; ty < 4u; ty++) {
            for (tx = 0u; tx < 4u; tx++) {
                const uint8_t *tile = src + (ty * 4u + tx) * 32u;
                for (py = 0u; py < 8u; py++) {
                    for (px = 0u; px < 4u; px++) {
                        uint8_t b = tile[py * 4u + px];
                        frame_px[f][ty * 8u + py][tx * 8u + px * 2u]      = (uint8_t)(b & 0x0Fu);
                        frame_px[f][ty * 8u + py][tx * 8u + px * 2u + 1u] = (uint8_t)((b >> 4) & 0x0Fu);
                    }
                }
            }
        }
    }

    /* Pack 8 linear 32x32 frames into 32x256 4bpp texels */
    for (f = 0u; f < 8u; f++) {
        uint32_t src_idx = frame_step[f];
        int flip = frame_flip[f];
        uint32_t y_shift = frame_step[f] ? 1u : 0u;

        for (py = 0u; py < 32u; py++) {
            uint32_t sy = (py + y_shift < 32u) ? (py + y_shift) : 31u;
            uint8_t *dst_row = texels + (f * 32u + py) * (BTX_W / 2u);

            for (px = 0u; px < BTX_W; px += 2u) {
                uint32_t sx0 = flip ? (BTX_W - 1u - px) : px;
                uint32_t sx1 = flip ? (BTX_W - 2u - px) : (px + 1u);
                uint8_t p0 = frame_px[src_idx][sy][sx0];
                uint8_t p1 = frame_px[src_idx][sy][sx1];
                dst_row[px / 2u] = (uint8_t)((p0 & 0x0Fu) | ((p1 & 0x0Fu) << 4));
            }
        }
    }

    /* Write 16-color BGR555 palette (index 0 always 0; shiny rotates RGB channels) */
    wr16_le(pal_out, 0u);
    for (i = 1u; i < 16u; i++) {
        uint32_t off = 0x28u + pal_bank * 32u + i * 2u;
        uint16_t c = (off + 2u <= pal_size) ? rd16_le(pal_nclr + off) : (uint16_t)0x7FFFu;
        if (shiny) {
            uint16_t r = c & 31u;
            uint16_t g = (c >> 5) & 31u;
            uint16_t b = (c >> 10) & 31u;
            c = (uint16_t)(g | (b << 5) | (r << 10));
        }
        wr16_le(pal_out + i * 2u, c & 0x7FFFu);
    }
}

static uint8_t default_tex_size_for_mdl(uint8_t mdl_size)
{
    if (mdl_size == 1u) {
        return 12u; /* 16x128: s=1 (16), t=4 (128) -> s*8+t = 12 */
    }
    if (mdl_size == 2u) {
        return 30u; /* 64x512: s=3 (64), t=6 (512) -> s*8+t = 30 */
    }
    return 21u; /* 32x256: s=2 (32), t=5 (256) -> s*8+t = 21 */
}

static uint32_t cell_px_for_mdl(uint8_t mdl_size)
{
    if (mdl_size == 1u) {
        return 16u;
    }
    if (mdl_size == 2u) {
        return 64u;
    }
    return 32u;
}

static uint8_t derive_btx0_tex_size(
    const uint8_t *btx,
    uint32_t btx_size,
    uint8_t mdl_size,
    uint8_t fallback_tex_size)
{
    uint32_t cell_px = cell_px_for_mdl(mdl_size);
    uint8_t safe_def = default_tex_size_for_mdl(mdl_size);
    uint8_t safe_fb = safe_def;

    if (fallback_tex_size < 64u) {
        uint32_t fb_s = (uint32_t)fallback_tex_size >> 3;
        uint32_t fb_t = (uint32_t)fallback_tex_size & 7u;
        if ((8u << fb_s) >= cell_px && (8u << fb_t) >= cell_px) {
            safe_fb = fallback_tex_size;
        }
    }

    if (btx != NULL && btx_size >= 0x54u &&
        btx[0] == 'B' && btx[1] == 'T' && btx[2] == 'X' && btx[3] == '0') {
        uint32_t sec_off = rd32_le(btx + 0x10u);
        if (sec_off >= 0x10u && sec_off + 0x3Cu <= btx_size) {
            const uint8_t *tex0 = btx + sec_off;
            uint32_t tex0_avail = btx_size - sec_off;
            if (tex0[0] == 'T' && tex0[1] == 'E' && tex0[2] == 'X' && tex0[3] == '0') {
                uint32_t td_off = rd16_le(tex0 + 0x0Eu);
                if (td_off >= 0x3Cu && td_off + 24u <= tex0_avail) {
                    const uint8_t *td = tex0 + td_off;
                    uint32_t td_avail = tex0_avail - td_off;
                    uint32_t ofs_entries = rd16_le(td + 6u);
                    if (ofs_entries >= 8u && ofs_entries + 8u <= td_avail) {
                        uint16_t params = rd16_le(td + ofs_entries + 6u);
                        uint32_t s_code = (params >> 4) & 7u;
                        uint32_t t_code = (params >> 7) & 7u;
                        if ((8u << s_code) >= cell_px && (8u << t_code) >= cell_px) {
                            return (uint8_t)(s_code * 8u + t_code);
                        }
                    }
                }
            }
        }
    }

    return safe_fb;
}

static void register_entry(
    const struct PokebwMmdlObjCodeParam *tmpl,
    uint32_t member_id,
    uint16_t species,
    uint8_t form,
    int shiny,
    int is_custom,
    uint8_t mdl_size,
    uint8_t tex_size,
    uint8_t anim_id,
    int8_t off_x,
    int8_t off_y,
    int8_t off_z,
    uint8_t shadow_size)
{
    uint32_t slot;
    struct PokebwOwEntry *e;

    if (g_entry_count >= OW_MAX_SLOTS) {
        return;
    }
    if (mdl_size > 2u) {
        mdl_size = 0u;
    }
    slot = g_entry_count++;
    e = &g_entries[slot];
    memset(e, 0, sizeof(*e));
    e->species = species;
    e->form = form;
    e->shiny = shiny ? 1u : 0u;
    e->custom = is_custom ? 1u : 0u;
    e->active = 1u;
    e->obj_code = (uint16_t)(POKEBW_OW_OBJCODE_BASE + slot);

    e->param = *tmpl;
    e->param.code = e->obj_code;
    e->param.drawType = 1u; /* billboard */
    e->param.shadowSize = shadow_size;
    e->param.mdlSize = mdl_size;
    e->param.texSize = tex_size;
    e->param.animId = anim_id;
    e->param.sizeWidth = 1u;
    e->param.sizeDepth = 1u;
    e->param.offsetX = off_x;
    e->param.offsetY = off_y;
    e->param.offsetZ = off_z;
    memset(e->param.resource, 0, sizeof(e->param.resource));
    wr32_le(e->param.resource, member_id);

    if (form == 0u && species <= POKEBW_OW_SPECIES_MAX) {
        g_base_objcode[species][e->shiny] = e->obj_code;
    }
    if (form != 0u) {
        g_form_count++;
    }
    if (is_custom) {
        g_custom_count++;
    }
}

static int query_active_ow_pack(char *out_path, unsigned cap)
{
    int mode = bw_pokebw_setting(POKEBW_SET_OW_SPRITE_PACK);
    if (out_path != NULL && cap > 0u) {
        out_path[0] = '\0';
#if defined(__wasm__)
        (void)bw_host_ow_pack_path(out_path, cap);
#endif
    }
    return mode;
}

static void ingest_bwsp_buffer(
    const uint8_t *bwsp,
    uint32_t bwsp_size,
    uint32_t *next_member,
    int is_custom)
{
    uint32_t count, i;

    if (bwsp == NULL || bwsp_size < BWSP_HEADER_SIZE ||
        bwsp[0] != BWSP_MAGIC_0 || bwsp[1] != BWSP_MAGIC_1 ||
        bwsp[2] != BWSP_MAGIC_2 || bwsp[3] != BWSP_MAGIC_3 ||
        rd16_le(bwsp + 4u) != BWSP_VERSION) {
        return;
    }
    count = rd32_le(bwsp + 8u);
    if (BWSP_HEADER_SIZE + (uint64_t)count * BWSP_ENTRY_SIZE > bwsp_size) {
        return;
    }
    for (i = 0u; i < count && g_entry_count < OW_MAX_SLOTS; i++) {
        const uint8_t *ent = bwsp + BWSP_HEADER_SIZE + i * BWSP_ENTRY_SIZE;
        uint16_t species = rd16_le(ent + 0u);
        uint8_t form = ent[2];
        uint8_t shiny = ent[3] ? 1u : 0u;
        uint8_t mdl_size = (ent[4] <= 2u) ? ent[4] : 0u;
        uint8_t anim_id = ent[5];
        int8_t off_x = (int8_t)ent[6];
        int8_t off_y = (int8_t)ent[7];
        int8_t off_z = (int8_t)ent[8];
        uint8_t shadow = ent[9];
        uint32_t doff = rd32_le(ent + 12u);
        uint32_t dsize = rd32_le(ent + 16u);
        uint8_t tex_size;

        if (species == 0u || species > POKEBW_OW_SPECIES_MAX ||
            dsize == 0u || (uint64_t)doff + dsize > bwsp_size ||
            *next_member >= BW_NARC_MAX_MEMBERS || *next_member >= 65535u) {
            continue;
        }
        if (find_entry_slot(species, form, shiny) >= 0) {
            continue;
        }
        tex_size = derive_btx0_tex_size(
            bwsp + doff, dsize, mdl_size, g_tmpl_tex_by_size[mdl_size]);
        if (bw_vfs_mem_set("", "a/0/4/9", *next_member, bwsp + doff, dsize) == 0) {
            register_entry(&g_tmpl, *next_member, species, form, shiny, is_custom,
                           mdl_size, tex_size, anim_id, off_x, off_y, off_z, shadow);
            (*next_member)++;
        }
    }
}

static void load_active_pack_into_vfs(int pack_mode, const char *user_path)
{
    BwArcFile arc_ico, arc_per;
    uint8_t *pal_nclr = NULL;
    uint32_t pal_size = 0u;
    uint32_t next_member = g_ow_member_base;
    const uint8_t *ptab;
    int have_ico = 0, have_per = 0;
    uint32_t sp;

    memset(g_entries, 0, sizeof(g_entries));
    memset(g_water_entries, 0, sizeof(g_water_entries));
    memset(g_base_objcode, 0, sizeof(g_base_objcode));
    g_entry_count = 0u;
    g_custom_count = 0u;
    g_form_count = 0u;

    /* 1. Register selected BWSP pack (mode 3 skips external packs -> 100% ROM icons). */
    if (pack_mode != 3) {
        uint8_t *primary = NULL;
        uint32_t primary_size = 0u;

        if (pack_mode == 1) {
            primary = load_named_bwsp("BW_OW_SPRITE_PACK_PMD", "pokebw_ow_sprites_pmd.bwsp", user_path, &primary_size);
        } else if (pack_mode == 2) {
            primary = load_named_bwsp("BW_OW_SPRITE_PACK_GEN8", "pokebw_ow_sprites_gen8.bwsp", user_path, &primary_size);
        } else if (pack_mode >= 4) {
            if (user_path != NULL && user_path[0] != '\0') {
                primary = read_file_bytes(user_path, &primary_size);
                if (primary != NULL) {
                    fprintf(stderr, "eidos: ow_sprites: loaded user pack %s (%u bytes)\n",
                            user_path, (unsigned)primary_size);
                }
            }
        } else {
            primary = load_named_bwsp("BW_OW_SPRITE_PACK", "pokebw_ow_sprites.bwsp", user_path, &primary_size);
        }

        if (primary != NULL) {
            ingest_bwsp_buffer(primary, primary_size, &next_member, 1);
            free(primary);
        }

        /* Fill any missing species/forms from the default HGSS pack when using PMD/Gen8/User packs. */
        if (pack_mode != 0) {
            uint8_t *fb = load_named_bwsp("BW_OW_SPRITE_PACK", "pokebw_ow_sprites.bwsp", NULL, &primary_size);
            if (fb != NULL) {
                ingest_bwsp_buffer(fb, primary_size, &next_member, 1);
                free(fb);
            }
        }
    }

    /* 2. Synthesize any missing species (1..649 normal+shiny) & alternate forms from ROM a/0/0/7. */
    if (bw_arc_open(&arc_ico, "a/0/0/7") == 0) {
        pal_nclr = read_arc_member(&arc_ico, 0u, &pal_size);
        have_ico = (pal_nclr != NULL);
    }
    if (bw_arc_open(&arc_per, "a/0/1/6") == 0) {
        have_per = 1;
    }
    ptab = (const uint8_t *)bw_arm9_rodata(ICON_PAL_ADDR, ICON_PAL_BYTES);

    if (have_ico) {
        uint8_t *btx = (uint8_t *)malloc(BTX_TOTAL_SIZE);
        if (btx != NULL) {
            for (sp = 1u; sp <= POKEBW_OW_SPECIES_MAX && g_entry_count + 2u <= OW_MAX_SLOTS; sp++) {
                uint32_t icon_member = sp * 2u + 7u;
                uint32_t chr_size = 0u;
                uint8_t *chr = read_arc_member(&arc_ico, icon_member, &chr_size);
                uint32_t bank = (ptab != NULL && sp < ICON_PAL_BYTES) ? (uint32_t)(ptab[sp] & 15u) : 0u;
                uint32_t form_first = 0u, form_cnt = 1u;
                int form_shared = 1;

                if (bank >= 3u) {
                    bank = 0u;
                }
                if (chr != NULL && chr_size >= 0x30u + 1024u) {
                    int sh;
                    for (sh = 0; sh < 2; sh++) {
                        if (find_entry_slot((uint16_t)sp, 0u, sh) < 0 &&
                            next_member < BW_NARC_MAX_MEMBERS && next_member < 65535u) {
                            uint8_t tex_size;
                            build_synthesized_btx0(chr, pal_nclr, pal_size, bank, sh, btx);
                            tex_size = derive_btx0_tex_size(
                                btx, BTX_TOTAL_SIZE, 0u, g_tmpl_tex_by_size[0]);
                            if (bw_vfs_mem_set("", "a/0/4/9", next_member, btx, BTX_TOTAL_SIZE) == 0) {
                                register_entry(&g_tmpl, next_member, (uint16_t)sp, 0u, sh, 0,
                                               0u, tex_size, ANIM_ID_8FRAME, 0, 0, 0, 1u);
                                next_member++;
                            }
                        }
                    }
                }
                free(chr);

                /* Alternate forms from a/0/1/6 */
                if (have_per) {
                    uint32_t psize = 0u;
                    uint8_t *prec = read_arc_member(&arc_per, sp, &psize);
                    if (prec != NULL && psize >= 0x24u) {
                        form_first = rd16_le(prec + 0x1Eu);
                        form_cnt = prec[0x20];
                        form_shared = (prec[0x21] >> 7) & 1;
                    }
                    free(prec);

                    if (form_cnt > 1u && !form_shared) {
                        uint32_t fm;
                        for (fm = 1u; fm < form_cnt && fm < 32u && g_entry_count + 2u <= OW_MAX_SLOTS; fm++) {
                            uint32_t fm_member = (form_first + fm - 1u) * 2u + 1311u;
                            uint32_t fm_pal_idx = form_first + fm + 651u;
                            uint32_t fm_bank = (ptab != NULL && fm_pal_idx < ICON_PAL_BYTES)
                                                   ? (uint32_t)(ptab[fm_pal_idx] & 15u)
                                                   : bank;
                            uint32_t fsize = 0u;
                            uint8_t *fchr;
                            int sh;

                            if (fm_bank >= 3u) {
                                fm_bank = 0u;
                            }
                            if (fm_member >= ICON_MEMBERS) {
                                continue;
                            }
                            fchr = read_arc_member(&arc_ico, fm_member, &fsize);
                            if (fchr != NULL && fsize >= 0x30u + 1024u) {
                                for (sh = 0; sh < 2; sh++) {
                                    if (find_entry_slot((uint16_t)sp, (uint8_t)fm, sh) < 0 &&
                                        next_member < BW_NARC_MAX_MEMBERS && next_member < 65535u) {
                                        uint8_t tex_size;
                                        build_synthesized_btx0(fchr, pal_nclr, pal_size, fm_bank, sh, btx);
                                        tex_size = derive_btx0_tex_size(
                                            btx, BTX_TOTAL_SIZE, 0u, g_tmpl_tex_by_size[0]);
                                        if (bw_vfs_mem_set("", "a/0/4/9", next_member, btx, BTX_TOTAL_SIZE) == 0) {
                                            register_entry(&g_tmpl, next_member, (uint16_t)sp, (uint8_t)fm, sh, 0,
                                                           0u, tex_size, ANIM_ID_8FRAME, 0, 0, 0, 1u);
                                            next_member++;
                                        }
                                    }
                                }
                            }
                            free(fchr);
                        }
                    }
                }
            }
            free(btx);
        }
    }

    free(pal_nclr);
    if (have_ico) {
        bw_arc_close(&arc_ico);
    }
    if (have_per) {
        bw_arc_close(&arc_per);
    }

    bw_vfs_flush_path("a/0/4/9");
    g_applied_pack_mode = pack_mode;
    g_applied_pack_gen = bw_pokebw_setting(POKEBW_SET_OW_SPRITE_PACK_GEN);
    snprintf(g_applied_user_path, sizeof(g_applied_user_path), "%s",
             user_path != NULL ? user_path : "");
    fprintf(stderr,
            "eidos: ow_sprites: pack=%d registered=%u (bwsp=%u, forms=%u, rom_synth=%u)\n",
            pack_mode, (unsigned)g_entry_count, (unsigned)g_custom_count,
            (unsigned)g_form_count, (unsigned)(g_entry_count - g_custom_count));
}

int pokebw_ow_sprites_register(void)
{
    BwArcFile arc_tbl, arc_spr;
    uint8_t *tbl_buf = NULL;
    uint32_t tbl_size = 0u;
    uint32_t rec_count, r;
    int found_anim14 = 0;
    int found_drawproc1 = 0;
    char user_path[1024];
    int pack_mode;

    if (g_registered != 0) {
        return g_registered > 0 ? 0 : -1;
    }
    g_registered = -1;

    g_tmpl_tex_by_size[0] = default_tex_size_for_mdl(0u);
    g_tmpl_tex_by_size[1] = default_tex_size_for_mdl(1u);
    g_tmpl_tex_by_size[2] = default_tex_size_for_mdl(2u);

    if (bw_arc_open(&arc_tbl, "a/0/4/8") != 0) {
        return -1;
    }
    tbl_buf = read_arc_member(&arc_tbl, 0u, &tbl_size);
    bw_arc_close(&arc_tbl);
    if (tbl_buf == NULL || tbl_size < 4u + (WALK_TEMPLATE_CODE + 1u) * PARAM_RECORD_SIZE) {
        free(tbl_buf);
        return -1;
    }
    rec_count = rd32_le(tbl_buf);
    if (rec_count > (tbl_size - 4u) / PARAM_RECORD_SIZE) {
        rec_count = (tbl_size - 4u) / PARAM_RECORD_SIZE;
    }
    memcpy(&g_tmpl, tbl_buf + 4u + WALK_TEMPLATE_CODE * PARAM_RECORD_SIZE, PARAM_RECORD_SIZE);
    for (r = 0u; r < rec_count; r++) {
        struct PokebwMmdlObjCodeParam cand;
        memcpy(&cand, tbl_buf + 4u + r * PARAM_RECORD_SIZE, PARAM_RECORD_SIZE);
        if (cand.drawType == 1u && cand.animId == ANIM_ID_8FRAME) {
            if (!found_anim14 || (!found_drawproc1 && cand.drawProcNo == 1u)) {
                g_tmpl = cand;
                found_anim14 = 1;
                if (cand.drawProcNo == 1u) {
                    found_drawproc1 = 1;
                }
            }
            if (cand.mdlSize <= 2u && cand.texSize < 64u) {
                uint32_t cell_px = cell_px_for_mdl(cand.mdlSize);
                uint32_t s_code = (uint32_t)cand.texSize >> 3;
                uint32_t t_code = (uint32_t)cand.texSize & 7u;
                if ((8u << s_code) >= cell_px && (8u << t_code) >= cell_px) {
                    g_tmpl_tex_by_size[cand.mdlSize] = cand.texSize;
                }
            }
        }
    }
    free(tbl_buf);

    if (bw_arc_open(&arc_spr, "a/0/4/9") != 0) {
        return -1;
    }
    /* Keep 48-member cushion past player_pack's 3x12 slots so live player swaps never collide. */
    g_ow_member_base = arc_spr.count + 48u;
    bw_arc_close(&arc_spr);

    pack_mode = query_active_ow_pack(user_path, (unsigned)sizeof(user_path));
    load_active_pack_into_vfs(pack_mode, user_path);
    g_registered = 1;
    fprintf(stderr,
            "eidos: ow_sprites: ready drawProc=%u anim14=%d tex=[%u,%u,%u] base=%u\n",
            (unsigned)g_tmpl.drawProcNo, found_anim14,
            (unsigned)g_tmpl_tex_by_size[0], (unsigned)g_tmpl_tex_by_size[1],
            (unsigned)g_tmpl_tex_by_size[2], (unsigned)g_ow_member_base);
    return 0;
}

int pokebw_ow_sprites_needs_reload(void)
{
    char user_path[1024];
    int mode;
    int gen;

    if (g_registered <= 0) {
        return 0;
    }
    gen = bw_pokebw_setting(POKEBW_SET_OW_SPRITE_PACK_GEN);
    if (gen != g_applied_pack_gen) {
        return 1;
    }
    mode = query_active_ow_pack(user_path, (unsigned)sizeof(user_path));
    if (mode != g_applied_pack_mode) {
        return 1;
    }
    if (mode >= 4 && strcmp(user_path, g_applied_user_path) != 0) {
        return 1;
    }
    return 0;
}

int pokebw_ow_sprites_reload(void *mmdlSys)
{
    char user_path[1024];
    int mode;
    void *cont = NULL;
    uint32_t i;

    if (g_registered <= 0) {
        return -1;
    }
    if (mmdlSys != NULL && ov010_FLDMMDL_SysGetBlActCont != NULL) {
        cont = ov010_FLDMMDL_SysGetBlActCont(mmdlSys);
    }
    if (cont != NULL &&
        ov021_FLDMMDL_BLACT_FindRes != NULL &&
        ov021_FLDMMDL_BLACT_DeleteRes != NULL) {
        for (i = 0u; i < g_entry_count; i++) {
            if (g_entries[i].active) {
                uint16_t slot = 0xFFFFu, flags = 0u;
                if (ov021_FLDMMDL_BLACT_CancelReservedRes != NULL) {
                    (void)ov021_FLDMMDL_BLACT_CancelReservedRes(cont, g_entries[i].obj_code);
                }
                if (ov021_FLDMMDL_BLACT_FindRes(cont, g_entries[i].obj_code, &slot, &flags) != 0 &&
                    slot != 0xFFFFu) {
                    ov021_FLDMMDL_BLACT_DeleteRes(cont, g_entries[i].obj_code);
                }
            }
        }
        for (i = POKEBW_OW_WATER_OBJCODE_BASE; i < POKEBW_OW_WATER_OBJCODE_END; i++) {
            uint16_t slot = 0xFFFFu, flags = 0u;
            if (ov021_FLDMMDL_BLACT_CancelReservedRes != NULL) {
                (void)ov021_FLDMMDL_BLACT_CancelReservedRes(cont, i);
            }
            if (ov021_FLDMMDL_BLACT_FindRes(cont, i, &slot, &flags) != 0 &&
                slot != 0xFFFFu) {
                ov021_FLDMMDL_BLACT_DeleteRes(cont, (uint16_t)i);
            }
        }
    }

    mode = query_active_ow_pack(user_path, (unsigned)sizeof(user_path));
    load_active_pack_into_vfs(mode, user_path);
    if (mmdlSys != NULL && ARC_TOOL_DeleteHandle != NULL && ARC_TOOL_CreateHandle != NULL) {
        struct PokebwMmdlSysArcView *sv = (struct PokebwMmdlSysArcView *)mmdlSys;
        if (sv->resArcHandle != NULL) {
            ARC_TOOL_DeleteHandle(sv->resArcHandle);
            sv->resArcHandle = ARC_TOOL_CreateHandle(0x31u, (uint32_t)sv->heapId);
        }
    }
    if (pokebw_gear_mark_dirty != NULL) {
        pokebw_gear_mark_dirty();
    }
    return 0;
}

static uint8_t get_px4(const uint8_t *texels, uint32_t row_bytes, uint32_t x, uint32_t y)
{
    uint8_t b = texels[y * row_bytes + (x >> 1)];
    return (x & 1u) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0Fu);
}

static void set_px4(uint8_t *texels, uint32_t row_bytes, uint32_t x, uint32_t y, uint8_t val)
{
    uint8_t *p = &texels[y * row_bytes + (x >> 1)];
    uint8_t v = (uint8_t)(val & 0x0Fu);
    if (x & 1u) {
        *p = (uint8_t)((*p & 0x0Fu) | (v << 4));
    } else {
        *p = (uint8_t)((*p & 0xF0u) | v);
    }
}

static uint8_t pick_or_alloc_water_pal(
    uint8_t *pal,
    uint8_t used_pal[16],
    uint16_t target_bgr555,
    int avoid_idx)
{
    int tr = (int)(target_bgr555 & 31u);
    int tg = (int)((target_bgr555 >> 5) & 31u);
    int tb = (int)((target_bgr555 >> 10) & 31u);
    uint32_t i;
    int best_i = 1;
    int best_d = 0x7FFFFFFF;

    for (i = 1u; i < 16u; i++) {
        if (used_pal[i] == 0u) {
            wr16_le(pal + i * 2u, (uint16_t)(target_bgr555 & 0x7FFFu));
            used_pal[i] = 1u;
            return (uint8_t)i;
        }
    }

    for (i = 1u; i < 16u; i++) {
        uint16_t c = rd16_le(pal + i * 2u);
        int r = (int)(c & 31u);
        int g = (int)((c >> 5) & 31u);
        int b = (int)((c >> 10) & 31u);
        int d = (r - tr) * (r - tr) + (g - tg) * (g - tg) + (b - tb) * (b - tb);
        if ((int)i == avoid_idx) {
            d += 64;
        }
        if (d < best_d) {
            best_d = d;
            best_i = (int)i;
        }
    }
    return (uint8_t)best_i;
}

static void clip_btx0_water_submerge(uint8_t *btx, uint32_t mdl_size, uint8_t tex_size)
{
    static const uint16_t FOAM_BGR555 = 0x7FFDu;
    static const uint16_t WATER_BGR555 = 0x7F51u;
    uint32_t file_size, sec_off, tex0_avail, td_off, td_avail, ofs_entries, ofs_tex, ofs_pal;
    uint16_t tex_ofs, params;
    uint32_t fmt, s_code, t_code, tex_w, tex_h, cell_px, cols, rows, total_cells, row_bytes;
    uint32_t min_top_y, max_bot_y, body_h, submerge_px, cut_src_y, waterline_dst_y;
    int32_t shift_y;
    int has_px = 0;
    uint8_t *tex0;
    const uint8_t *td;
    uint8_t *texels;
    uint8_t tmp[64u * 64u];
    uint8_t used_pal[16];
    uint32_t cell_idx;

    if (btx == NULL || btx[0] != 'B' || btx[1] != 'T' || btx[2] != 'X' || btx[3] != '0') {
        return;
    }
    file_size = rd32_le(btx + 0x08u);
    sec_off = rd32_le(btx + 0x10u);
    if (file_size < 0x54u || sec_off < 0x10u || sec_off + 0x3Cu > file_size) {
        return;
    }
    tex0 = btx + sec_off;
    tex0_avail = file_size - sec_off;
    if (tex0[0] != 'T' || tex0[1] != 'E' || tex0[2] != 'X' || tex0[3] != '0') {
        return;
    }
    td_off = rd16_le(tex0 + 0x0Eu);
    ofs_tex = rd32_le(tex0 + 0x14u);
    ofs_pal = rd32_le(tex0 + 0x38u);
    if (td_off < 0x3Cu || td_off + 24u > tex0_avail || ofs_tex > tex0_avail) {
        return;
    }
    td = tex0 + td_off;
    td_avail = tex0_avail - td_off;
    ofs_entries = rd16_le(td + 6u);
    if (ofs_entries < 8u || ofs_entries + 8u > td_avail) {
        return;
    }
    tex_ofs = rd16_le(td + ofs_entries + 4u);
    params = rd16_le(td + ofs_entries + 6u);
    fmt = (params >> 10) & 7u;
    if (fmt != 3u) {
        return; /* only process 4bpp PAL16 textures */
    }
    s_code = (tex_size < 64u) ? ((uint32_t)tex_size >> 3) : ((params >> 4) & 7u);
    t_code = (tex_size < 64u) ? ((uint32_t)tex_size & 7u) : ((params >> 7) & 7u);
    tex_w = 8u << s_code;
    tex_h = 8u << t_code;
    cell_px = cell_px_for_mdl((uint8_t)mdl_size);
    if (cell_px == 0u || cell_px > 64u || tex_w > 512u || tex_h > 1024u ||
        tex_w < cell_px || tex_h < cell_px ||
        ofs_tex + ((uint32_t)tex_ofs << 3) + (tex_w * tex_h) / 2u > tex0_avail) {
        return;
    }

    cols = tex_w / cell_px;
    rows = tex_h / cell_px;
    total_cells = cols * rows;
    row_bytes = tex_w / 2u;
    if (total_cells == 0u) {
        return;
    }
    texels = tex0 + ofs_tex + ((uint32_t)tex_ofs << 3);

    /* Pass 1: find global opaque vertical bounds across all animation cells. */
    min_top_y = cell_px;
    max_bot_y = 0u;
    for (cell_idx = 0u; cell_idx < total_cells; cell_idx++) {
        uint32_t col = cell_idx % cols;
        uint32_t row = cell_idx / cols;
        uint32_t x0 = col * cell_px;
        uint32_t y0 = row * cell_px;
        uint32_t cy, cx;
        for (cy = 0u; cy < cell_px; cy++) {
            for (cx = 0u; cx < cell_px; cx++) {
                if (get_px4(texels, row_bytes, x0 + cx, y0 + cy) != 0u) {
                    if (!has_px) {
                        min_top_y = cy;
                        max_bot_y = cy;
                        has_px = 1;
                    } else {
                        if (cy < min_top_y) min_top_y = cy;
                        if (cy > max_bot_y) max_bot_y = cy;
                    }
                }
            }
        }
    }
    if (!has_px || max_bot_y < min_top_y) {
        return;
    }

    body_h = max_bot_y - min_top_y + 1u;
    submerge_px = (body_h * 38u + 50u) / 100u;
    if (body_h > 6u) {
        if (submerge_px < 3u) {
            submerge_px = 3u;
        }
        if (submerge_px > body_h - 5u) {
            submerge_px = body_h - 5u;
        }
    } else {
        submerge_px = body_h / 2u;
    }
    if (submerge_px == 0u || max_bot_y <= submerge_px) {
        return;
    }
    cut_src_y = max_bot_y - submerge_px;
    waterline_dst_y = (cell_px >= 32u) ? (cell_px - 3u) : (cell_px - 2u);
    shift_y = (int32_t)waterline_dst_y - (int32_t)cut_src_y;

    /* Pass 2: shift rows 0..cut_src_y to waterline_dst_y & record used palette indices. */
    memset(used_pal, 0, sizeof(used_pal));
    used_pal[0] = 1u;
    for (cell_idx = 0u; cell_idx < total_cells; cell_idx++) {
        uint32_t col = cell_idx % cols;
        uint32_t row = cell_idx / cols;
        uint32_t x0 = col * cell_px;
        uint32_t y0 = row * cell_px;
        uint32_t sy, cy, cx;

        memset(tmp, 0, cell_px * cell_px);
        for (sy = 0u; sy <= cut_src_y; sy++) {
            int32_t dy = (int32_t)sy + shift_y;
            if (dy >= 0 && (uint32_t)dy < cell_px) {
                for (cx = 0u; cx < cell_px; cx++) {
                    uint8_t px = get_px4(texels, row_bytes, x0 + cx, y0 + sy);
                    tmp[(uint32_t)dy * cell_px + cx] = px;
                    if (px != 0u) {
                        used_pal[px & 0x0Fu] = 1u;
                    }
                }
            }
        }
        for (cy = 0u; cy < cell_px; cy++) {
            for (cx = 0u; cx < cell_px; cx++) {
                set_px4(texels, row_bytes, x0 + cx, y0 + cy, tmp[cy * cell_px + cx]);
            }
        }
    }

    /* Pass 3: pick or allocate bright foam-white & water-highlight palette slots. */
    if (ofs_pal + 32u > tex0_avail) {
        return;
    }
    {
        uint8_t *pal = tex0 + ofs_pal;
        uint8_t foam_idx = pick_or_alloc_water_pal(pal, used_pal, FOAM_BGR555, -1);
        uint8_t water_idx = pick_or_alloc_water_pal(pal, used_pal, WATER_BGR555, (int)foam_idx);

        /* Pass 4: draw animated 2-phase waterline foam, outer tips, and water shimmer ring. */
        for (cell_idx = 0u; cell_idx < total_cells; cell_idx++) {
            uint32_t col = cell_idx % cols;
            uint32_t row = cell_idx / cols;
            uint32_t x0 = col * cell_px;
            uint32_t y0 = row * cell_px;
            uint32_t phase = cell_idx & 1u;
            uint32_t scan_start = (waterline_dst_y >= 2u) ? (waterline_dst_y - 2u) : 0u;
            uint32_t span_l = cell_px, span_r = 0u;
            int has_span = 0;
            uint32_t sy, cx;

            for (sy = scan_start; sy <= waterline_dst_y; sy++) {
                for (cx = 0u; cx < cell_px; cx++) {
                    if (get_px4(texels, row_bytes, x0 + cx, y0 + sy) != 0u) {
                        if (!has_span) {
                            span_l = cx;
                            span_r = cx;
                            has_span = 1;
                        } else {
                            if (cx < span_l) span_l = cx;
                            if (cx > span_r) span_r = cx;
                        }
                    }
                }
            }
            if (!has_span || span_l > span_r) {
                continue;
            }

            /* Waterline cut row: edge caps + dotted foam break + outward spray wings. */
            set_px4(texels, row_bytes, x0 + span_l, y0 + waterline_dst_y, foam_idx);
            set_px4(texels, row_bytes, x0 + span_r, y0 + waterline_dst_y, foam_idx);
            for (cx = span_l; cx <= span_r; cx++) {
                if (((cx + phase) & 3u) == 0u &&
                    get_px4(texels, row_bytes, x0 + cx, y0 + waterline_dst_y) != 0u) {
                    set_px4(texels, row_bytes, x0 + cx, y0 + waterline_dst_y, foam_idx);
                }
            }
            if (span_l >= 1u) {
                set_px4(texels, row_bytes, x0 + span_l - 1u, y0 + waterline_dst_y, foam_idx);
            }
            if (phase != 0u && span_l >= 2u) {
                set_px4(texels, row_bytes, x0 + span_l - 2u, y0 + waterline_dst_y, water_idx);
            }
            if (span_r + 1u < cell_px) {
                set_px4(texels, row_bytes, x0 + span_r + 1u, y0 + waterline_dst_y, foam_idx);
            }
            if (phase != 0u && span_r + 2u < cell_px) {
                set_px4(texels, row_bytes, x0 + span_r + 2u, y0 + waterline_dst_y, water_idx);
            }

            /* Row below waterline: broken pixel-art foam & sky-blue ripple arc. */
            if (waterline_dst_y + 1u < cell_px) {
                uint32_t ry = waterline_dst_y + 1u;
                uint32_t rl = (span_l > 1u + phase) ? (span_l - 1u - phase) : 0u;
                uint32_t rr = (span_r + 1u + phase < cell_px) ? (span_r + 1u + phase) : (cell_px - 1u);
                for (cx = rl; cx <= rr; cx++) {
                    uint8_t col_idx;
                    if (((cx + phase) % 7u) == 3u) {
                        continue;
                    }
                    col_idx = (cx >= span_l && cx <= span_r && ((cx + phase) & 1u) == 0u)
                                  ? foam_idx
                                  : water_idx;
                    set_px4(texels, row_bytes, x0 + cx, y0 + ry, col_idx);
                }
            }

            /* Second row below waterline: subtle broken inner shimmer highlight. */
            if (waterline_dst_y + 2u < cell_px) {
                uint32_t ry2 = waterline_dst_y + 2u;
                uint32_t span_w = span_r - span_l + 1u;
                uint32_t trim = span_w / 5u;
                uint32_t ml = span_l + trim;
                uint32_t mr = span_r - trim;
                for (cx = ml; cx <= mr; cx++) {
                    if (((cx + phase) & 1u) == 0u) {
                        set_px4(texels, row_bytes, x0 + cx, y0 + ry2, water_idx);
                    }
                }
            }
        }
    }
}

static const struct PokebwOwEntry *lookup_water_entry(uint32_t objCode)
{
    if (objCode >= POKEBW_OW_WATER_OBJCODE_BASE && objCode < POKEBW_OW_WATER_OBJCODE_END) {
        const struct PokebwOwEntry *w = &g_water_entries[objCode - POKEBW_OW_WATER_OBJCODE_BASE];
        if (w->active) {
            return w;
        }
    }
    return NULL;
}

uint8_t pokebw_ow_sprite_mdl_size(uint16_t objCode)
{
    uint32_t slot;
    const struct PokebwOwEntry *w = lookup_water_entry(objCode);
    if (w != NULL) {
        return w->param.mdlSize;
    }
    if (objCode < POKEBW_OW_OBJCODE_BASE || objCode >= POKEBW_OW_OBJCODE_END) {
        return 0u;
    }
    slot = objCode - POKEBW_OW_OBJCODE_BASE;
    if (slot < g_entry_count && g_entries[slot].active) {
        return g_entries[slot].param.mdlSize;
    }
    return 0u;
}

uint16_t pokebw_ow_sprite_objcode(uint16_t species, uint8_t form, int shiny)
{
    int slot = find_entry_slot(species, form, shiny);
    if (slot < 0 && form != 0u) {
        slot = find_entry_slot(species, 0u, shiny);
    }
    if (slot < 0 && shiny) {
        slot = find_entry_slot(species, form, 0);
    }
    if (slot < 0) {
        return 0u;
    }
    return g_entries[slot].obj_code;
}

uint16_t pokebw_ow_sprite_water_objcode(uint32_t pool_slot, uint16_t species, uint8_t form, int shiny)
{
    uint16_t base_code;
    uint32_t base_idx;
    struct PokebwOwEntry *w;

    if (pool_slot >= POKEBW_OW_WATER_SLOTS) {
        return 0u;
    }
    base_code = pokebw_ow_sprite_objcode(species, form, shiny);
    if (base_code == 0u || base_code < POKEBW_OW_OBJCODE_BASE || base_code >= POKEBW_OW_WATER_OBJCODE_BASE) {
        return 0u;
    }
    base_idx = (uint32_t)(base_code - POKEBW_OW_OBJCODE_BASE);
    if (base_idx >= g_entry_count || !g_entries[base_idx].active) {
        return 0u;
    }
    w = &g_water_entries[pool_slot];
    *w = g_entries[base_idx];
    w->obj_code = (uint16_t)(POKEBW_OW_WATER_OBJCODE_BASE + pool_slot);
    w->param.code = w->obj_code;
    w->active = 1u;
    return w->obj_code;
}

int pokebw_ow_sprites_is_code(uint32_t objCode)
{
    uint32_t slot;
    if (lookup_water_entry(objCode) != NULL) {
        return 1;
    }
    if (objCode < POKEBW_OW_OBJCODE_BASE || objCode >= POKEBW_OW_OBJCODE_END) {
        return 0;
    }
    slot = objCode - POKEBW_OW_OBJCODE_BASE;
    return (slot < g_entry_count && g_entries[slot].active) ? 1 : 0;
}

void pokebw_ow_sprites_stats(uint32_t *out_total, uint32_t *out_custom, uint32_t *out_forms)
{
    if (out_total != NULL) {
        *out_total = g_entry_count;
    }
    if (out_custom != NULL) {
        *out_custom = g_custom_count;
    }
    if (out_forms != NULL) {
        *out_forms = g_form_count;
    }
}

void __wrap_ov010_FLDMMDL_LoadObjCodeParam(const void *sys, uint32_t objCode, void *out)
{
    const struct PokebwOwEntry *w = lookup_water_entry(objCode);
    if (w != NULL && out != NULL) {
        memcpy(out, &w->param, PARAM_RECORD_SIZE);
        return;
    }
    if (objCode >= POKEBW_OW_OBJCODE_BASE && objCode < POKEBW_OW_OBJCODE_END && out != NULL) {
        uint32_t slot = objCode - POKEBW_OW_OBJCODE_BASE;
        if (slot < g_entry_count && g_entries[slot].active) {
            memcpy(out, &g_entries[slot].param, PARAM_RECORD_SIZE);
            return;
        }
    }
    __real_ov010_FLDMMDL_LoadObjCodeParam(sys, objCode, out);
    if (pokebw_player_pack_patch_objcode_param != NULL) {
        pokebw_player_pack_patch_objcode_param(objCode, out);
    }
}

void __wrap_ov021_FLDMMDL_BLACT_RegisterLoadedRes(void *mmdlSys)
{
    if (mmdlSys != NULL && ov010_FLDMMDL_SysGetBlActCont != NULL && G3D_SYSTEM_GetResourceFile != NULL) {
        struct PokebwOwBlactSys *cont = (struct PokebwOwBlactSys *)ov010_FLDMMDL_SysGetBlActCont(mmdlSys);
        if (cont != NULL && cont->reserve != NULL && cont->reserve->isActive == 1u &&
            cont->reserve->addRes != NULL) {
            uint16_t i;
            for (i = 0u; i < cont->reserve->addResMax; i++) {
                struct PokebwOwBlactAddRes *ar = &cont->reserve->addRes[i];
                if (ar->resHandle != NULL && ar->isReady == 1u &&
                    ar->code >= POKEBW_OW_WATER_OBJCODE_BASE &&
                    ar->code < POKEBW_OW_WATER_OBJCODE_END) {
                    uint8_t *btx = (uint8_t *)G3D_SYSTEM_GetResourceFile(ar->resHandle);
                    clip_btx0_water_submerge(btx, ar->mdlSize, ar->texSize);
                }
            }
        }
    }
    __real_ov021_FLDMMDL_BLACT_RegisterLoadedRes(mmdlSys);
}
