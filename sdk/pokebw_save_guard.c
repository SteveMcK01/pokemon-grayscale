/*
 * sdk/pokebw_save_guard.c -- Route 3 Save-Screen & BlAct Resource Guard.
 *
 * 1. Expands FLDMMDL_BLACT_Init resMax from 32 to 64 (matching mmdlBbdAct's
 *    0x40 billboard slots) so dense maps like Route 3 + follower + wilds
 *    cannot overflow cont->resTable.
 * 2. Provides safe guest BlAct resource cleanup & free-slot accounting for
 *    pokebw_follower.c and pokebw_wild.c (eliminating the 1-frame VBlank
 *    guest-resource leak and VRAM-failure poisoned 0xFFFF slot).
 * 3. Releases synthetic follower & wild Mmdls on Save entry/subscreen mode 7
 *    and guards REPORT_EVENT_Main against stalling indefinitely in avatar
 *    form-change, loader-thread, save-bar, or saved-SE waits.
 *
 * Linked into eidos_boot only (CMakeLists.txt) via -Wl,--wrap on:
 *   ov021_FLDMMDL_BLACT_Init
 *   ov010_REPORT_EVENT_Main
 *   ov021_FIELD_PLAYER_StepFormChange
 *   ov021_FIELD_PLAYER_CheckAnimePaused
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "pokebw_save_guard.h"
#include "pokebw_follower.h"
#include "pokebw_wild.h"

#if defined(__GNUC__) || defined(__clang__)
#define POKEBW_SG_WEAK __attribute__((weak))
#else
#define POKEBW_SG_WEAK
#endif

#define BLACT_RESBIT_GUEST       0x0001u
#define BLACT_MIN_RES_MAX        0x40u
#define REPORT_SUBSCREEN_MODE    7u
#define REPORT_RESULT_RUNNING    2

#define REPORT_STATE_LOCK_PLAYER 0u
#define REPORT_STATE_PRINT_SAVE  5u
#define REPORT_STATE_WAIT_SAVE   6u
#define REPORT_STATE_WAIT_REQ    7u
#define REPORT_STATE_START_SAVE  8u
#define REPORT_STATE_SAVE        9u
#define REPORT_STATE_SAVED       10u
#define REPORT_STATE_WAIT_MSG    11u
#define REPORT_STATE_WAIT_SE     12u
#define REPORT_STATE_FAILED      13u
#define REPORT_STATE_WAIT_KTO    16u

/* ABI-matched view of ov021/fldmmdl_blact_types.h BlactResIndex (8 bytes). */
struct PokebwBlactResIndex {
    uint16_t code;      /* 0x00 */
    uint16_t slotIndex; /* 0x02 */
    uint16_t flags;     /* 0x04 */
    uint16_t pad06;     /* 0x06 */
};

/* ABI-matched view of ov021/fldmmdl_blact_types.h BlactResTable (8 bytes on ILP32). */
struct PokebwBlactResTable {
    int                         count;   /* 0x00 */
    struct PokebwBlactResIndex *entries; /* 0x04 */
};

/* ABI-matched partial view of ov021/fldmmdl_blact_types.h BlactSys. */
struct PokebwBlactSys {
    uint8_t                    entryHookFlag; /* 0x00 */
    uint8_t                    pad01;         /* 0x01 */
    uint16_t                   resMax;        /* 0x02 */
    void                      *bbdActSys;     /* 0x04 */
    uint16_t                   slotBase;      /* 0x08 */
    uint8_t                    pad0A[6];      /* 0x0A */
    void                      *mmdlSys;       /* 0x10 */
    struct PokebwBlactResTable resTable;      /* 0x14 */
};

/* ABI-matched view of ov021/field_subscreen_types.h FieldSubscreen. */
struct PokebwFieldSubscreen {
    uint32_t mode;        /* 0x00 */
    uint32_t nextMode;    /* 0x04 */
    uint32_t state;       /* 0x08 */
    uint16_t heapId;      /* 0x0C */
    uint16_t padHeap;     /* 0x0E */
    uint32_t panelResult; /* 0x10 */
    void    *fieldMap;    /* 0x14 */
    void   (*callback)(void *); /* 0x18 */
    void    *callbackArg; /* 0x1C */
    void    *cgear;       /* 0x20: ReportWork when mode == 7 */
};

