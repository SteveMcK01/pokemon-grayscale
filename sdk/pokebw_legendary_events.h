/*
 * sdk/pokebw_legendary_events.h -- Native Gen 5 Legendary & Mythical Overworld
 * Encounters, Deliveryman Quest Clues, Trainer 526 Team Injection, and
 * Mailman Event Legality Stamping for Pokémon Grayscale.
 */

#ifndef POKEBW_LEGENDARY_EVENTS_H
#define POKEBW_LEGENDARY_EVENTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void pokebw_legendary_tick(void *mmdlSys);
void pokebw_legendary_on_delete_sys(void *mmdlSys);
void pokebw_legendary_force_reload(void *mmdlSys);

void *pokebw_legendary_check_interact(void *gameSystem, void *fieldMapArg);
void *pokebw_legendary_try_deliveryman(
    void *fieldSys, uint16_t scriptId, void *target, int reserved);

int pokebw_legendary_should_trigger_genesect_scientist(void *gameData);
uint32_t pokebw_legendary_get_status_bits(void *gameData);

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_LEGENDARY_EVENTS_H */
