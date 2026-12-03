/*
 * sdk/pokebw_follower.h -- Phase 3.2: Native C Following Pokémon Controller.
 */

#ifndef POKEBW_FOLLOWER_H
#define POKEBW_FOLLOWER_H

#ifdef __cplusplus
extern "C" {
#endif

void pokebw_follower_on_a_press(void *gameSystem, void *fieldMap);
void pokebw_follower_release_for_save(void *mmdlSys);
void pokebw_shadow_ensure(void *sys, void *mmdl, unsigned char mdl_size, int hide);

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_FOLLOWER_H */