/* ABI-matched partial view of ov010/field_event_types.h ReportEventWork. */
struct PokebwReportEventWork {
    void *saveControl; /* 0x00 */
    void *gameSystem;  /* 0x04 */
    void *fieldMap;    /* 0x08 */
};

typedef char pokebw_sg_idx_size_check[
    sizeof(struct PokebwBlactResIndex) == 8u ? 1 : -1];
#if defined(__wasm32__) || defined(__ILP32__)
typedef char pokebw_sg_tbl_size_check[
    sizeof(struct PokebwBlactResTable) == 8u ? 1 : -1];
typedef char pokebw_sg_blact_off_check[
    offsetof(struct PokebwBlactSys, resTable) == 0x14u ? 1 : -1];
typedef char pokebw_sg_sub_cgear_check[
    offsetof(struct PokebwFieldSubscreen, cgear) == 0x20u ? 1 : -1];
typedef char pokebw_sg_rew_fm_check[
    offsetof(struct PokebwReportEventWork, fieldMap) == 0x08u ? 1 : -1];
#endif

/* ARM9 symbols */
extern int  GFL_USE_IsLoaderBusy(void) POKEBW_SG_WEAK;
extern void GFL_USE_StopLoaderThread(void) POKEBW_SG_WEAK;

/* ov010 symbols */
extern void *ov010_FLDMMDL_SysGetBlActCont(void *sys) POKEBW_SG_WEAK;

/* ov021 symbols */
extern void *ov021_FIELDMAP_GetMmdlSys(void *fieldMap) POKEBW_SG_WEAK;
extern void *ov021_FIELDMAP_GetSubscreen(void *fieldMap) POKEBW_SG_WEAK;
extern int   ov021_FLDMMDL_BLACT_FindRes(
    void *cont, uint32_t code, uint16_t *slotIndex, uint16_t *flags) POKEBW_SG_WEAK;
extern int   ov021_FLDMMDL_BLACT_CancelReservedRes(void *cont, uint32_t code) POKEBW_SG_WEAK;
extern void  ov021_FLDMMDL_BLACT_DeleteRes(void *cont, uint16_t code) POKEBW_SG_WEAK;

/* Linker __real_ targets */
extern void __real_ov021_FLDMMDL_BLACT_Init(void *mmdlSys, void *bbdActSys, uint32_t resMax);
extern int  __real_ov010_REPORT_EVENT_Main(void *w, uint32_t *state);
extern int  __real_ov021_FIELD_PLAYER_StepFormChange(void *player);
extern int  __real_ov021_FIELD_PLAYER_CheckAnimePaused(void *player);

static void    *g_last_work = NULL;
static uint32_t g_last_state = 0xFFFFFFFFu;
static uint32_t g_state_frames = 0u;
static int      g_in_report_main = 0;
static int      g_force_avatar_ready = 0;
static int      g_logged_avatar_timeout = 0;
static int      g_logged_loader_timeout = 0;
static int      g_logged_bar_timeout = 0;
static int      g_logged_se_timeout = 0;

static void reset_report_watch(void)
{
    g_last_work = NULL;
    g_last_state = 0xFFFFFFFFu;
    g_state_frames = 0u;
    g_force_avatar_ready = 0;
    g_logged_avatar_timeout = 0;
    g_logged_loader_timeout = 0;
    g_logged_bar_timeout = 0;
    g_logged_se_timeout = 0;
}

