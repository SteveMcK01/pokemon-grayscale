/*
 * sdk/pokebw_events.c -- Native Gen 5 Unova Events, Roaming Genie Trigger &
 * Deliveryman Wonder Card Injector for Pokémon Grayscale.
 *
 * Linked into eidos_boot only (CMakeLists.txt).
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pokebw_events.h"
#include "pokebw_gear.h"
#include "pokebw_legendary_events.h"
#include "pokebw_settings_ids.h"

#if defined(__wasm__)
#include "wasm_host.h"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define POKEBW_EVT_WEAK __attribute__((weak))
#else
#define POKEBW_EVT_WEAK
#endif

#define CARD_BYTES           0xCCu
#define ITEM_LIBERTY_PASS    574u
#define ITEM_PP_MAX          53u
#define ITEM_COVER_FOSSIL    572u
#define ITEM_PLUME_FOSSIL    573u

#define SPECIES_TIRTOUGA     564u
#define SPECIES_CARRACOSTA   565u
#define SPECIES_ARCHEN       566u
#define SPECIES_ARCHEOPS     567u

#define POKE_PARAM_SPECIES        0x05u
#define POKE_PARAM_HELD_ITEM      0x06u
#define POKE_PARAM_IS_EGG         0x4Cu
#define POKE_PARAM_SPECIES_EXISTS 0xA9u

#define EVT_BOX_MON_SIZE          0x88u
#define EVT_BOX_MONS_PER_BOX      30u
#define EVT_MAX_BOXES             24u

#define BW_SCRIPT_ARC             0x39u
#define BW_SCRIPT_WIDTH_NONE      0xFFu
#define OP_END                    0x0002u
#define OP_CALL                   0x0004u
#define OP_RET                    0x0005u
#define OP_CMD_END                0x001Du
#define OP_JUMP                   0x001Eu
#define OP_IF_JUMP                0x001Fu
#define OP_IF_CALL                0x0020u
#define OP_CHECK_FLAG             0x0025u
#define OP_ADD_WORK               0x0026u
#define OP_LOAD_WORK_CONST        0x0028u
#define OP_LOAD_WORK_VAL          0x002Au
#define OP_ADD_ITEM               0x00B5u
#define OP_CAN_ADD_ITEM           0x00B7u
#define OP_GET_RANDOM             0x00CBu
#define OP_GET_NATDEX             0x01D1u /* SCRCMD_WORK_CmdGetZukanNationalFlag */
#define FLAG_GAME_CLEAR           0x0962u /* 2402 = SYS_FLAG_GAME_CLEAR */
#define FOSSIL_SE_DECIDE          0x0547u

#define CARD_ID_LIBERTY           0x07FEu /* MYSTERY_GIFT_LIBERTY_PASS_EVENT (2046) */
#define CARD_ID_LIBERTY_LEGACY    1001u   /* Legacy card ID from earlier builds */
#define CARD_ID_KELDEO            1002u
#define CARD_ID_MELOETTA          1003u
#define CARD_ID_GENESECT          1004u
#define EVENT_FLAG_TWIST_COVER_FOSSIL 1005u
#define EVENT_FLAG_TWIST_PLUME_FOSSIL 1006u

/* ABI-matched view of arm9/mystery_data.c struct MysteryData (12 bytes on ILP32). */
struct PokebwMysteryData {
    uint8_t *buffer;
    uint32_t saveType;
    void    *extraSave;
};

/* ABI-matched view of sdk_rtc.h RTCDate (16 bytes). */
struct PokebwRtcDate {
    uint32_t year;
    uint32_t month;
    uint32_t day;
    uint32_t week;
};

/* Version runtime global in sdk/langmap.c (1 = Black, 2 = White). */
extern int g_pm_version POKEBW_EVT_WEAK;

extern void *GAMESYSTEM_GetGameData(const void *gameSystem) POKEBW_EVT_WEAK;
extern void *GAMESYSTEM_GetFieldMap(const void *gameSystem) POKEBW_EVT_WEAK;
extern void *GAME_DATA_GetSaveControl(void *gameData) POKEBW_EVT_WEAK;
extern void *GAME_DATA_GetBoxManager(const void *gd) POKEBW_EVT_WEAK;
extern void *GAME_DATA_GetMyParty(const void *gd) POKEBW_EVT_WEAK;
extern void *GAME_DATA_GetMyItem(const void *gd) POKEBW_EVT_WEAK;
extern void *ZUKAN_SAVE_GetFromGameData(void *gameData) POKEBW_EVT_WEAK;
extern uint32_t ZUKAN_SAVE_IsNationalDexEnabled(void *zukan) POKEBW_EVT_WEAK;
extern uint32_t ZUKAN_SAVE_IsCaught(void *zukan, uint16_t species) POKEBW_EVT_WEAK;

extern uint32_t POKEPARTY_GetCount(const void *party) POKEBW_EVT_WEAK;
extern void    *POKEPARTY_GetMember(void *party, uint32_t pos) POKEBW_EVT_WEAK;
extern uint32_t POKE_TOOL_GetPartyValue(void *pp, uint32_t paramId, uintptr_t arg) POKEBW_EVT_WEAK;
extern uint8_t  BOX_SAVEDATA_GetUsableBoxCount(void *boxMgr) POKEBW_EVT_WEAK;
extern int      BOX_SAVEDATA_CountPokemonInBox(void *boxMgr, uint32_t box) POKEBW_EVT_WEAK;
extern void    *BOX_SAVEDATA_GetBoxPokemon(void *boxMgr, uint32_t box) POKEBW_EVT_WEAK;
extern uint32_t POKE_TOOL_GetBoxValue(void *ppp, uint32_t paramId, uintptr_t arg) POKEBW_EVT_WEAK;

extern uint32_t MYITEM_SAVEDATA_GetItemQuantity(void *bag, uint16_t itemId, uint16_t heapId) POKEBW_EVT_WEAK;
extern uint32_t MYITEM_SAVEDATA_CanAddItem(void *bag, uint16_t itemId, uint16_t quantity, uint16_t heapId) POKEBW_EVT_WEAK;
extern uint32_t MYITEM_SAVEDATA_AddItem(void *bag, uint16_t itemId, uint16_t quantity, uint16_t heapId) POKEBW_EVT_WEAK;

extern uint32_t ZONEDATA_GetPlaceNameId(uint32_t id) POKEBW_EVT_WEAK;
extern uint32_t ARC_TOOL_GetMemberSize(uint32_t archiveID, uint32_t memberIdx) POKEBW_EVT_WEAK;
extern void    *ARC_TOOL_LoadMember(uint32_t archiveID, uint32_t memberIdx, uint16_t heapID) POKEBW_EVT_WEAK;
extern uint32_t GFL_HEAP_Free(void *ptr) POKEBW_EVT_WEAK;

extern void    *GAME_EVENT_Create(void *gameSystem, void *parent,
                                   int (*func)(void *event, int *seq, void *work),
                                   uint32_t workSize) POKEBW_EVT_WEAK;
extern void    *GAME_EVENT_GetWork(void *event) POKEBW_EVT_WEAK;
extern void    *STRBUF_Create(uint32_t capacity, uint32_t heapId) POKEBW_EVT_WEAK;
extern void     STRBUF_Delete(void *strbuf) POKEBW_EVT_WEAK;
extern void     STRBUF_Clear(void *strbuf) POKEBW_EVT_WEAK;
extern void     STRBUF_AppendChar(void *strbuf, uint16_t ch) POKEBW_EVT_WEAK;
extern uint32_t KEY_GetTrg(void) POKEBW_EVT_WEAK;
extern int      TOUCHPANEL_GetTrg(void) POKEBW_EVT_WEAK;
extern void     GFL_USE_PlaySeDefaultVolume(unsigned int se) POKEBW_EVT_WEAK;

extern int      ov010_SCRIPT_SYS_IsZoneScriptId(uint16_t scriptId) POKEBW_EVT_WEAK;
extern uint16_t ov010_SCRIPT_SYS_GetScriptFileId(
    uint32_t zoneId, uint32_t scriptId,
    uint16_t *outFileId, uint16_t *outTextBank, uint16_t *outTextMsgId) POKEBW_EVT_WEAK;
