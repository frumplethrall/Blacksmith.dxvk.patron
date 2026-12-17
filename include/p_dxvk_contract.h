/*
 * Blacksmith/patrons/patron_dxvk/include/p_dxvk_contract.h
 * Sealed Pure-C23 Public ABI for DXVK Translation Patron ("dxvk.v1", ID 96).
 *
 * Wraps quarantined external dxvk-native runtimes over "vk.v1"'s borrowed Khronos
 * Vulkan 1.4 dispatch bridge without double-booting Shopkeep, Core, or Window.
 * Publishes upgradeable capabilities "driver.d3d9", "driver.d3d10", and
 * "driver.d3d11" at BS_CAP_PRIO_BUILTIN so future direct-to-Forge C23 DirectX
 * Patrons override cleanly via Forge priority.
 *
 * ZERO Metal, Objective-C, Swift, C++, Vulkan SDK, Win32, COM, or Wine headers.
 * ZERO static inline functions; ZERO mutable globals.
 */
#ifndef P_DXVK_CONTRACT_H
#define P_DXVK_CONTRACT_H

#include "bs_forge_services_contract.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_DXVK_PATRON_ID          96u
#define P_DXVK_SERVICE_NAME       "dxvk.v1"
#define P_DXVK_CAP_D3D9           "driver.d3d9"
#define P_DXVK_CAP_D3D10          "driver.d3d10"
#define P_DXVK_CAP_D3D11          "driver.d3d11"
#define P_DXVK_ABI_V1             1u
#define P_DXVK_NATIVE_BACKEND_SYM "bs_dxvk_native_get_backend_v1"

enum p_dxvk_status_code {
    P_DXVK_OK             =  0,
    P_DXVK_ERR_INVALID    = -80,
    P_DXVK_ERR_NO_VK      = -81,
    P_DXVK_ERR_NO_RUNTIME = -82,
    P_DXVK_ERR_VK_FAIL    = -83,
    P_DXVK_ERR_STATE      = -84,
    P_DXVK_ERR_NOMEM      = -85,
    P_DXVK_ERR_FAILED     = -86,
};

enum p_dxvk_api_id {
    P_DXVK_API_DXGI  = 0u,
    P_DXVK_API_D3D9  = 1u,
    P_DXVK_API_D3D10 = 2u,
    P_DXVK_API_D3D11 = 3u,
    P_DXVK_API_COUNT = 4u,
};

enum p_dxvk_api_bits {
    P_DXVK_API_BIT_DXGI  = (1u << 0),
    P_DXVK_API_BIT_D3D9  = (1u << 1),
    P_DXVK_API_BIT_D3D10 = (1u << 2),
    P_DXVK_API_BIT_D3D11 = (1u << 3),
};

enum p_dxvk_ext_bits {
    P_DXVK_EXT_DEPTH_CLIP_ENABLE  = (1u << 0),
    P_DXVK_EXT_ROBUSTNESS2_BUF    = (1u << 1),
    P_DXVK_EXT_NULL_DESCRIPTOR    = (1u << 2),
    P_DXVK_EXT_TRANSFORM_FEEDBACK = (1u << 3),
    P_DXVK_EXT_GEOMETRY_STREAMS   = (1u << 4),
    P_DXVK_EXT_ALL_REQUIRED       = 0x1Fu,
};

/* Pure-C23 Vulkan proc signature (C-ABI identical to PFN_vkVoidFunction). */
typedef void (*p_dxvk_proc_fn_t)(void);
typedef p_dxvk_proc_fn_t (*p_dxvk_gipa_fn_t)(void *vk_instance, const char *name);

/* Borrowed Khronos Vulkan 1.4 handoff matching upstream DXVK DxvkInstanceImportInfo. */
typedef struct p_dxvk_vk_env_v1 {
    uint32_t           size;
    uint32_t           abi_version; /* P_DXVK_ABI_V1 */
    void              *bridge_ctx;
    void              *vk_instance;
    void              *vk_surface;
    p_dxvk_gipa_fn_t   get_instance_proc_addr;
    int              (*create_borrowed_instance)(void *bridge_ctx,
                                                 const void *vk_create_info_or_null,
                                                 void **out_vk_instance);
    int              (*create_host_surface)(void *bridge_ctx,
                                            void *vk_instance,
                                            void **out_vk_surface);
    const char *const *enabled_extensions;
    uint32_t           enabled_extension_count;
    uint32_t           vk_api_version;
    uint32_t           dxvk_ext_mask; /* P_DXVK_EXT_* bitmask */
    uint32_t           pad_;
} p_dxvk_vk_env_v1_t;