void pokebw_blact_cleanup_guest_res(void *mmdlSys, uint16_t objCode)
{
    struct PokebwBlactSys *cont;
    uint16_t slot = 0xFFFFu;
    uint16_t flags = 0u;

    if (mmdlSys == NULL || objCode == 0u || objCode == 0xFFFFu ||
        ov010_FLDMMDL_SysGetBlActCont == NULL) {
        return;
    }
    cont = (struct PokebwBlactSys *)ov010_FLDMMDL_SysGetBlActCont(mmdlSys);
    if (cont == NULL) {
        return;
    }
    if (ov021_FLDMMDL_BLACT_CancelReservedRes != NULL) {
        (void)ov021_FLDMMDL_BLACT_CancelReservedRes(cont, (uint32_t)objCode);
    }
    if (ov021_FLDMMDL_BLACT_FindRes == NULL ||
        ov021_FLDMMDL_BLACT_FindRes(cont, (uint32_t)objCode, &slot, &flags) != 1) {
        return;
    }
    if ((flags & BLACT_RESBIT_GUEST) == 0u) {
        return;
    }
    if (slot != 0xFFFFu && slot < BLACT_MIN_RES_MAX) {
        if (ov021_FLDMMDL_BLACT_DeleteRes != NULL) {
            ov021_FLDMMDL_BLACT_DeleteRes(cont, objCode);
        }
        return;
    }
    /* Poisoned 0xFFFF VRAM-failure entry: clear directly without calling DeleteVramSlot. */
    if (cont->resTable.entries != NULL && cont->resTable.count > 0) {
        int i;
        for (i = 0; i < cont->resTable.count; i++) {
            struct PokebwBlactResIndex *e = &cont->resTable.entries[i];
            if (e->code == objCode) {
                e->code = 0xFFFFu;
                e->slotIndex = 0xFFFFu;
                e->flags = 0u;
                return;
            }
        }
    }
}

int pokebw_blact_has_res(void *mmdlSys, uint16_t objCode)
{
    void *cont;
    uint16_t slot = 0xFFFFu;
    uint16_t flags = 0u;

    if (mmdlSys == NULL || objCode == 0u || objCode == 0xFFFFu ||
        ov010_FLDMMDL_SysGetBlActCont == NULL ||
        ov021_FLDMMDL_BLACT_FindRes == NULL) {
        return 0;
    }
    cont = ov010_FLDMMDL_SysGetBlActCont(mmdlSys);
    if (cont == NULL) {
        return 0;
    }
    return (ov021_FLDMMDL_BLACT_FindRes(cont, (uint32_t)objCode, &slot, &flags) == 1 &&
            slot != 0xFFFFu)
               ? 1
               : 0;
}

int pokebw_blact_free_res_slots(void *mmdlSys)
{
    struct PokebwBlactSys *cont;
    int free_cnt = 0;
    int i;

    if (mmdlSys == NULL || ov010_FLDMMDL_SysGetBlActCont == NULL) {
        return (int)BLACT_MIN_RES_MAX;
    }
    cont = (struct PokebwBlactSys *)ov010_FLDMMDL_SysGetBlActCont(mmdlSys);
    if (cont == NULL || cont->resTable.entries == NULL || cont->resTable.count <= 0) {
        return (int)BLACT_MIN_RES_MAX;
    }
    for (i = 0; i < cont->resTable.count; i++) {
        if (cont->resTable.entries[i].code == 0xFFFFu) {
            free_cnt++;
        }
    }
    return free_cnt;
}

int pokebw_field_is_save_subscreen(void *fieldMap)
{
    struct PokebwFieldSubscreen *sub;

    if (fieldMap == NULL || ov021_FIELDMAP_GetSubscreen == NULL) {
        return 0;
    }
    sub = (struct PokebwFieldSubscreen *)ov021_FIELDMAP_GetSubscreen(fieldMap);
    if (sub == NULL) {
        return 0;
    }
    return (sub->mode == REPORT_SUBSCREEN_MODE || sub->nextMode == REPORT_SUBSCREEN_MODE) ? 1 : 0;
}

void __wrap_ov021_FLDMMDL_BLACT_Init(void *mmdlSys, void *bbdActSys, uint32_t resMax)
{
    if (resMax < BLACT_MIN_RES_MAX) {
        resMax = BLACT_MIN_RES_MAX;
    }
    __real_ov021_FLDMMDL_BLACT_Init(mmdlSys, bbdActSys, resMax);
}

int __wrap_ov021_FIELD_PLAYER_StepFormChange(void *player)
{
    int r = __real_ov021_FIELD_PLAYER_StepFormChange(player);
    if (r == 0 && g_in_report_main && g_force_avatar_ready) {
        return 1;
    }
    return r;
}

