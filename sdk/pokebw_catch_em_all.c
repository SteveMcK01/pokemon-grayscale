/*
 * sdk/pokebw_catch_em_all.c -- Phase 1.4: Gotta Catch 'Em All! Mode (Gen 5 Only).
 *
 * Wraps ov010_FIELD_ENCOUNT_ST_LoadEncountData via -Wl,--wrap so when
 * POKEBW_SET_CATCH_EM_ALL is enabled:
 *   - Strictly affects Gen 5 / Unova species (#494-#649) without injecting
 *     Gens 1-4 National Dex Pokémon.
 *   - Merges Pokémon Black & White version exclusives and Relic Castle fossils
 *     (Tirtouga & Archen) across natural Unova habitats; Elemental Monkeys
 *     stay in vanilla rustling grass.
 *   - After beating the Elite Four (postgame unlocked), unlocks Unova starters
 *     in Eastern Unova biomes (Snivy: Route 12 & Abundant Shrine; Tepig:
 *     Route 15 & Challenger's Cave; Oshawott: Route 13 & Undella Bay) and
 *     spawns the opposite cover legendary (Reshiram in White / Zekrom in
 *     Black) at Dragonspiral Tower.
 *
 * Only modifies already-populated encounter slots (preserving level ranges
 * and leaving empty encounter tables untouched).
 * Linked into eidos_boot only (CMakeLists.txt).
 */

#include <stddef.h>
#include <stdint.h>

#include "pokebw_events.h"
#include "pokebw_gear.h"
#include "pokebw_settings_ids.h"

/* Matches EncountSlot & EncountData in aletheia/src/game/ov021/field_encount_types.h. */
struct PokebwEncountSlot {
    uint16_t species : 11;
    uint16_t form : 5;
    uint8_t  minLevel;
    uint8_t  maxLevel;
};

struct PokebwEncountData {
    uint8_t                  rate[7];        /* 0x00: 0 grass, 1 dark, 2 spot, 3 surf, 4 ripple, 5 fish, 6 fish-spot */
    uint8_t                  flags;          /* 0x07 */
    struct PokebwEncountSlot ground[3][12];  /* 0x08 */
    struct PokebwEncountSlot water[2][5];    /* 0x98 */
    struct PokebwEncountSlot fishing[2][5];  /* 0xC0 */
};

typedef char pokebw_encount_slot_size_check[
    sizeof(struct PokebwEncountSlot) == 4u ? 1 : -1];
typedef char pokebw_encount_ground_off_check[
    offsetof(struct PokebwEncountData, ground) == 0x08u ? 1 : -1];
typedef char pokebw_encount_water_off_check[
    offsetof(struct PokebwEncountData, water) == 0x98u ? 1 : -1];
typedef char pokebw_encount_fishing_off_check[
    offsetof(struct PokebwEncountData, fishing) == 0xC0u ? 1 : -1];
typedef char pokebw_encount_data_size_check[
    sizeof(struct PokebwEncountData) == 0xE8u ? 1 : -1];

int __real_ov010_FIELD_ENCOUNT_ST_LoadEncountData(
    struct PokebwEncountData *row,
    void *arc,
    uint32_t zoneId,
    int seasonIndex);

static void set_slot(struct PokebwEncountSlot *s, uint16_t species)
{
    if (s == NULL || s->species == 0 || s->minLevel == 0) {
        return;
    }
    s->species = species;
    s->form = 0;
}

