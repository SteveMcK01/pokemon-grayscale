/*
 * sdk/pokebw_save_guard.h -- Route 3 Save-Screen & BlAct Resource Guard.
 *
 * Prevents BlAct resTable / VRAM exhaustion and guest-resource leaks during
 * save transitions and dense overworld areas, and guards REPORT_EVENT_Main
 * against getting stuck indefinitely on the Save screen spinner.
 */

#ifndef POKEBW_SAVE_GUARD_H
#define POKEBW_SAVE_GUARD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void pokebw_blact_cleanup_guest_res(void *mmdlSys, uint16_t objCode);
int  pokebw_blact_has_res(void *mmdlSys, uint16_t objCode);
int  pokebw_blact_free_res_slots(void *mmdlSys);
int  pokebw_field_is_save_subscreen(void *fieldMap);

#ifdef __cplusplus
}
#endif

#endif /* POKEBW_SAVE_GUARD_H */
