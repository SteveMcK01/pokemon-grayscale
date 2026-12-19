/*
 * sdk/pokebw_player_pack.h -- Unified Custom Player Sprite Pack &
 * Bicycle-to-Skateboard override engine for Pokémon Grayscale.
 *
 * Supports:
 *   - Bundled `.bwpp` sprite packs (`pokebw_player_sprites.bwpp`)
 *   - User-supplied packs in `<save_dir>/player_sprites/<name>` (.bwpp or loose files)
 *   - Live switching between Vanilla / Custom Boy / User Packs and Bicycle / Skateboard
 *   - Live `"Bicycle"` / `"Bike"` / `"Cycling"` -> `"Skateboard"` / `"Skating"` text replacement
 *   - 100% vanilla save compatibility (MMDL objCodes in saves are never altered)
 */

#ifndef POKEBW_PLAYER_PACK_H
#define POKEBW_PLAYER_PACK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    /* Overworld BTX0 slots (injected into a/0/4/9) */
    POKEBW_PP_SLOT_HERO_WALK              = 0,  /* objCode 1 */
    POKEBW_PP_SLOT_HERO_BIKE              = 1,  /* objCode 2 (when Bicycle mode) */
    POKEBW_PP_SLOT_HERO_SKATEBOARD        = 2,  /* objCode 2 (when Skateboard mode) */
    POKEBW_PP_SLOT_HERO_SURF              = 3,  /* objCode 3 (Surf / Dive) */
    POKEBW_PP_SLOT_HERO_ACTION4           = 4,  /* objCode 0x88/0x89 (Item-get pose, 32x32) */
    POKEBW_PP_SLOT_HERO_ACTION5           = 5,  /* objCode 0x8A/0x8B (Save / Report pose, 32x32) */
    POKEBW_PP_SLOT_HERO_ACTION6           = 6,  /* objCode 0x8C/0x8D */
    POKEBW_PP_SLOT_HERO_ACTION7           = 7,  /* objCode 0x9E/0x9F */
    POKEBW_PP_SLOT_HERO_ACTION8           = 8,  /* objCode 0xA0/0xA1 (Fishing pose, 64x64) */
    POKEBW_PP_SLOT_HERO_ACTION9           = 9,  /* objCode 0x9C/0x9D (Sweet Scent / HM command, 32x32) */
    POKEBW_PP_SLOT_VANILLA_HERO_SKATE     = 10, /* objCode 2 (Vanilla boy + Skateboard) */
    POKEBW_PP_SLOT_VANILLA_HEROINE_SKATE  = 11, /* objCode 5 (Vanilla girl + Skateboard) */
    POKEBW_PP_OW_SLOTS                    = 12,

    /* Battle Back (a/0/7/3 block 0: members 0, 1, 7) */
    POKEBW_PP_SLOT_HERO_BACK_NCGR         = 12,
    POKEBW_PP_SLOT_HERO_BACK_NCBR         = 13,
    POKEBW_PP_SLOT_HERO_BACK_NCLR         = 14,

    /* Battle Front / Trainer Card (a/0/7/2 block 0: members 0, 1, 7) */
    POKEBW_PP_SLOT_HERO_FRONT_NCGR        = 15,
    POKEBW_PP_SLOT_HERO_FRONT_NCBR        = 16,
    POKEBW_PP_SLOT_HERO_FRONT_NCLR        = 17,

    /* Title / Menu walking sheet (a/0/3/1: member 5 NCGR, member 4 NCLR) */
    POKEBW_PP_SLOT_HERO_TITLE_NCGR        = 18,
    POKEBW_PP_SLOT_HERO_TITLE_NCLR        = 19,

    /* Bag Bicycle item icon (a/0/2/5: item 450 lo/hi) */
    POKEBW_PP_SLOT_SKATEBOARD_ICON_NCGR   = 20,
    POKEBW_PP_SLOT_SKATEBOARD_ICON_NCLR   = 21,

    /* Xtransceiver story call portrait (ov174: 128x192 8bpp tiled NCGR + 256 NCLR) */
    POKEBW_PP_SLOT_HERO_XTRANS_NCGR       = 22,
    POKEBW_PP_SLOT_HERO_XTRANS_NCLR       = 23,

    /* Overworld VS Cut-In mugshot (ov021 FLD3D_CI a/1/8/0: members 0,1 NCGR + 22,23 NCLR) */
    POKEBW_PP_SLOT_HERO_VS_NCGR           = 24,
    POKEBW_PP_SLOT_HERO_VS_NCLR           = 25,

    /* HM Fly cut-in 3D animation sprites (ov021 FLD_WIPE_3DOBJ a/1/1/7 -> a/1/1/5: 32x128 4-frame BTX0) */
    POKEBW_PP_SLOT_HERO_FLY               = 26,

    POKEBW_PP_SLOT_COUNT                  = 27,
};

int  pokebw_player_pack_register(void);
void pokebw_player_pack_patch_objcode_param(uint32_t objCode, void *out);
void pokebw_player_pack_on_field_tick(void *gameSystem, void *fieldMap);
void pokebw_player_pack_stats(uint32_t *out_bundled_slots, uint32_t *out_user_slots);
uint32_t pokebw_player_pack_version(void);
int  pokebw_player_pack_get_front_rgba80(uint8_t out_rgba[80 * 80 * 4]);
int  pokebw_player_pack_get_walk_rgba32(int dir, int frame, uint8_t out_rgba[32 * 32 * 4]);

/* Live Skateboard text replacement helpers (safe across all scenes). */
void pokebw_skateboard_patch_strbuf(void *strbuf);
void pokebw_skateboard_patch_units(uint16_t *units, uint32_t maxLen);
void pokebw_skateboard_patch_utf8(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_PLAYER_PACK_H */
