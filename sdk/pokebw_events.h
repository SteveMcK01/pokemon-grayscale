/*
 * sdk/pokebw_events.h -- Native Gen 5 Unova Events, Roaming Genie Trigger &
 * Deliveryman Wonder Card Injector for Pokémon Grayscale.
 */

#ifndef POKEBW_EVENTS_H
#define POKEBW_EVENTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Host -> WASM event request actions (bw_host_event_request_poll). */
enum {
    POKEBW_EVT_NONE         = 0,
    POKEBW_EVT_LIBERTY_PASS = 1,
    POKEBW_EVT_OPP_GENIE    = 2,
    POKEBW_EVT_KELDEO       = 3,
    POKEBW_EVT_MELOETTA     = 4,
    POKEBW_EVT_GENESECT     = 5
};

/* WASM -> Host event request result codes (bw_host_event_request_result). */
enum {
    POKEBW_EVT_RES_NONE          = 0,
    POKEBW_EVT_RES_OK            = 1,
    POKEBW_EVT_RES_NEED_POSTGAME = 2,
    POKEBW_EVT_RES_ALREADY_DONE  = 3,
    POKEBW_EVT_RES_ALBUM_FULL    = 4,
    POKEBW_EVT_RES_UNAVAILABLE   = 5
};

/* Live bitmask reported via PokebwGearSnapshot.event_status_mask. */
#define POKEBW_EVT_ST_POSTGAME          (1u << 0)
#define POKEBW_EVT_ST_IS_WHITE          (1u << 1)
#define POKEBW_EVT_ST_LIBERTY_SENT      (1u << 2)
#define POKEBW_EVT_ST_KELDEO_SENT       (1u << 3)
#define POKEBW_EVT_ST_MELOETTA_SENT     (1u << 4)
#define POKEBW_EVT_ST_GENESECT_SENT     (1u << 5)
#define POKEBW_EVT_ST_OPP_GENIE_ACTIVE  (1u << 6)
#define POKEBW_EVT_ST_OPP_GENIE_CAUGHT  (1u << 7)
#define POKEBW_EVT_ST_KELDEO_ACTIVE     (1u << 8)
#define POKEBW_EVT_ST_KELDEO_CAUGHT     (1u << 9)
#define POKEBW_EVT_ST_MELOETTA_ACTIVE   (1u << 10)
#define POKEBW_EVT_ST_MELOETTA_CAUGHT   (1u << 11)
#define POKEBW_EVT_ST_GENESECT_ACTIVE   (1u << 12)
#define POKEBW_EVT_ST_GENESECT_CAUGHT   (1u << 13)
#define POKEBW_EVT_ST_OPP_DRAGON_CAUGHT (1u << 14)

void pokebw_events_on_field_tick(void *gameSystem, void *fieldMapArg);
uint32_t pokebw_events_get_status_mask(void *gameSystem);
int pokebw_events_is_postgame(void);
int pokebw_events_is_white(void);
void pokebw_events_build_genesect_card(uint8_t card[0xCCu]);
void *pokebw_events_try_fossil_worker(
    void *fieldSys, uint16_t scriptId, void *target, int reserved);

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_EVENTS_H */
