/*
 * sdk/pokebw_wild.h -- Phase 3.3: Native C Overworld Wild Pokémon Spawner.
 */

#ifndef POKEBW_WILD_H
#define POKEBW_WILD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POKEBW_WILD_MAP_MAX_SLOTS 6

void  pokebw_wild_tick(void *mmdlSys);
void  pokebw_wild_on_delete_sys(void *mmdlSys);
void  pokebw_wild_release_for_save(void *mmdlSys);
void  pokebw_wild_force_reload(void *mmdlSys);
void *pokebw_wild_check_encounter(void *gameSystem, void *fieldMap);
int   pokebw_wild_get_map_slot(int slot_idx, int16_t *out_gx, int16_t *out_gz,
                               uint8_t *out_sub_x, uint8_t *out_sub_z,
                               uint16_t *out_species, uint8_t *out_level,
                               uint8_t *out_shiny, uint8_t *out_dir);

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_WILD_H */