extern void     ov010_FLDMMDL_SysPauseMove(void *mmdlSys) POKEBW_EVT_WEAK;
extern void     ov010_FLDMMDL_SysResumeMove(void *mmdlSys) POKEBW_EVT_WEAK;
extern uint16_t ov010_FLDMMDL_GetDirDisp(void *mmdl) POKEBW_EVT_WEAK;
extern void     ov010_FLDMMDL_SetDirDispCheckPause(void *mmdl, int dir) POKEBW_EVT_WEAK;

extern uint16_t ov021_FIELDMAP_GetZoneId(void *fieldMap) POKEBW_EVT_WEAK;
extern void    *ov021_FIELDMAP_GetMsgBg(void *fieldMap) POKEBW_EVT_WEAK;
extern void    *ov021_FIELDMAP_GetMmdlSys(void *fieldMap) POKEBW_EVT_WEAK;
extern uint16_t ov021_FIELDMAP_GetHeapId(void *fieldMap) POKEBW_EVT_WEAK;
extern void    *ov021_FIELDMAP_GetFieldPlayer(void *fieldMap) POKEBW_EVT_WEAK;
extern void    *ov021_FIELD_PLAYER_GetMmdl(void *player) POKEBW_EVT_WEAK;
extern void    *ov021_FIELD_MSGBG_CreateBottomSysWin(void *msgBg, void *msgData) POKEBW_EVT_WEAK;
extern int      ov021_FIELD_MSGBG_DeleteSysWin(void *sysWin) POKEBW_EVT_WEAK;
extern void     ov021_FIELD_MSGBG_ClearSysWin(void *sysWin) POKEBW_EVT_WEAK;
extern void     ov021_FIELD_MSGBG_SysWinPrintStr(void *sysWin, uint32_t x, uint16_t y, void *str) POKEBW_EVT_WEAK;
extern uint32_t ov021_FIELD_MSGBG_SysWinMain(void *sysWin) POKEBW_EVT_WEAK;
extern void     ov021_FIELD_MSGBG_SysWinDrawCursor(void *sysWin) POKEBW_EVT_WEAK;
extern void    *ov021_FIELD_MSGBG_CreateYesNoMenu(void *msgBg, uint32_t cursorPos) POKEBW_EVT_WEAK;
extern int      ov021_FIELD_MSGBG_YesNoMenuMain(void *menu) POKEBW_EVT_WEAK;
extern int      ov021_FIELD_MSGBG_DeleteMenuFunc(void *menu) POKEBW_EVT_WEAK;

extern void MYSTERY_DATA_Load(struct PokebwMysteryData *data, void *save, int mode, int heapId) POKEBW_EVT_WEAK;
extern int  MYSTERY_DATA_AddCard(struct PokebwMysteryData *data, const void *card) POKEBW_EVT_WEAK;
extern uint32_t MYSTERY_DATA_HasCardSpace(struct PokebwMysteryData *data) POKEBW_EVT_WEAK;
extern int  MYSTERY_DATA_IsEventFlag(struct PokebwMysteryData *data, uint32_t flag) POKEBW_EVT_WEAK;
extern void MYSTERY_DATA_SetEventFlag(struct PokebwMysteryData *data, uint32_t flag) POKEBW_EVT_WEAK;

extern void *MOVE_POKEMON_SAVE_GetBlock(void *saveControl) POKEBW_EVT_WEAK;
extern uint8_t MOVE_POKEMON_SAVE_GetEntryState(void *pSave, uint32_t slot) POKEBW_EVT_WEAK;
extern void ov010_MOVE_POKEMON_SpawnEntry(void *gameData, uint8_t slot) POKEBW_EVT_WEAK;

extern void *GAME_DATA_GetMiscSave(void *gd) POKEBW_EVT_WEAK;
extern void *GAME_DATA_GetMyStatus(void *gd) POKEBW_EVT_WEAK;
extern void  ov010_FIELD_G3D_MAP_StoreBeaconTrainerKey(void *beaconSave, int slot, void *trainerRec) POKEBW_EVT_WEAK;
extern int   ov010_FIELD_G3D_MAP_CheckBeaconTrainerKey(void *beaconSave, int slot, void *trainerRec) POKEBW_EVT_WEAK;

extern void GF_STANDARD_GetCachedDate(struct PokebwRtcDate *date) POKEBW_EVT_WEAK;

extern uint32_t bw_mod_script_operand_width(uint32_t vm, uint32_t opcode) POKEBW_EVT_WEAK;

extern int __real_ov010_SCRCMD_EVENT_MON_FindEventMonInParty(
    void *party, int species, int move, int kind, uint16_t *outIndex);

static int g_cached_postgame = 0;
static int g_genesect_scientist_ready = 0;

static unsigned poll_event_request(void)
{
#if defined(__wasm__)
    return bw_host_event_request_poll();
#else
    return 0u;
#endif
}

static void push_event_result(int event_id, int status)
{
#if defined(__wasm__)
    bw_host_event_request_result(event_id, status);
#else
    (void)event_id;
    (void)status;
#endif
}

