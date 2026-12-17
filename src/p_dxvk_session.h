/*
 * Blacksmith/patrons/patron_dxvk/src/p_dxvk_session.h
 * Private opaque borrowed Khronos Vulkan 1.4 session manager for patron_dxvk.
 *
 * Manages a refcounted borrowed VkInstance + optional host VkSurfaceKHR over
 * "vk.v1"'s p_vk_khronos_bridge_v1_t, probes live DXVK-required Vulkan 1.4
 * extensions, and guards teardown against reverse-order peer shutdown.
 */
#ifndef P_DXVK_SESSION_H
#define P_DXVK_SESSION_H

#include "p_dxvk_contract.h"
#include "bs_abi_patron_services.h"

#include <stdint.h>

struct bs_nibbler;

typedef struct p_dxvk_session p_dxvk_session_t;

p_dxvk_session_t *p_dxvk_session_create(struct bs_nibbler *nibbler);
void              p_dxvk_session_destroy(p_dxvk_session_t *s,
                                         const p_vk_service_v1_t *live_vk_or_null);

int  p_dxvk_session_acquire(p_dxvk_session_t *s, const p_vk_service_v1_t *vk_svc,
                            p_dxvk_vk_env_v1_t *out_env);
int  p_dxvk_session_release(p_dxvk_session_t *s, const p_vk_service_v1_t *live_vk_or_null);
void p_dxvk_session_force_close(p_dxvk_session_t *s, const p_vk_service_v1_t *live_vk_or_null);
void p_dxvk_session_fill_status(p_dxvk_session_t *s, const p_vk_service_v1_t *live_vk_or_null,
                                p_dxvk_status_t *out);

#endif /* P_DXVK_SESSION_H */