int __wrap_ov021_FIELD_PLAYER_CheckAnimePaused(void *player)
{
    int r = __real_ov021_FIELD_PLAYER_CheckAnimePaused(player);
    if (r == 0 && g_in_report_main && g_force_avatar_ready) {
        return 1;
    }
    return r;
}

int __wrap_ov010_REPORT_EVENT_Main(void *w, uint32_t *state)
{
    struct PokebwReportEventWork *rew = (struct PokebwReportEventWork *)w;
    uint32_t st = (state != NULL) ? *state : 0xFFFFFFFFu;
    int res;

    if (rew != NULL && rew->fieldMap != NULL && ov021_FIELDMAP_GetMmdlSys != NULL) {
        if (st == REPORT_STATE_LOCK_PLAYER ||
            st == REPORT_STATE_PRINT_SAVE ||
            st == REPORT_STATE_WAIT_SAVE) {
            void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(rew->fieldMap);
            if (mmdlSys != NULL) {
                pokebw_follower_release_for_save(mmdlSys);
                pokebw_wild_release_for_save(mmdlSys);
            }
        }
    }

    if (w != g_last_work || st != g_last_state) {
        g_last_work = w;
        g_last_state = st;
        g_state_frames = 0u;
        g_force_avatar_ready = 0;
        g_logged_avatar_timeout = 0;
        g_logged_loader_timeout = 0;
        g_logged_bar_timeout = 0;
        g_logged_se_timeout = 0;
    } else {
        g_state_frames++;
    }

    if ((st == REPORT_STATE_WAIT_REQ ||
         st == REPORT_STATE_START_SAVE ||
         st == REPORT_STATE_WAIT_MSG ||
         st == REPORT_STATE_FAILED) &&
        g_state_frames >= 120u) {
        g_force_avatar_ready = 1;
        if (!g_logged_avatar_timeout) {
            g_logged_avatar_timeout = 1;
            fprintf(stderr, "eidos: save_guard: releasing stalled avatar wait in state=%u\n",
                    (unsigned)st);
        }
    }

    if (st == REPORT_STATE_SAVE && g_state_frames == 180u &&
        GFL_USE_IsLoaderBusy != NULL && GFL_USE_IsLoaderBusy() == 1) {
        if (!g_logged_loader_timeout) {
            g_logged_loader_timeout = 1;
            fprintf(stderr, "eidos: save_guard: stopping stalled sound loader in STATE_SAVE\n");
        }
        if (GFL_USE_StopLoaderThread != NULL) {
            GFL_USE_StopLoaderThread();
        }
    }

    if (st == REPORT_STATE_SAVED && g_state_frames >= 150u &&
        rew != NULL && rew->fieldMap != NULL && ov021_FIELDMAP_GetSubscreen != NULL) {
        struct PokebwFieldSubscreen *sub =
            (struct PokebwFieldSubscreen *)ov021_FIELDMAP_GetSubscreen(rew->fieldMap);
        if (sub != NULL && sub->cgear != NULL) {
            uint16_t *bar_lit = (uint16_t *)((uint8_t *)sub->cgear + 0x124u);
            if (*bar_lit < 10u) {
                *bar_lit = 10u;
                if (!g_logged_bar_timeout) {
                    g_logged_bar_timeout = 1;
                    fprintf(stderr, "eidos: save_guard: completing stalled save progress bar\n");
                }
            }
        }
    }

    if (st == REPORT_STATE_WAIT_SE && g_state_frames >= 180u && state != NULL) {
        if (!g_logged_se_timeout) {
            g_logged_se_timeout = 1;
            fprintf(stderr, "eidos: save_guard: skipping stalled saved-SE wait\n");
        }
        *state = REPORT_STATE_WAIT_KTO;
        st = REPORT_STATE_WAIT_KTO;
        g_last_state = st;
        g_state_frames = 0u;
    }

    g_in_report_main = 1;
    res = __real_ov010_REPORT_EVENT_Main(w, state);
    g_in_report_main = 0;

    if (res != REPORT_RESULT_RUNNING) {
        reset_report_watch();
    }
    return res;
}