static uint16_t rd16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr16_le(uint8_t *p, uint32_t off, uint16_t v)
{
    p[off]     = (uint8_t)(v & 0xFFu);
    p[off + 1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void wr32_le(uint8_t *p, uint32_t off, uint32_t v)
{
    p[off]     = (uint8_t)(v & 0xFFu);
    p[off + 1] = (uint8_t)((v >> 8) & 0xFFu);
    p[off + 2] = (uint8_t)((v >> 16) & 0xFFu);
    p[off + 3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void write_utf16_str(uint8_t *dst, uint32_t max_units, const char *ascii)
{
    uint32_t i = 0;

    if (ascii != NULL) {
        while (ascii[i] != '\0' && i + 1u < max_units) {
            wr16_le(dst, i * 2u, (uint16_t)(uint8_t)ascii[i]);
            i++;
        }
    }
    if (i < max_units) {
        wr16_le(dst, i * 2u, 0xFFFFu);
    }
}

static uint32_t current_pgf_date(void)
{
    struct PokebwRtcDate d;

    if (GF_STANDARD_GetCachedDate != NULL) {
        memset(&d, 0, sizeof(d));
        GF_STANDARD_GetCachedDate(&d);
        if (d.month >= 1u && d.month <= 12u && d.day >= 1u && d.day <= 31u) {
            uint32_t yr = (d.year < 100u) ? (2000u + d.year) : d.year;
            if (yr >= 2000u && yr <= 2099u) {
                return (yr << 16) | (d.month << 8) | d.day;
            }
        }
    }
    return (2026u << 16) | (12u << 8) | 2u;
}

static void init_card_header(uint8_t card[CARD_BYTES], const char *title, uint16_t card_id, uint8_t gift_type)
{
    memset(card, 0, CARD_BYTES);
    write_utf16_str(card + 0x60u, 37u, title);
    wr32_le(card, 0xACu, current_pgf_date());
    wr16_le(card, 0xB0u, card_id);
    card[0xB2u] = 0u;        /* msgIdx = 0 ("Thank you for using Mystery Gift...") */
    card[0xB3u] = gift_type; /* 1 = Pokemon (also GiftMon.formatVersion), 2 = Item */
    card[0xB4u] = 0u;        /* flags: uncollected */
}

static void build_item_card(uint8_t card[CARD_BYTES], uint16_t item_id, const char *title, uint16_t card_id)
{
    init_card_header(card, title, card_id, 2u);
    wr16_le(card, 0x00u, item_id);
}

static void build_pokemon_card(
    uint8_t card[CARD_BYTES],
    uint16_t species,
    uint8_t level,
    uint32_t ot_id,
    const char *ot_name,
    const uint16_t moves[4],
    uint16_t held_item,
    uint16_t ribbons,
    uint16_t met_loc,
    const char *title,
    uint16_t card_id)
{
    int i;

    init_card_header(card, title, card_id, 1u);
    wr32_le(card, 0x00u, ot_id);
    wr32_le(card, 0x04u, 0u);  /* running game's version */
    wr32_le(card, 0x08u, 0u);  /* derive PID from pidType */
    wr16_le(card, 0x0Cu, ribbons);
    wr16_le(card, 0x0Eu, 16u); /* Cherish Ball */
    wr16_le(card, 0x10u, held_item);
    for (i = 0; i < 4; i++) {
        wr16_le(card, 0x12u + (uint32_t)i * 2u, moves[i]);
    }
    wr16_le(card, 0x1Au, species);
    card[0x1Cu] = 0u;     /* form */
    card[0x1Du] = 0u;     /* running language */
    wr16_le(card, 0x1Eu, 0xFFFFu); /* default species name */
    card[0x34u] = 0xFFu;  /* random nature */
    card[0x35u] = 2u;     /* genderless */
    card[0x36u] = 0u;     /* abilitySlot = 0 */
    card[0x37u] = 1u;     /* pidType = 1 (never shiny lock default) */
    wr16_le(card, 0x38u, 0u);      /* eggLocation = 0 (required for SAVE_EVENT_CheckStage) */
    wr16_le(card, 0x3Au, met_loc);
    card[0x3Cu] = 0u;
    for (i = 0; i < 6; i++) {
        card[0x43u + (uint32_t)i] = 0xFFu; /* random 0..31 IVs */
    }
    write_utf16_str(card + 0x4Au, 8u, ot_name);
    card[0x5Au] = 0u;     /* otGender = Male */
    card[0x5Bu] = level;
    card[0x5Cu] = 0u;     /* isEgg = 0 */
}

static int inject_wondercard(void *save, uint16_t card_id, const uint8_t card[CARD_BYTES])
{
    struct PokebwMysteryData md;

    if (save == NULL || MYSTERY_DATA_Load == NULL || MYSTERY_DATA_AddCard == NULL ||
        MYSTERY_DATA_HasCardSpace == NULL || MYSTERY_DATA_IsEventFlag == NULL ||
        MYSTERY_DATA_SetEventFlag == NULL) {
        return POKEBW_EVT_RES_UNAVAILABLE;
    }

    /* mode = 0 binds main save block 0x22 directly without heap/overlay allocs. */
    memset(&md, 0, sizeof(md));
    MYSTERY_DATA_Load(&md, save, 0, 0);
    if (md.buffer == NULL) {
        return POKEBW_EVT_RES_UNAVAILABLE;
    }

    if (MYSTERY_DATA_IsEventFlag(&md, card_id) != 0) {
        return POKEBW_EVT_RES_ALREADY_DONE;
    }
    if (MYSTERY_DATA_HasCardSpace(&md) == 0u) {
        return POKEBW_EVT_RES_ALBUM_FULL;
    }
    if (MYSTERY_DATA_AddCard(&md, card) == 0) {
        return POKEBW_EVT_RES_ALBUM_FULL;
    }
    MYSTERY_DATA_SetEventFlag(&md, card_id);
    pokebw_gear_mark_dirty();
    return POKEBW_EVT_RES_OK;
}

static int compute_postgame(void *gd)
{
    void *zukan;

    if (gd == NULL || ZUKAN_SAVE_GetFromGameData == NULL || ZUKAN_SAVE_IsNationalDexEnabled == NULL) {
        return g_cached_postgame;
    }
    zukan = ZUKAN_SAVE_GetFromGameData(gd);
    g_cached_postgame = (zukan != NULL && ZUKAN_SAVE_IsNationalDexEnabled(zukan) != 0u) ? 1 : 0;
    return g_cached_postgame;
}

int pokebw_events_is_postgame(void)
{
    return g_cached_postgame;
}

int pokebw_events_is_white(void)
{
    return (&g_pm_version != NULL && g_pm_version == 2) ? 1 : 0;
}

uint32_t pokebw_events_get_status_mask(void *gameSystem)
{
    uint32_t mask = 0u;
    void *gd;
    void *save;
    void *zukan;
    struct PokebwMysteryData md;

    if (pokebw_events_is_white()) {
        mask |= POKEBW_EVT_ST_IS_WHITE;
    }
    if (gameSystem == NULL || GAMESYSTEM_GetGameData == NULL) {
        return mask;
    }
    gd = GAMESYSTEM_GetGameData(gameSystem);
    if (gd == NULL) {
        return mask;
    }
    if (compute_postgame(gd)) {
        mask |= POKEBW_EVT_ST_POSTGAME;
    }

    save = (GAME_DATA_GetSaveControl != NULL) ? GAME_DATA_GetSaveControl(gd) : NULL;
    if (save != NULL && MYSTERY_DATA_Load != NULL && MYSTERY_DATA_IsEventFlag != NULL) {
        memset(&md, 0, sizeof(md));
        MYSTERY_DATA_Load(&md, save, 0, 0);
        if (md.buffer != NULL) {
            if (MYSTERY_DATA_IsEventFlag(&md, CARD_ID_LIBERTY) != 0 ||
                MYSTERY_DATA_IsEventFlag(&md, CARD_ID_LIBERTY_LEGACY) != 0) {
                mask |= POKEBW_EVT_ST_LIBERTY_SENT;
            }
            if (MYSTERY_DATA_IsEventFlag(&md, CARD_ID_KELDEO) != 0)   mask |= POKEBW_EVT_ST_KELDEO_SENT;
            if (MYSTERY_DATA_IsEventFlag(&md, CARD_ID_MELOETTA) != 0) mask |= POKEBW_EVT_ST_MELOETTA_SENT;
            if (MYSTERY_DATA_IsEventFlag(&md, CARD_ID_GENESECT) != 0) mask |= POKEBW_EVT_ST_GENESECT_SENT;
        }
    }

    {
        uint32_t opp_slot = pokebw_events_is_white() ? 1u : 0u;
        uint16_t opp_species = pokebw_events_is_white() ? 641u : 642u;
        if (save != NULL && MOVE_POKEMON_SAVE_GetBlock != NULL && MOVE_POKEMON_SAVE_GetEntryState != NULL) {
            void *mp_save = MOVE_POKEMON_SAVE_GetBlock(save);
            if (mp_save != NULL && MOVE_POKEMON_SAVE_GetEntryState(mp_save, opp_slot) == 1u) {
                mask |= POKEBW_EVT_ST_OPP_GENIE_ACTIVE;
            }
        }
        zukan = (ZUKAN_SAVE_GetFromGameData != NULL) ? ZUKAN_SAVE_GetFromGameData(gd) : NULL;
        if (zukan != NULL && ZUKAN_SAVE_IsCaught != NULL && ZUKAN_SAVE_IsCaught(zukan, opp_species) != 0u) {
            mask |= POKEBW_EVT_ST_OPP_GENIE_CAUGHT;
        }
    }
    g_genesect_scientist_ready = pokebw_legendary_should_trigger_genesect_scientist(gd);
    mask |= pokebw_legendary_get_status_bits(gd);
    return mask;
}

void pokebw_events_build_genesect_card(uint8_t card[CARD_BYTES])
{
    static const uint16_t k_moves[4] = { 546u, 393u, 76u, 324u }; /* Techno Blast, Magnet Bomb, SolarBeam, Signal Beam */
    build_pokemon_card(card, 649u, 15u, 0x00002758u, "Plasma", k_moves,
                       0u, 0x0002u, 40006u, "Plasma Genesect!", CARD_ID_GENESECT);
}

static int handle_event_request(void *gd, int evt_id)
{
    uint8_t card[CARD_BYTES];
    void *save;
    int postgame;

    if (gd == NULL || GAME_DATA_GetSaveControl == NULL) {
        return POKEBW_EVT_RES_UNAVAILABLE;
    }
    save = GAME_DATA_GetSaveControl(gd);
    postgame = compute_postgame(gd);

    switch (evt_id) {
    case POKEBW_EVT_LIBERTY_PASS: {
        struct PokebwMysteryData md;
        if (MYSTERY_DATA_Load != NULL && MYSTERY_DATA_IsEventFlag != NULL) {
            memset(&md, 0, sizeof(md));
            MYSTERY_DATA_Load(&md, save, 0, 0);
            if (md.buffer != NULL && MYSTERY_DATA_IsEventFlag(&md, CARD_ID_LIBERTY_LEGACY) != 0) {
                return POKEBW_EVT_RES_ALREADY_DONE;
            }
        }
        build_item_card(card, ITEM_LIBERTY_PASS, "Liberty Pass", CARD_ID_LIBERTY);
        return inject_wondercard(save, CARD_ID_LIBERTY, card);
    }

    case POKEBW_EVT_OPP_GENIE: {
        uint32_t opp_slot;
        uint16_t opp_species;
        void *mp_save;
        void *zukan;

        if (!postgame) {
            return POKEBW_EVT_RES_NEED_POSTGAME;
        }
        if (MOVE_POKEMON_SAVE_GetBlock == NULL || MOVE_POKEMON_SAVE_GetEntryState == NULL ||
            ov010_MOVE_POKEMON_SpawnEntry == NULL) {
            return POKEBW_EVT_RES_UNAVAILABLE;
        }
        opp_slot = pokebw_events_is_white() ? 1u : 0u; /* 1 = Tornadus (641), 0 = Thundurus (642) */
        opp_species = pokebw_events_is_white() ? 641u : 642u;
        zukan = (ZUKAN_SAVE_GetFromGameData != NULL) ? ZUKAN_SAVE_GetFromGameData(gd) : NULL;
        if (zukan != NULL && ZUKAN_SAVE_IsCaught != NULL && ZUKAN_SAVE_IsCaught(zukan, opp_species) != 0u) {
            return POKEBW_EVT_RES_ALREADY_DONE;
        }
        mp_save = MOVE_POKEMON_SAVE_GetBlock(save);
        if (mp_save == NULL) {
            return POKEBW_EVT_RES_UNAVAILABLE;
        }
        if (MOVE_POKEMON_SAVE_GetEntryState(mp_save, opp_slot) == 1u) {
            return POKEBW_EVT_RES_ALREADY_DONE;
        }
        ov010_MOVE_POKEMON_SpawnEntry(gd, (uint8_t)opp_slot);
        pokebw_gear_mark_dirty();
        return POKEBW_EVT_RES_OK;
    }

    case POKEBW_EVT_KELDEO: {
        static const uint16_t k_moves[4] = { 453u, 43u, 24u, 61u }; /* Aqua Jet, Leer, Double Kick, BubbleBeam */
        if (!postgame) {
            return POKEBW_EVT_RES_NEED_POSTGAME;
        }
        build_pokemon_card(card, 647u, 15u, 0x00002050u, "SMR2012", k_moves,
                           ITEM_PP_MAX, 0x0080u, 40001u, "Mythical Keldeo!", CARD_ID_KELDEO);
        return inject_wondercard(save, CARD_ID_KELDEO, card);
    }

    case POKEBW_EVT_MELOETTA: {
        static const uint16_t k_moves[4] = { 496u, 298u, 94u, 370u }; /* Round, Teeter Dance, Psychic, Close Combat */
        if (!postgame) {
            return POKEBW_EVT_RES_NEED_POSTGAME;
        }
        build_pokemon_card(card, 648u, 50u, 0x00000BC5u, "SPR2013", k_moves,
                           ITEM_PP_MAX, 0x0080u, 40001u, "A Melodic Pokemon!", CARD_ID_MELOETTA);
        return inject_wondercard(save, CARD_ID_MELOETTA, card);
    }

    case POKEBW_EVT_GENESECT: {
        if (!postgame) {
            return POKEBW_EVT_RES_NEED_POSTGAME;
        }
        pokebw_events_build_genesect_card(card);
        return inject_wondercard(save, CARD_ID_GENESECT, card);
    }

    default:
        return POKEBW_EVT_RES_UNAVAILABLE;
    }
}

static void ensure_liberty_pass_key(void *gd)
{
    void *bag;
    void *miscSave;
    void *myStatus;

    if (gd == NULL || GAME_DATA_GetMyItem == NULL || MYITEM_SAVEDATA_GetItemQuantity == NULL ||
        GAME_DATA_GetMiscSave == NULL || GAME_DATA_GetMyStatus == NULL ||
        ov010_FIELD_G3D_MAP_CheckBeaconTrainerKey == NULL ||
        ov010_FIELD_G3D_MAP_StoreBeaconTrainerKey == NULL) {
        return;
    }
    bag = GAME_DATA_GetMyItem(gd);
    if (bag == NULL || MYITEM_SAVEDATA_GetItemQuantity(bag, ITEM_LIBERTY_PASS, 4u) == 0u) {
        return;
    }
    miscSave = GAME_DATA_GetMiscSave(gd);
    myStatus = GAME_DATA_GetMyStatus(gd);
    if (miscSave == NULL || myStatus == NULL) {
        return;
    }
    if (ov010_FIELD_G3D_MAP_CheckBeaconTrainerKey(miscSave, 1, myStatus) == 0) {
        ov010_FIELD_G3D_MAP_StoreBeaconTrainerKey(miscSave, 1, myStatus);
        fprintf(stderr, "eidos: events: repaired Liberty Pass BeaconTrainerKey slot 1\n");
    }
}

void pokebw_events_on_field_tick(void *gameSystem, void *fieldMapArg)
{
    void *gd;
    unsigned req;

    (void)fieldMapArg;
    if (gameSystem == NULL || GAMESYSTEM_GetGameData == NULL) {
        return;
    }
    gd = GAMESYSTEM_GetGameData(gameSystem);
    if (gd == NULL) {
        return;
    }
    compute_postgame(gd);
    ensure_liberty_pass_key(gd);
    g_genesect_scientist_ready = pokebw_legendary_should_trigger_genesect_scientist(gd);

    req = poll_event_request();
    if (req != (unsigned)POKEBW_EVT_NONE) {
        int res = handle_event_request(gd, (int)req);
        push_event_result((int)req, res);
    }
}

/*
 * Wraps ov010_SCRCMD_EVENT_MON_FindEventMonInParty so when
 * POKEBW_SET_CATCH_EM_ALL is active, the native Castelia City Studio Zorua
 * event (species 251 / Celebi check, kind 0) and Lostlorn Forest Zoroark boss
 * event (species 244 / Entei check, kind 2) trigger directly without external
 * Gen 4 transfers, while Keldeo (647)/Meloetta (648)/Genesect (649) checks
 * still require their actual event Pokémon in party.
 */
int __wrap_ov010_SCRCMD_EVENT_MON_FindEventMonInParty(
    void *party,
    int species,
    int move,
    int kind,
    uint16_t *outIndex)
{
    int found = __real_ov010_SCRCMD_EVENT_MON_FindEventMonInParty(
        party, species, move, kind, outIndex);

    if (found == 0 && species == 649 && kind == 6 && g_genesect_scientist_ready) {
        if (outIndex != NULL) {
            *outIndex = 0u;
        }
        return 1;
    }

    if (found == 0 && bw_pokebw_setting(POKEBW_SET_CATCH_EM_ALL)) {
        if ((species == 251 && kind == 0) ||
            (species >= 243 && species <= 245 && kind == 2)) {
            if (outIndex != NULL) {
                *outIndex = 0u;
            }
            return 1;
        }
    }
    return found;
}

/* ------------------------------------------------------------------ */
/* Post-National-Dex Twist Mountain Worker Unova Fossil Exchange       */
/* ------------------------------------------------------------------ */

struct PokebwFossilWorkerWork {
    void    *gameSystem;
    void    *fieldMap;
    void    *targetMmdl;
    void    *msgBg;
    void    *sysWin;
    void    *yesNoMenu;
    void    *msgBuf;
    uint16_t heapId;
    uint16_t fossilItem;
    uint16_t partySpecies;
    int      wait;
    int      paused;
};

static int fossil_ui_api_ready(void)
{
    return (GAMESYSTEM_GetGameData != NULL &&
            GAMESYSTEM_GetFieldMap != NULL &&
            GAME_DATA_GetMyParty != NULL &&
            GAME_DATA_GetMyItem != NULL &&
            POKEPARTY_GetCount != NULL &&
            POKEPARTY_GetMember != NULL &&
            POKE_TOOL_GetPartyValue != NULL &&
            MYITEM_SAVEDATA_GetItemQuantity != NULL &&
            MYITEM_SAVEDATA_CanAddItem != NULL &&
            MYITEM_SAVEDATA_AddItem != NULL &&
            ZUKAN_SAVE_GetFromGameData != NULL &&
            ZUKAN_SAVE_IsNationalDexEnabled != NULL &&
            ARC_TOOL_GetMemberSize != NULL &&
            ARC_TOOL_LoadMember != NULL &&
            GFL_HEAP_Free != NULL &&
            GAME_EVENT_Create != NULL &&
            GAME_EVENT_GetWork != NULL &&
            STRBUF_Create != NULL &&
            STRBUF_Delete != NULL &&
            STRBUF_Clear != NULL &&
            STRBUF_AppendChar != NULL &&
            KEY_GetTrg != NULL &&
            GFL_USE_PlaySeDefaultVolume != NULL &&
            ov010_SCRIPT_SYS_IsZoneScriptId != NULL &&
            ov010_SCRIPT_SYS_GetScriptFileId != NULL &&
            ov010_FLDMMDL_SysPauseMove != NULL &&
            ov010_FLDMMDL_SysResumeMove != NULL &&
            ov021_FIELDMAP_GetZoneId != NULL &&
            ov021_FIELDMAP_GetMsgBg != NULL &&
            ov021_FIELDMAP_GetMmdlSys != NULL &&
            ov021_FIELDMAP_GetHeapId != NULL &&
            ov021_FIELD_MSGBG_CreateBottomSysWin != NULL &&
            ov021_FIELD_MSGBG_DeleteSysWin != NULL &&
            ov021_FIELD_MSGBG_ClearSysWin != NULL &&
            ov021_FIELD_MSGBG_SysWinPrintStr != NULL &&
            ov021_FIELD_MSGBG_SysWinMain != NULL &&
            ov021_FIELD_MSGBG_SysWinDrawCursor != NULL &&
            ov021_FIELD_MSGBG_CreateYesNoMenu != NULL &&
            ov021_FIELD_MSGBG_YesNoMenuMain != NULL &&
            ov021_FIELD_MSGBG_DeleteMenuFunc != NULL);
}

static int is_twist_mountain_zone(uint16_t zoneId)
{
    if (ZONEDATA_GetPlaceNameId != NULL) {
        uint32_t twist_place = ZONEDATA_GetPlaceNameId(203u);
        if (twist_place != 0u) {
            return (ZONEDATA_GetPlaceNameId(zoneId) == twist_place) ? 1 : 0;
        }
    }
    return (zoneId >= 198u && zoneId <= 204u) ? 1 : 0;
}

struct PokebwFossilScanResult {
    int     natdex;
    int     gameclear;
    int     rand7;
    int     additem;
    int     insns;
    uint8_t fossilMask;
};

static uint32_t fossil_script_op_width(uint16_t op)
{
    if (bw_mod_script_operand_width != NULL) {
        return bw_mod_script_operand_width(0u, (uint32_t)op);
    }
    switch (op) {
    case 0x0000u: case 0x0001u: case 0x0002u: case 0x0005u:
    case 0x000Bu: case 0x000Cu: case 0x000Du: case 0x000Eu: case 0x000Fu:
    case 0x0014u: case 0x0016u: case 0x0017u: case 0x0018u: case 0x001Du:
    case 0x002Eu: case 0x002Fu: case 0x0030u: case 0x0031u: case 0x0032u:
    case 0x0036u:
        return 0u;
    case 0x0003u: case 0x0006u: case 0x0007u: case 0x0008u: case 0x0009u:
    case 0x000Au: case 0x0010u: case 0x0011u: case 0x0021u:
    case 0x0022u: case 0x0023u: case 0x0024u: case 0x0033u: case 0x0037u:
    case 0x01D1u:
        return 2u;
    case 0x0004u: case 0x0012u: case 0x0013u: case 0x0015u: case 0x0019u:
    case 0x001Au: case 0x001Eu:
    case 0x0025u: case 0x0026u: case 0x0027u: case 0x0028u: case 0x0029u:
    case 0x002Au: case 0x002Bu: case 0x002Cu: case 0x002Du:
    case 0x0034u: case 0x0035u:
    case 0x00B9u: case 0x00BAu: case 0x00CBu:
        return 4u;
    case 0x001Fu: case 0x0020u:
        return 5u;
    case 0x001Bu:
    case 0x00B5u: case 0x00B6u: case 0x00B7u: case 0x00B8u:
        return 6u;
    case 0x001Cu:
        return 10u;
    default:
        return BW_SCRIPT_WIDTH_NONE;
    }
}

static void scan_bytes_fallback(
    const uint8_t *buf, uint32_t sz, uint32_t start, uint32_t max_bytes,
    struct PokebwFossilScanResult *r)
{
    uint32_t off, end;

    if (buf == NULL || r == NULL || start >= sz) {
        return;
    }
    end = start + max_bytes;
    if (end > sz || end < start) {
        end = sz;
    }
    /* Byte-aligned scan: Gen 5 scripts have odd-width instructions (e.g. 7-byte IfJump) */
    for (off = start; off + 2u <= end; off += 1u) {
        uint16_t w = rd16_le(buf + off);
        if (w == OP_GET_NATDEX && off + 4u <= end) {
            uint16_t var = rd16_le(buf + off + 2u);
            if (var >= 0x4000u && var <= 0x801Fu) {
                r->natdex = 1;
            }
        } else if (w == OP_CHECK_FLAG && off + 6u <= end) {
            uint16_t flag = rd16_le(buf + off + 2u);
            uint16_t var = rd16_le(buf + off + 4u);
            if (flag == FLAG_GAME_CLEAR && var >= 0x4000u && var <= 0x801Fu) {
                r->gameclear = 1;
            }
        } else if (w == OP_GET_RANDOM && off + 6u <= end) {
            uint16_t var = rd16_le(buf + off + 2u);
            uint16_t lim = rd16_le(buf + off + 4u);
            if (var >= 0x4000u && var <= 0x801Fu && lim == 7u) {
                r->rand7 = 1;
            }
        } else if ((w == OP_ADD_WORK || w == OP_LOAD_WORK_CONST || w == OP_LOAD_WORK_VAL) &&
                   off + 6u <= end) {
            uint16_t var = rd16_le(buf + off + 2u);
            uint16_t val = rd16_le(buf + off + 4u);
            if (var >= 0x4000u && var <= 0x801Fu && val >= 99u && val <= 105u) {
                r->fossilMask |= (uint8_t)(1u << (val - 99u));
            }
        } else if ((w == OP_ADD_ITEM || w == OP_CAN_ADD_ITEM) && off + 8u <= end) {
            uint16_t val = rd16_le(buf + off + 2u);
            if (val >= 99u && val <= 105u) {
                r->fossilMask |= (uint8_t)(1u << (val - 99u));
                r->additem = 1;
            }
        } else if (w >= 99u && w <= 105u && (off % 2u) == (start % 2u)) {
            r->fossilMask |= (uint8_t)(1u << (w - 99u));
        }
    }
}

static uint32_t next_entry_boundary(const uint8_t *buf, uint32_t sz, uint32_t after_off)
{
    uint32_t best = sz;
    uint32_t p;

    for (p = 0u; p + 4u <= sz && p < 512u; p += 4u) {
        uint16_t tag = rd16_le(buf + p);
        uint32_t rel, start;
        if (tag == 0xFD13u) {
            break;
        }
        rel = rd32_le(buf + p);
        if (rel >= sz) {
            break;
        }
        start = p + 4u + rel;
        if (start > after_off && start < best) {
            best = start;
        }
    }
    return best;
}

static int addr_in_list(uint32_t addr, const uint32_t *arr, int count)
{
    int i;
    for (i = 0; i < count; i++) {
        if (arr[i] == addr) {
            return 1;
        }
    }
    return 0;
}

static void push_cfg_block(
    int64_t targetOff, uint32_t sz,
    uint32_t queue[48], int *qtail,
    const uint32_t visited[64], int vcount)
{
    uint32_t addr;
    if (targetOff < 0 || (uint64_t)targetOff + 2u > (uint64_t)sz || *qtail >= 48) {
        return;
    }
    addr = (uint32_t)targetOff;
    if (addr_in_list(addr, visited, vcount) || addr_in_list(addr, queue, *qtail)) {
        return;
    }
    queue[(*qtail)++] = addr;
}

static int count_bits_u8(uint8_t m)
{
    int n = 0;
    while (m != 0u) {
        n += (int)(m & 1u);
        m >>= 1;
    }
    return n;
}

static int is_twist_mountain_fossil_worker_script(uint16_t zoneId, uint16_t scriptId)
{
    static uint16_t s_last_zone = 0xFFFFu;
    static uint16_t s_last_script = 0xFFFFu;
    static int s_last_res = 0;

    uint16_t fileId = 0u, txtBank = 0u, txtMsg = 0u;
    uint16_t entryIdx;
    uint32_t sz, hdrOff, rel, entryStart;
    uint8_t *buf;
    struct PokebwFossilScanResult res;
    int match = 0;

    if (scriptId < 1u || scriptId >= 3000u || ov010_SCRIPT_SYS_IsZoneScriptId == NULL ||
        ov010_SCRIPT_SYS_IsZoneScriptId(scriptId) == 0 ||
        ov010_SCRIPT_SYS_GetScriptFileId == NULL ||
        ARC_TOOL_GetMemberSize == NULL || ARC_TOOL_LoadMember == NULL ||
        GFL_HEAP_Free == NULL) {
        return 0;
    }
    if (s_last_zone == zoneId && s_last_script == scriptId) {
        return s_last_res;
    }

    entryIdx = ov010_SCRIPT_SYS_GetScriptFileId(
        (uint32_t)zoneId, (uint32_t)scriptId, &fileId, &txtBank, &txtMsg);
    (void)txtBank;
    (void)txtMsg;

    sz = ARC_TOOL_GetMemberSize(BW_SCRIPT_ARC, (uint32_t)fileId);
    if (sz < 8u || sz > 262144u) {
        return 0;
    }
    hdrOff = (uint32_t)entryIdx * 4u;
    if (hdrOff + 4u > sz) {
        return 0;
    }

    buf = (uint8_t *)ARC_TOOL_LoadMember(BW_SCRIPT_ARC, (uint32_t)fileId, 4u);
    if (buf == NULL) {
        return 0;
    }

    memset(&res, 0, sizeof(res));
    rel = rd32_le(buf + hdrOff);
    entryStart = hdrOff + 4u + rel;
    if (entryStart + 2u <= sz && rel < sz) {
        uint32_t queue[48], visited[64];
        int qhead = 0, qtail = 0, vcount = 0;

        queue[qtail++] = entryStart;
        while (qhead < qtail && vcount < 64 && res.insns < 600) {
            uint32_t pc = queue[qhead++];
            int steps;

            if (addr_in_list(pc, visited, vcount)) {
                continue;
            }
            visited[vcount++] = pc;

            for (steps = 0; steps < 256 && pc + 2u <= sz && res.insns < 600; steps++) {
                uint16_t op;
                uint32_t w;

                if (steps > 0 && addr_in_list(pc, visited, vcount)) {
                    break;
                }
                op = rd16_le(buf + pc);
                res.insns++;
                w = fossil_script_op_width(op);
                if (w == BW_SCRIPT_WIDTH_NONE || pc + 2u + w > sz) {
                    uint32_t bound = next_entry_boundary(buf, sz, pc);
                    uint32_t span = (bound > pc) ? (bound - pc) : 0u;
                    if (span > 256u) span = 256u;
                    scan_bytes_fallback(buf, sz, pc, span, &res);
                    break;
                }

                if (op == OP_GET_NATDEX) {
                    res.natdex = 1;
                } else if (op == OP_CHECK_FLAG && w == 4u) {
                    if (rd16_le(buf + pc + 2u) == FLAG_GAME_CLEAR) {
                        res.gameclear = 1;
                    }
                } else if (op == OP_GET_RANDOM && w == 4u) {
                    if (rd16_le(buf + pc + 4u) == 7u) {
                        res.rand7 = 1;
                    }
                } else if ((op == OP_ADD_WORK || op == OP_LOAD_WORK_CONST || op == OP_LOAD_WORK_VAL) &&
                           w == 4u) {
                    uint16_t v = rd16_le(buf + pc + 4u);
                    if (v >= 99u && v <= 105u) {
                        res.fossilMask |= (uint8_t)(1u << (v - 99u));
                    }
                } else if ((op == OP_ADD_ITEM || op == OP_CAN_ADD_ITEM) && w == 6u) {
                    uint16_t v = rd16_le(buf + pc + 2u);
                    res.additem = 1;
                    if (v >= 99u && v <= 105u) {
                        res.fossilMask |= (uint8_t)(1u << (v - 99u));
                    }
                } else if (op == OP_CALL && w == 4u) {
                    int32_t jmpRel = (int32_t)rd32_le(buf + pc + 2u);
                    push_cfg_block((int64_t)pc + 6 + (int64_t)jmpRel, sz, queue, &qtail, visited, vcount);
                } else if (op == OP_JUMP && w == 4u) {
                    int32_t jmpRel = (int32_t)rd32_le(buf + pc + 2u);
                    push_cfg_block((int64_t)pc + 6 + (int64_t)jmpRel, sz, queue, &qtail, visited, vcount);
                    break;
                } else if ((op == OP_IF_JUMP || op == OP_IF_CALL) && w == 5u) {
                    int32_t jmpRel = (int32_t)rd32_le(buf + pc + 3u);
                    push_cfg_block((int64_t)pc + 7 + (int64_t)jmpRel, sz, queue, &qtail, visited, vcount);
                } else if (op == OP_END || op == OP_RET || op == OP_CMD_END) {
                    break;
                }

                pc += 2u + w;
            }
        }

        match = (res.natdex != 0 ||
                 count_bits_u8(res.fossilMask) >= 3 ||
                 (res.rand7 != 0 && (res.fossilMask != 0u || res.gameclear != 0 || res.additem != 0)) ||
                 (res.gameclear != 0 && res.fossilMask != 0u)) ? 1 : 0;
    }

    (void)GFL_HEAP_Free(buf);

    if (s_last_zone != zoneId || s_last_script != scriptId) {
        fprintf(stderr,
                "eidos: events: Twist Mt zone=%u script=%u file=%u entry=%u insns=%d natdex=%d gc=%d rand7=%d additem=%d fmask=0x%02X -> %s\n",
                (unsigned)zoneId, (unsigned)scriptId, (unsigned)fileId, (unsigned)entryIdx,
                res.insns, res.natdex, res.gameclear, res.rand7, res.additem,
                (unsigned)res.fossilMask, match ? "FOSSIL_WORKER" : "normal");
    }
    s_last_zone = zoneId;
    s_last_script = scriptId;
    s_last_res = match;
    return match;
}

static int is_mystery_flag_set(void *gd, uint16_t flag_id)
{
    void *save;
    struct PokebwMysteryData md;

    if (gd == NULL || GAME_DATA_GetSaveControl == NULL ||
        MYSTERY_DATA_Load == NULL || MYSTERY_DATA_IsEventFlag == NULL) {
        return 0;
    }
    save = GAME_DATA_GetSaveControl(gd);
    if (save == NULL) {
        return 0;
    }
    memset(&md, 0, sizeof(md));
    MYSTERY_DATA_Load(&md, save, 0, 0);
    if (md.buffer == NULL) {
        return 0;
    }
    return MYSTERY_DATA_IsEventFlag(&md, flag_id) != 0 ? 1 : 0;
}

static void set_mystery_flag(void *gd, uint16_t flag_id)
{
    void *save;
    struct PokebwMysteryData md;

    if (gd == NULL || GAME_DATA_GetSaveControl == NULL ||
        MYSTERY_DATA_Load == NULL || MYSTERY_DATA_SetEventFlag == NULL) {
        return;
    }
    save = GAME_DATA_GetSaveControl(gd);
    if (save == NULL) {
        return;
    }
    memset(&md, 0, sizeof(md));
    MYSTERY_DATA_Load(&md, save, 0, 0);
    if (md.buffer == NULL) {
        return;
    }
    MYSTERY_DATA_SetEventFlag(&md, flag_id);
}

static int pick_missing_unova_fossil(
    void *gd, uint16_t heapId, uint16_t *outFossilItem, uint16_t *outPartySpecies)
{
    void *party;
    void *bag;
    void *boxMgr;
    uint32_t count, i;
    int has_carracosta = 0, has_archeops = 0;
    int owns_tirtouga_line = 0, owns_archen_line = 0;
    int holds_cover = 0, holds_plume = 0;

    if (gd == NULL || GAME_DATA_GetMyParty == NULL || GAME_DATA_GetMyItem == NULL ||
        POKEPARTY_GetCount == NULL || POKEPARTY_GetMember == NULL ||
        POKE_TOOL_GetPartyValue == NULL || MYITEM_SAVEDATA_GetItemQuantity == NULL) {
        return 0;
    }
    party = GAME_DATA_GetMyParty(gd);
    bag = GAME_DATA_GetMyItem(gd);
    if (party == NULL || bag == NULL) {
        return 0;
    }

    count = POKEPARTY_GetCount(party);
    if (count > 6u) count = 6u;
    for (i = 0u; i < count; i++) {
        void *mon = POKEPARTY_GetMember(party, i);
        uint32_t sp, held;
        if (mon == NULL || POKE_TOOL_GetPartyValue(mon, POKE_PARAM_IS_EGG, 0u) != 0u) {
            continue;
        }
        sp = POKE_TOOL_GetPartyValue(mon, POKE_PARAM_SPECIES, 0u);
        held = POKE_TOOL_GetPartyValue(mon, POKE_PARAM_HELD_ITEM, 0u);
        if (sp == SPECIES_TIRTOUGA || sp == SPECIES_CARRACOSTA) owns_tirtouga_line = 1;
        if (sp == SPECIES_ARCHEN || sp == SPECIES_ARCHEOPS) owns_archen_line = 1;
        if (sp == SPECIES_CARRACOSTA) has_carracosta = 1;
        if (sp == SPECIES_ARCHEOPS) has_archeops = 1;
        if (held == ITEM_COVER_FOSSIL) holds_cover = 1;
        if (held == ITEM_PLUME_FOSSIL) holds_plume = 1;
    }

    boxMgr = (GAME_DATA_GetBoxManager != NULL) ? GAME_DATA_GetBoxManager(gd) : NULL;
    if (boxMgr != NULL && BOX_SAVEDATA_GetBoxPokemon != NULL &&
        POKE_TOOL_GetBoxValue != NULL) {
        uint32_t usable = (BOX_SAVEDATA_GetUsableBoxCount != NULL)
                              ? (uint32_t)BOX_SAVEDATA_GetUsableBoxCount(boxMgr)
                              : EVT_MAX_BOXES;
        uint32_t b;
        if (usable == 0u || usable > EVT_MAX_BOXES) {
            usable = EVT_MAX_BOXES;
        }
        for (b = 0u; b < usable; b++) {
            const uint8_t *boxMons;
            uint32_t s;
            if (BOX_SAVEDATA_CountPokemonInBox != NULL &&
                BOX_SAVEDATA_CountPokemonInBox(boxMgr, b) <= 0) {
                continue;
            }
            boxMons = (const uint8_t *)BOX_SAVEDATA_GetBoxPokemon(boxMgr, b);
            if (boxMons == NULL) {
                continue;
            }
            for (s = 0u; s < EVT_BOX_MONS_PER_BOX; s++) {
                void *mon = (void *)(boxMons + s * EVT_BOX_MON_SIZE);
                uint32_t sp, held;
                if (POKE_TOOL_GetBoxValue(mon, POKE_PARAM_SPECIES_EXISTS, 0u) == 0u ||
                    POKE_TOOL_GetBoxValue(mon, POKE_PARAM_IS_EGG, 0u) != 0u) {
                    continue;
                }
                sp = POKE_TOOL_GetBoxValue(mon, POKE_PARAM_SPECIES, 0u);
                held = POKE_TOOL_GetBoxValue(mon, POKE_PARAM_HELD_ITEM, 0u);
                if (sp == SPECIES_TIRTOUGA || sp == SPECIES_CARRACOSTA) owns_tirtouga_line = 1;
                if (sp == SPECIES_ARCHEN || sp == SPECIES_ARCHEOPS) owns_archen_line = 1;
                if (held == ITEM_COVER_FOSSIL) holds_cover = 1;
                if (held == ITEM_PLUME_FOSSIL) holds_plume = 1;
            }
        }
    }

    /* Player raised Cover Fossil -> Carracosta: offer Plume Fossil if not already claimed/owned */
    if (has_carracosta &&
        !is_mystery_flag_set(gd, EVENT_FLAG_TWIST_PLUME_FOSSIL) &&
        !holds_plume &&
        MYITEM_SAVEDATA_GetItemQuantity(bag, ITEM_PLUME_FOSSIL, heapId) == 0u &&
        !owns_archen_line) {
        if (outFossilItem != NULL) *outFossilItem = ITEM_PLUME_FOSSIL;
        if (outPartySpecies != NULL) *outPartySpecies = SPECIES_CARRACOSTA;
        return 1;
    }

    /* Player raised Plume Fossil -> Archeops: offer Cover Fossil if not already claimed/owned */
    if (has_archeops &&
        !is_mystery_flag_set(gd, EVENT_FLAG_TWIST_COVER_FOSSIL) &&
        !holds_cover &&
        MYITEM_SAVEDATA_GetItemQuantity(bag, ITEM_COVER_FOSSIL, heapId) == 0u &&
        !owns_tirtouga_line) {
        if (outFossilItem != NULL) *outFossilItem = ITEM_COVER_FOSSIL;
        if (outPartySpecies != NULL) *outPartySpecies = SPECIES_ARCHEOPS;
        return 1;
    }

    return 0;
}

static const char *fossil_item_name(uint16_t itemId)
{
    return (itemId == ITEM_COVER_FOSSIL) ? "Cover Fossil" : "Plume Fossil";
}

static const char *fossil_party_name(uint16_t species)
{
    return (species == SPECIES_ARCHEOPS) ? "Archeops" : "Carracosta";
}

static void evt_strbuf_set_ascii(void *strbuf, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    if (strbuf == NULL || STRBUF_Clear == NULL || STRBUF_AppendChar == NULL) {
        return;
    }
    STRBUF_Clear(strbuf);
    if (p == NULL) return;
    while (*p != '\0') {
        STRBUF_AppendChar(strbuf, (*p == '\n') ? 0xFFFEu : (uint16_t)(*p));
        p++;
    }
}

static int fossil_worker_event_main(void *event, int *seq, void *workPtr)
{
    struct PokebwFossilWorkerWork *w = (struct PokebwFossilWorkerWork *)workPtr;
    (void)event;

    if (w == NULL) {
        return 1;
    }

    switch (*seq) {
    case 0: {
        void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
        char line[128];

        if (mmdlSys != NULL) {
            ov010_FLDMMDL_SysPauseMove(mmdlSys);
            w->paused = 1;
        }
        if (w->targetMmdl != NULL && ov021_FIELDMAP_GetFieldPlayer != NULL &&
            ov021_FIELD_PLAYER_GetMmdl != NULL && ov010_FLDMMDL_GetDirDisp != NULL &&
            ov010_FLDMMDL_SetDirDispCheckPause != NULL) {
            void *player = ov021_FIELDMAP_GetFieldPlayer(w->fieldMap);
            void *pmmdl = (player != NULL) ? ov021_FIELD_PLAYER_GetMmdl(player) : NULL;
            if (pmmdl != NULL) {
                uint16_t pdir = ov010_FLDMMDL_GetDirDisp(pmmdl);
                ov010_FLDMMDL_SetDirDispCheckPause(w->targetMmdl, (int)(pdir ^ 1u));
            }
        }
        GFL_USE_PlaySeDefaultVolume(FOSSIL_SE_DECIDE);

        w->msgBg = ov021_FIELDMAP_GetMsgBg(w->fieldMap);
        if (w->msgBg == NULL) {
            *seq = 8;
            break;
        }
        w->msgBuf = STRBUF_Create(0x100u, w->heapId);
        w->sysWin = ov021_FIELD_MSGBG_CreateBottomSysWin(w->msgBg, NULL);
        if (w->msgBuf == NULL || w->sysWin == NULL) {
            *seq = 8;
            break;
        }
        snprintf(line, sizeof(line),
                 "Whoa! That's a %s!\nYou really raised that Fossil!",
                 fossil_party_name(w->partySpecies));
        evt_strbuf_set_ascii(w->msgBuf, line);
        ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
        *seq = 1;
        break;
    }
    case 1:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 8;
            *seq = 2;
        }
        break;
    case 2: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            char line[128];
            GFL_USE_PlaySeDefaultVolume(FOSSIL_SE_DECIDE);
            ov021_FIELD_MSGBG_ClearSysWin(w->sysWin);
            snprintf(line, sizeof(line),
                     "I dug up a rare %s!\nWould you like to have it?",
                     fossil_item_name(w->fossilItem));
            evt_strbuf_set_ascii(w->msgBuf, line);
            ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
            *seq = 3;
        }
        break;
    }
    case 3:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 6;
            *seq = 4;
        }
        break;
    case 4:
        if (w->wait > 0) {
            w->wait--;
            break;
        }
        w->yesNoMenu = ov021_FIELD_MSGBG_CreateYesNoMenu(w->msgBg, 0u);
        if (w->yesNoMenu == NULL) {
            *seq = 8;
            break;
        }
        *seq = 5;
        break;
    case 5: {
        int ans = ov021_FIELD_MSGBG_YesNoMenuMain(w->yesNoMenu);
        if (ans == 0) {
            void *gd = GAMESYSTEM_GetGameData(w->gameSystem);
            void *bag = (gd != NULL) ? GAME_DATA_GetMyItem(gd) : NULL;
            char line[128];

            ov021_FIELD_MSGBG_DeleteMenuFunc(w->yesNoMenu);
            w->yesNoMenu = NULL;
            ov021_FIELD_MSGBG_ClearSysWin(w->sysWin);

            if (bag != NULL &&
                MYITEM_SAVEDATA_CanAddItem(bag, w->fossilItem, 1u, w->heapId) != 0u &&
                MYITEM_SAVEDATA_AddItem(bag, w->fossilItem, 1u, w->heapId) != 0u) {
                set_mystery_flag(
                    gd, (w->fossilItem == ITEM_COVER_FOSSIL)
                            ? EVENT_FLAG_TWIST_COVER_FOSSIL
                            : EVENT_FLAG_TWIST_PLUME_FOSSIL);
                pokebw_gear_mark_dirty();
                GFL_USE_PlaySeDefaultVolume(FOSSIL_SE_DECIDE);
                snprintf(line, sizeof(line),
                         "You received the %s!\nTake it to the Nacrene Museum!",
                         fossil_item_name(w->fossilItem));
            } else {
                snprintf(line, sizeof(line),
                         "Oh, your Bag is full!\nCome back once you make room.");
            }
            evt_strbuf_set_ascii(w->msgBuf, line);
            ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
            *seq = 6;
        } else if (ans != 2) {
            char line[128];
            ov021_FIELD_MSGBG_DeleteMenuFunc(w->yesNoMenu);
            w->yesNoMenu = NULL;
            ov021_FIELD_MSGBG_ClearSysWin(w->sysWin);
            snprintf(line, sizeof(line),
                     "No problem! Talk to me anytime\nif you change your mind.");
            evt_strbuf_set_ascii(w->msgBuf, line);
            ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
            *seq = 6;
        }
        break;
    }
    case 6:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 10;
            *seq = 7;
        }
        break;
    case 7: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            GFL_USE_PlaySeDefaultVolume(FOSSIL_SE_DECIDE);
            *seq = 8;
        }
        break;
    }
    case 8:
    default: {
        if (w->yesNoMenu != NULL) {
            ov021_FIELD_MSGBG_DeleteMenuFunc(w->yesNoMenu);
            w->yesNoMenu = NULL;
        }
        if (w->sysWin != NULL) {
            ov021_FIELD_MSGBG_DeleteSysWin(w->sysWin);
            w->sysWin = NULL;
        }
        if (w->msgBuf != NULL) {
            STRBUF_Delete(w->msgBuf);
            w->msgBuf = NULL;
        }
        if (w->paused && w->fieldMap != NULL) {
            void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
            if (mmdlSys != NULL) {
                ov010_FLDMMDL_SysResumeMove(mmdlSys);
            }
            w->paused = 0;
        }
        return 1;
    }
    }
    return 0;
}