static void pokebw_apply_catch_em_all(struct PokebwEncountData *row, uint32_t zoneId)
{
    int postgame = pokebw_events_is_postgame();

    switch (zoneId) {
    case 154: /* Pinwheel Forest (outside & inside) */
    case 155:
        set_slot(&row->ground[0][4], 546);  /* Cottonee (Black exclusive) */
        set_slot(&row->ground[0][5], 548);  /* Petilil (White exclusive) */
        set_slot(&row->ground[0][6], 539);  /* Sawk (Black common) */
        set_slot(&row->ground[0][7], 538);  /* Throh (White common) */
        break;

    case 160: /* Relic Castle */
    case 161:
    case 162:
    case 163:
        set_slot(&row->ground[0][6], 564);  /* Tirtouga (Cover Fossil) */
        set_slot(&row->ground[0][7], 566);  /* Archen (Plume Fossil) */
        break;

    case 329: /* Route 5 */
    case 383: /* Route 16 */
        set_slot(&row->ground[0][4], 574);  /* Gothita (Black exclusive) */
        set_slot(&row->ground[0][5], 577);  /* Solosis (White exclusive) */
        break;

    case 385: /* Lostlorn Forest */
        set_slot(&row->ground[0][4], 574);  /* Gothita (Black exclusive) */
        set_slot(&row->ground[0][5], 577);  /* Solosis (White exclusive) */
        set_slot(&row->ground[0][6], 546);  /* Cottonee (Black exclusive) */
        set_slot(&row->ground[0][7], 548);  /* Petilil (White exclusive) */
        break;

    case 348: /* Route 9 */
        set_slot(&row->ground[0][4], 575);  /* Gothorita (Black exclusive) */
        set_slot(&row->ground[0][5], 578);  /* Duosion (White exclusive) */
        break;

    case 355: /* Route 10 */
    case 358:
        set_slot(&row->ground[0][4], 629);  /* Vullaby (Black exclusive) */
        set_slot(&row->ground[0][5], 627);  /* Rufflet (White exclusive) */
        set_slot(&row->ground[0][6], 539);  /* Sawk (Black common) */
        set_slot(&row->ground[0][7], 538);  /* Throh (White common) */
        break;

    case 365: /* Route 11 */
        set_slot(&row->ground[0][4], 629);  /* Vullaby (Black exclusive) */
        set_slot(&row->ground[0][5], 627);  /* Rufflet (White exclusive) */
        break;

    case 255: /* Village Bridge */
        set_slot(&row->ground[0][4], 630);  /* Mandibuzz (Black exclusive) */
        set_slot(&row->ground[0][5], 628);  /* Braviary (White exclusive) */
        break;

    case 387: /* Route 18 */
        set_slot(&row->ground[0][4], 539);  /* Sawk (Black common) */
        set_slot(&row->ground[0][5], 538);  /* Throh (White common) */
        break;

    case 368: /* Route 12 */
        if (postgame) {
            set_slot(&row->ground[0][6], 495); /* Snivy (Post-Game Grass Starter) */
            set_slot(&row->ground[1][6], 495); /* Snivy (Dark Grass) */
        }
        break;

    case 376: /* Abundant Shrine */
        set_slot(&row->ground[0][4], 546);  /* Cottonee (Black exclusive) */
        set_slot(&row->ground[0][5], 548);  /* Petilil (White exclusive) */
        if (postgame) {
            set_slot(&row->ground[0][6], 495); /* Snivy (Post-Game Grass Starter) */
            set_slot(&row->ground[1][6], 495); /* Snivy (Dark Grass) */
        }
        break;

    case 378: /* Route 15 */
        set_slot(&row->ground[0][4], 539);  /* Sawk (Black common) */
        set_slot(&row->ground[0][5], 538);  /* Throh (White common) */
        if (postgame) {
            set_slot(&row->ground[0][6], 498); /* Tepig (Post-Game Fire Starter) */
            set_slot(&row->ground[1][6], 498); /* Tepig (Dark Grass) */
        }
        break;

    case 352: /* Challenger's Cave */
    case 353:
    case 354:
        if (postgame) {
            set_slot(&row->ground[0][6], 498); /* Tepig (Post-Game Fire Starter) */
            set_slot(&row->ground[2][6], 498); /* Tepig (Dust Cloud) */
        }
        break;

    case 370: /* Route 13 */
        if (postgame) {
            set_slot(&row->ground[0][6], 501); /* Oshawott (Post-Game Water Starter) */
            set_slot(&row->ground[1][6], 501); /* Oshawott (Dark Grass) */
        }
        break;

    case 240: /* Undella Bay */
        if (postgame) {
            set_slot(&row->water[0][2], 501); /* Oshawott (Surfing) */
            set_slot(&row->water[1][2], 501); /* Oshawott (Rippling Water) */
        }
        break;

    case 205: /* Dragonspiral Tower (exterior) */
        if (postgame) {
            uint16_t opp_dragon = pokebw_events_is_white() ? 643u : 644u; /* Reshiram in White / Zekrom in Black */
            set_slot(&row->ground[2][8], opp_dragon);  /* Opposite Box Dragon (Phenomena 4%) */
            set_slot(&row->ground[2][9], opp_dragon);  /* Opposite Box Dragon (Phenomena 4%) */
            set_slot(&row->ground[1][10], opp_dragon); /* Opposite Box Dragon (Dark Grass 1%) */
        }
        break;

    case 206: /* Dragonspiral Tower (interior) */
    case 207:
    case 208:
        if (postgame) {
            uint16_t opp_dragon = pokebw_events_is_white() ? 643u : 644u; /* Reshiram in White / Zekrom in Black */
            set_slot(&row->ground[0][10], opp_dragon); /* Opposite Box Dragon (Tower Floor 1%) */
        }
        break;

    default:
        break;
    }
}

void pokebw_catch_em_all_apply_if_enabled(void *encountData, uint32_t zoneId)
{
    if (encountData != NULL && bw_pokebw_setting(POKEBW_SET_CATCH_EM_ALL)) {
        pokebw_apply_catch_em_all((struct PokebwEncountData *)encountData, zoneId);
    }
}

int __wrap_ov010_FIELD_ENCOUNT_ST_LoadEncountData(
    struct PokebwEncountData *row,
    void *arc,
    uint32_t zoneId,
    int seasonIndex)
{
    int ok = __real_ov010_FIELD_ENCOUNT_ST_LoadEncountData(row, arc, zoneId, seasonIndex);

    if (ok != 0 && row != NULL) {
        if (bw_pokebw_setting(POKEBW_SET_CATCH_EM_ALL)) {
            pokebw_apply_catch_em_all(row, zoneId);
        }
        pokebw_gear_on_encount_load(row, zoneId, seasonIndex);
    }
    return ok;
}
