/*
 * sdk/pokebw_follower.h -- Phase 3.2: Native C Following Pokémon Controller.
 */

#ifndef POKEBW_FOLLOWER_H
#define POKEBW_FOLLOWER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void pokebw_follower_on_a_press(void *gameSystem, void *fieldMap);
void pokebw_follower_release_for_save(void *mmdlSys);
void pokebw_shadow_ensure(void *sys, void *mmdl, unsigned char mdl_size, int hide);
int  pokebw_follower_get_map_pos(int16_t *out_gx, int16_t *out_gz,
                                 uint8_t *out_sub_x, uint8_t *out_sub_z,
                                 uint16_t *out_species, uint8_t *out_dir);

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_FOLLOWER_H */