void *pokebw_events_try_fossil_worker(
    void *fieldSys, uint16_t scriptId, void *target, int reserved)
{
    void *gd;
    void *fm;
    uint16_t zoneId, heapId, fossilItem = 0u, partySpecies = 0u;
    void *ev;

    (void)reserved;
    if (fieldSys == NULL || target == NULL ||
        GAMESYSTEM_GetGameData == NULL || GAMESYSTEM_GetFieldMap == NULL ||
        ov021_FIELDMAP_GetZoneId == NULL) {
        return NULL;
    }

    gd = GAMESYSTEM_GetGameData(fieldSys);
    fm = GAMESYSTEM_GetFieldMap(fieldSys);
    if (gd == NULL || fm == NULL) {
        return NULL;
    }

    zoneId = ov021_FIELDMAP_GetZoneId(fm);
    if (!is_twist_mountain_zone(zoneId)) {
        return NULL;
    }
    if (!fossil_ui_api_ready()) {
        fprintf(stderr, "eidos: events: Twist Mt zone=%u script=%u blocked: fossil_ui_api_ready=0\n",
                (unsigned)zoneId, (unsigned)scriptId);
        return NULL;
    }

    /* National Dex must be unlocked before the worker offers the Unova counterpart fossil */
    if (compute_postgame(gd) == 0) {
        fprintf(stderr, "eidos: events: Twist Mt zone=%u script=%u blocked: National Dex not unlocked\n",
                (unsigned)zoneId, (unsigned)scriptId);
        return NULL;
    }

    if (!is_twist_mountain_fossil_worker_script(zoneId, scriptId)) {
        return NULL;
    }

    heapId = ov021_FIELDMAP_GetHeapId(fm);
    if (!pick_missing_unova_fossil(gd, heapId, &fossilItem, &partySpecies)) {
        fprintf(stderr, "eidos: events: Twist Mt fossil worker matched (zone=%u script=%u) but no missing Unova fossil eligible\n",
                (unsigned)zoneId, (unsigned)scriptId);
        return NULL;
    }
    fprintf(stderr, "eidos: events: Twist Mt fossil worker offering item=%u for partySpecies=%u (zone=%u script=%u)\n",
            (unsigned)fossilItem, (unsigned)partySpecies, (unsigned)zoneId, (unsigned)scriptId);

    ev = GAME_EVENT_Create(
        fieldSys, NULL, fossil_worker_event_main,
        (uint32_t)sizeof(struct PokebwFossilWorkerWork));
    if (ev != NULL) {
        struct PokebwFossilWorkerWork *w =
            (struct PokebwFossilWorkerWork *)GAME_EVENT_GetWork(ev);
        if (w != NULL) {
            w->gameSystem = fieldSys;
            w->fieldMap = fm;
            w->targetMmdl = target;
            w->heapId = heapId;
            w->fossilItem = fossilItem;
            w->partySpecies = partySpecies;
        }
    }
    return ev;
}