/* Pure-C23 D3D11/D3D10 creation descriptors (zero Win32/COM headers). */
typedef struct p_dxvk_d3d11_desc {
    uint32_t        size;
    uint32_t        driver_type;          /* D3D_DRIVER_TYPE (default 1 = HARDWARE) */
    uint32_t        flags;                /* D3D11_CREATE_DEVICE_* */
    uint32_t        sdk_version;          /* default 7 (D3D11_SDK_VERSION) */
    uint32_t        feature_level_count;
    uint32_t        pad_;
    void           *adapter_or_null;      /* IDXGIAdapter * */
    const uint32_t *feature_levels;       /* D3D_FEATURE_LEVEL[] or NULL */
} p_dxvk_d3d11_desc_t;

typedef struct p_dxvk_d3d10_desc {
    uint32_t size;
    uint32_t driver_type;     /* D3D10_DRIVER_TYPE (default 0 = HARDWARE) */
    uint32_t flags;           /* D3D10_CREATE_DEVICE_* */
    uint32_t hardware_level;  /* D3D10_FEATURE_LEVEL1 (default 0xA100 = 10_1) */
    uint32_t sdk_version;     /* default 32 (D3D10_1_SDK_VERSION) */
    uint32_t pad_;
    void    *adapter_or_null; /* IDXGIAdapter * */
} p_dxvk_d3d10_desc_t;

/* Read-only status & telemetry snapshot for "dxvk.v1". */
typedef struct p_dxvk_status {
    uint32_t vk_bridge_ready;
    uint32_t vk_session_active;
    uint32_t vk_api_version;
    uint32_t vk_dxvk_ext_mask;   /* P_DXVK_EXT_* bitmask */
    uint32_t backend_loaded;
    uint32_t backend_api_mask;   /* P_DXVK_API_BIT_* bitmask */
    uint32_t active_devices;
    uint32_t sessions_opened;
    char     vk_device_name[128];
} p_dxvk_status_t;

/* DIP backend vtable exported by quarantined external libdxvk_native or injected in tests. */
typedef struct p_dxvk_backend_v1 {
    uint32_t size;
    uint32_t abi_version; /* P_DXVK_ABI_V1 */
    uint32_t api_mask;    /* P_DXVK_API_BIT_* */
    uint32_t pad_;
    void    *ctx;

    int   (*bind_vk_env)(void *ctx, const p_dxvk_vk_env_v1_t *env);
    void  (*unbind_vk_env)(void *ctx);
    void *(*get_proc_addr)(void *ctx, uint32_t api, const char *sym_name);
    int   (*create_dxgi_factory)(void *ctx, uint32_t flags, const void *riid, void **out_factory);
    int   (*create_d3d11_device)(void *ctx, const p_dxvk_d3d11_desc_t *desc, void **out_device,
                                 uint32_t *out_feature_level, void **out_imm_ctx);
    int   (*create_d3d10_device)(void *ctx, const p_dxvk_d3d10_desc_t *desc, void **out_device);
    int   (*create_d3d9)(void *ctx, uint32_t sdk_ver, uint32_t ex, void **out_d3d9);
    void  (*shutdown)(void *ctx);
} p_dxvk_backend_v1_t;

typedef const p_dxvk_backend_v1_t *(*p_dxvk_get_native_backend_fn_t)(void);

/* Published "dxvk.v1" service table. */
typedef struct p_dxvk_service_v1 {
    uint32_t size;
    uint32_t abi_version; /* P_DXVK_ABI_V1 */
    void    *ctx;

    int   (*get_status)(const void *ctx, p_dxvk_status_t *out);
    int   (*acquire_vk_env)(void *ctx, p_dxvk_vk_env_v1_t *out);
    int   (*release_vk_env)(void *ctx);
    void *(*get_proc_addr)(void *ctx, uint32_t api, const char *sym_name);
    int   (*create_dxgi_factory)(void *ctx, uint32_t flags, const void *riid, void **out_factory);
    int   (*create_d3d11_device)(void *ctx, const p_dxvk_d3d11_desc_t *desc, void **out_device,
                                 uint32_t *out_feature_level, void **out_imm_ctx);
    int   (*create_d3d10_device)(void *ctx, const p_dxvk_d3d10_desc_t *desc, void **out_device);
    int   (*create_d3d9)(void *ctx, uint32_t sdk_ver, uint32_t ex, void **out_d3d9);
    int   (*set_backend)(void *ctx, const p_dxvk_backend_v1_t *backend_or_null);
    int   (*set_runtime_dir)(void *ctx, const char *dir_path_or_null);
} p_dxvk_service_v1_t;

/* Tier-1 Forge Patron entry point. */
const bs_forge_services_contract_v1_t *p_dxvk_get_contract_v1(void);

#ifdef __cplusplus
}
#endif

#endif /* P_DXVK_CONTRACT_H */
