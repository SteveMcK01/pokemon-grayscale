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
#define OP_GET_NATDEX             0x01D1u /* SCRCMD_WORK_CmdGetZukanNationalFlag */
#define FOSSIL_SE_DECIDE          0x0547u

#define CARD_ID_LIBERTY           1001u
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
extern void     GFL_HEAP_Free(void *ptr) POKEBW_EVT_WEAK;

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

extern void GF_STANDARD_GetCachedDate(struct PokebwRtcDate *date) POKEBW_EVT_WEAK;

extern int __real_ov010_SCRCMD_EVENT_MON_FindEventMonInParty(
    void *party, int species, int move, int kind, uint16_t *outIndex);

static int g_cached_postgame = 0;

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
            if (MYSTERY_DATA_IsEventFlag(&md, CARD_ID_LIBERTY) != 0)  mask |= POKEBW_EVT_ST_LIBERTY_SENT;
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
    return mask;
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
    case POKEBW_EVT_LIBERTY_PASS:
        build_item_card(card, ITEM_LIBERTY_PASS, "Liberty Pass", CARD_ID_LIBERTY);
        return inject_wondercard(save, CARD_ID_LIBERTY, card);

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
        static const uint16_t k_moves[4] = { 546u, 393u, 76u, 324u }; /* Techno Blast, Magnet Bomb, SolarBeam, Signal Beam */
        if (!postgame) {
            return POKEBW_EVT_RES_NEED_POSTGAME;
        }
        build_pokemon_card(card, 649u, 15u, 0x00002758u, "Plasma", k_moves,
                           0u, 0x0002u, 40006u, "Plasma Genesect!", CARD_ID_GENESECT);
        return inject_wondercard(save, CARD_ID_GENESECT, card);
    }

    default:
        return POKEBW_EVT_RES_UNAVAILABLE;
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

    if (found == 0 && bw_pokebw_setting(POKEBW_SET_CATCH_EM_ALL)) {
        if ((species == 251 && kind == 0) || (species == 244 && kind == 2)) {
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
    if (zoneId < 198u || zoneId > 204u) {
        return 0;
    }
    if (ZONEDATA_GetPlaceNameId != NULL) {
        uint32_t twist_place = ZONEDATA_GetPlaceNameId(203u);
        if (twist_place != 0u && ZONEDATA_GetPlaceNameId(zoneId) != twist_place) {
            return 0;
        }
    }
    return 1;
}

static void scan_script_region_for_fossil_worker(
    const uint8_t *buf, uint32_t size, uint32_t start, uint32_t end,
    int *out_natdex, uint8_t *out_fossil_mask)
{
    uint32_t off;

    if (buf == NULL || start >= end || start >= size) {
        return;
    }
    if (end > size) {
        end = size;
    }
    for (off = start; off + 2u <= end; off += 2u) {
        uint16_t w = rd16_le(buf + off);
        if (w == OP_GET_NATDEX && off + 4u <= end) {
            uint16_t arg = rd16_le(buf + off + 2u);
            if (arg >= 0x4000u && arg <= 0x801Fu) {
                *out_natdex = 1;
            }
        }
        if (w >= 99u && w <= 105u) {
            *out_fossil_mask |= (uint8_t)(1u << (w - 99u));
        }
    }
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
    uint32_t sz, hdrOff, rel, entryStart, entryEnd, hdrLimit;
    uint8_t *buf;
    int natdex = 0, match = 0;
    uint8_t fossilMask = 0u;
    uint32_t scanEnd, p;
    int subVisits = 0;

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

    rel = rd32_le(buf + hdrOff);
    entryStart = hdrOff + 4u + rel;
    if (entryStart + 2u <= sz && rel < sz) {
        entryEnd = sz;
        hdrLimit = entryStart;
        if (hdrLimit > 512u) {
            hdrLimit = 512u;
        }
        for (p = 0u; p + 4u <= hdrLimit; p += 4u) {
            uint16_t tag = rd16_le(buf + p);
            uint32_t candRel, candStart;
            if (tag == 0xFD13u) {
                break;
            }
            candRel = rd32_le(buf + p);
            if (candRel >= sz) {
                break;
            }
            candStart = p + 4u + candRel;
            if (candStart > entryStart && candStart < entryEnd) {
                entryEnd = candStart;
            }
        }
        scanEnd = entryEnd;
        if (scanEnd > entryStart + 2048u) {
            scanEnd = entryStart + 2048u;
        }
        scan_script_region_for_fossil_worker(
            buf, sz, entryStart, scanEnd, &natdex, &fossilMask);

        /* Follow direct Call (0x0004) / Jump (0x001E) targets in case worker calls a helper */
        for (p = entryStart; p + 6u <= scanEnd && subVisits < 8; p += 2u) {
            uint16_t op = rd16_le(buf + p);
            if ((op == 0x0004u || op == 0x001Eu) && p + 6u <= sz) {
                int32_t jmpRel = (int32_t)rd32_le(buf + p + 2u);
                int64_t targetOff = (int64_t)p + 6 + (int64_t)jmpRel;
                if (targetOff >= 0 && (uint64_t)targetOff + 4u <= (uint64_t)sz) {
                    uint32_t ts = (uint32_t)targetOff;
                    uint32_t te = ts + 512u;
                    if (te > sz) te = sz;
                    scan_script_region_for_fossil_worker(
                        buf, sz, ts, te, &natdex, &fossilMask);
                    subVisits++;
                }
            }
        }
        match = (natdex != 0 || count_bits_u8(fossilMask) >= 3) ? 1 : 0;
    }

    GFL_HEAP_Free(buf);

    if (s_last_zone != zoneId || s_last_script != scriptId) {
        fprintf(stderr,
                "eidos: events: Twist Mt zone=%u script=%u file=%u entry=%u natdex=%d fmask=0x%02X -> %s\n",
                (unsigned)zoneId, (unsigned)scriptId, (unsigned)fileId, (unsigned)entryIdx,
                natdex, (unsigned)fossilMask, match ? "FOSSIL_WORKER" : "normal");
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
        bw_pokebw_setting(POKEBW_SET_CATCH_EM_ALL) == 0 ||
        !fossil_ui_api_ready()) {
        return NULL;
    }

    gd = GAMESYSTEM_GetGameData(fieldSys);
    fm = GAMESYSTEM_GetFieldMap(fieldSys);
    if (gd == NULL || fm == NULL) {
        return NULL;
    }

    /* National Dex must be unlocked before the worker offers the Unova counterpart fossil */
    if (compute_postgame(gd) == 0) {
        return NULL;
    }

    zoneId = ov021_FIELDMAP_GetZoneId(fm);
    if (!is_twist_mountain_zone(zoneId) ||
        !is_twist_mountain_fossil_worker_script(zoneId, scriptId)) {
        return NULL;
    }

    heapId = ov021_FIELDMAP_GetHeapId(fm);
    if (!pick_missing_unova_fossil(gd, heapId, &fossilItem, &partySpecies)) {
        return NULL;
    }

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
