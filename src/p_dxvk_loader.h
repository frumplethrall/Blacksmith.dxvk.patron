/*
 * Blacksmith/patrons/patron_dxvk/src/p_dxvk_loader.h
 * Private opaque quarantined external dxvk-native loader & DIP backend adapter.
 *
 * Uses Bellows bs_os_dl_* strictly (zero raw dlopen, zero C++ in patron_dxvk).
 * Fails closed with P_DXVK_ERR_NO_RUNTIME when no backend is injected or staged.
 */
#ifndef P_DXVK_LOADER_H
#define P_DXVK_LOADER_H

#include "p_dxvk_contract.h"

#include <stdint.h>

struct bs_nibbler;
struct bs_forge_config_service_v1;

typedef struct p_dxvk_loader p_dxvk_loader_t;

p_dxvk_loader_t *p_dxvk_loader_create(struct bs_nibbler *nibbler);
void             p_dxvk_loader_destroy(p_dxvk_loader_t *l);
void             p_dxvk_loader_set_config(p_dxvk_loader_t *l,
                                          const struct bs_forge_config_service_v1 *cfg);

int   p_dxvk_loader_set_backend(p_dxvk_loader_t *l, const p_dxvk_backend_v1_t *backend_or_null);
int   p_dxvk_loader_set_runtime_dir(p_dxvk_loader_t *l, const char *dir_path_or_null);
int   p_dxvk_loader_ensure_ready(p_dxvk_loader_t *l, const p_dxvk_vk_env_v1_t *env);
void  p_dxvk_loader_unbind(p_dxvk_loader_t *l);

void *p_dxvk_loader_get_proc_addr(p_dxvk_loader_t *l, uint32_t api, const char *sym_name);
int   p_dxvk_loader_create_dxgi_factory(p_dxvk_loader_t *l, uint32_t flags,
                                        const void *riid, void **out_factory);
int   p_dxvk_loader_create_d3d11_device(p_dxvk_loader_t *l, const p_dxvk_d3d11_desc_t *desc,
                                        void **out_device, uint32_t *out_fl, void **out_imm_ctx);
int   p_dxvk_loader_create_d3d10_device(p_dxvk_loader_t *l, const p_dxvk_d3d10_desc_t *desc,
                                        void **out_device);
int   p_dxvk_loader_create_d3d9(p_dxvk_loader_t *l, uint32_t sdk_ver, uint32_t ex, void **out_d3d9);
void  p_dxvk_loader_fill_status(p_dxvk_loader_t *l, p_dxvk_status_t *out);

#endif /* P_DXVK_LOADER_H */
