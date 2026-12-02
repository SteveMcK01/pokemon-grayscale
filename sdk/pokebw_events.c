/*
 * sdk/pokebw_events.c -- Native Gen 5 Unova Events, Roaming Genie Trigger &
 * Deliveryman Wonder Card Injector for Pokémon Grayscale.
 *
 * Linked into eidos_boot only (CMakeLists.txt).
 */

#include <stddef.h>
#include <stdint.h>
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

#define CARD_BYTES        0xCCu
#define ITEM_LIBERTY_PASS 574u
#define ITEM_PP_MAX       53u

#define CARD_ID_LIBERTY   1001u
#define CARD_ID_KELDEO    1002u
#define CARD_ID_MELOETTA  1003u
#define CARD_ID_GENESECT  1004u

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
extern void *GAME_DATA_GetSaveControl(void *gameData) POKEBW_EVT_WEAK;
extern void *ZUKAN_SAVE_GetFromGameData(void *gameData) POKEBW_EVT_WEAK;
extern uint32_t ZUKAN_SAVE_IsNationalDexEnabled(void *zukan) POKEBW_EVT_WEAK;
extern uint32_t ZUKAN_SAVE_IsCaught(void *zukan, uint16_t species) POKEBW_EVT_WEAK;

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
