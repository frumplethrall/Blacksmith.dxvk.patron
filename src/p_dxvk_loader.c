/*
 * Blacksmith/patrons/patron_dxvk/src/p_dxvk_loader.c
 * Quarantined external dxvk-native Bellows loader & DIP backend adapter.
 *
 * Discovery order (first valid wins):
 *   1. Injected DIP p_dxvk_backend_v1_t (set_backend)
 *   2. Unified quarantined dylib via BLACKSMITH_DXVK_NATIVE_LIB or <dir>/libdxvk_native.dylib
 *      exporting P_DXVK_NATIVE_BACKEND_SYM ("bs_dxvk_native_get_backend_v1")
 *   3. Split upstream dxvk-native dylibs (<dir>/libdxvk_{dxgi,d3d11,d3d10core,d3d9}.dylib)
 *   4. Fail closed with P_DXVK_ERR_NO_RUNTIME
 *
 * ZERO Apple frameworks, ZERO mutable globals, 100% Bellows OS/memory/locks.
 */
#include "p_dxvk_loader.h"

#include "bs_bellows_lock.h"
#include "bs_bellows_mem_ops.h"
#include "bs_bellows_os.h"
#include "bs_forge_runtime_contract.h"
#include "bs_nibbler.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef int32_t (*dxvk_fn_create_dxgi1_t)(const void *riid, void **out_factory);
typedef int32_t (*dxvk_fn_create_dxgi2_t)(uint32_t flags, const void *riid, void **out_factory);
typedef int32_t (*dxvk_fn_create_d3d11_t)(void *adapter, uint32_t drv_type, void *sw_mod,
                                          uint32_t flags, const uint32_t *fls, uint32_t fl_cnt,
                                          uint32_t sdk_ver, void **out_dev, uint32_t *out_fl,
                                          void **out_imm);
typedef int32_t (*dxvk_fn_create_d3d10_t)(void *adapter, uint32_t drv_type, void *sw_mod,
                                          uint32_t flags, uint32_t hw_level, uint32_t sdk_ver,
                                          void **out_dev);
typedef void   *(*dxvk_fn_create_d3d9_t)(uint32_t sdk_ver);
typedef int32_t (*dxvk_fn_create_d3d9ex_t)(uint32_t sdk_ver, void **out_d3d9);

typedef struct dxvk_split_spec {
    uint32_t    api_id;
    uint32_t    api_bit;
    const char *dylib_name;
} dxvk_split_spec_t;

static const dxvk_split_spec_t kSplitSpecs[P_DXVK_API_COUNT] = {
    { P_DXVK_API_DXGI,  P_DXVK_API_BIT_DXGI,  "libdxvk_dxgi.dylib"      },
    { P_DXVK_API_D3D9,  P_DXVK_API_BIT_D3D9,  "libdxvk_d3d9.dylib"      },
    { P_DXVK_API_D3D10, P_DXVK_API_BIT_D3D10, "libdxvk_d3d10core.dylib" },
    { P_DXVK_API_D3D11, P_DXVK_API_BIT_D3D11, "libdxvk_d3d11.dylib"     },
};

static const char *const kUnifiedNames[2] = {
    "libdxvk_native.dylib",
    "libbs_dxvk_native.dylib",
};

static const char *const kDefaultDirs[2] = {
    "runtime/dxvk",
    "/Applications/Blacksmith.app/Contents/Resources/runtime/dxvk",
};

enum dxvk_loader_kind {
    DXVK_LDR_NONE     = 0u,
    DXVK_LDR_INJECTED = 1u,
    DXVK_LDR_UNIFIED  = 2u,
    DXVK_LDR_SPLIT    = 3u,
};

struct p_dxvk_loader {
    struct bs_nibbler        *nibbler;
    bs_lock_t                 lock;
    uint32_t                  kind;
    uint32_t                  api_mask;
    uint32_t                  env_bound;
    uint32_t                  active_devices;
    p_dxvk_backend_v1_t       injected;
    bs_os_dl_t               *unified_dl;
    const p_dxvk_backend_v1_t *unified_be;
    bs_os_dl_t               *split_dl[P_DXVK_API_COUNT];
    char                      runtime_dir[512];
};

static int ldr_backend_valid(const p_dxvk_backend_v1_t *b) {
    return (b && b->size >= (uint32_t)sizeof(*b) && b->abi_version == P_DXVK_ABI_V1) ? 1 : 0;
}

static int ldr_join_path(char *out, size_t cap, const char *dir, const char *file) {
    if (!out || cap == 0u || !dir || !dir[0] || !file || !file[0]) return 0;
    size_t dn = strlen(dir);
    size_t fn = strlen(file);
    int need_slash = (dir[dn - 1u] != '/') ? 1 : 0;
    size_t total = dn + (size_t)need_slash + fn;
    if (total + 1u > cap) return 0;
    (void)bs_mem_copy(NULL, out, cap, dir, dn);
    if (need_slash) out[dn] = '/';
    (void)bs_mem_copy(NULL, out + dn + (size_t)need_slash, cap - dn - (size_t)need_slash, file, fn);
    out[total] = '\0';
    return 1;
}

static int ldr_resolve_app_data_dir(char *out, size_t cap) {
    const char *env_ad = bs_forge_env_path("BLACKSMITH_APP_DATA_DIR");
    if (env_ad && env_ad[0]) {
        size_t n = strlen(env_ad);
        if (n + 1u <= cap) {
            (void)bs_mem_copy(NULL, out, cap, env_ad, n);
            out[n] = '\0';
            return 1;
        }
    }
    const char *home = bs_os_getenv("HOME");
    if (home && home[0]) {
        return ldr_join_path(out, cap, home, "Library/Application Support/Blacksmith");
    }
    return 0;
}

static const p_dxvk_backend_v1_t *ldr_active_backend_locked(const p_dxvk_loader_t *l) {
    if (l->kind == DXVK_LDR_INJECTED) return &l->injected;
    if (l->kind == DXVK_LDR_UNIFIED)  return l->unified_be;
    return NULL;
}

static void ldr_close_dls_locked(p_dxvk_loader_t *l) {
    if (l->unified_dl) {
        bs_os_dl_close(l->unified_dl);
        l->unified_dl = NULL;
    }
    l->unified_be = NULL;
    for (uint32_t i = 0u; i < P_DXVK_API_COUNT; i++) {
        if (l->split_dl[i]) {
            bs_os_dl_close(l->split_dl[i]);
            l->split_dl[i] = NULL;
        }
    }
}

static int ldr_try_unified_path(p_dxvk_loader_t *l, const char *path) {
    if (!path || !path[0]) return 0;
    bs_os_dl_t *dl = bs_os_dl_open(path);
    if (!dl) return 0;
    p_dxvk_get_native_backend_fn_t fn =
        (p_dxvk_get_native_backend_fn_t)bs_os_dl_sym(dl, P_DXVK_NATIVE_BACKEND_SYM);
    const p_dxvk_backend_v1_t *be = fn ? fn() : NULL;
    if (!ldr_backend_valid(be)) {
        bs_os_dl_close(dl);
        return 0;
    }
    l->unified_dl = dl;
    l->unified_be = be;
    l->kind       = DXVK_LDR_UNIFIED;
    l->api_mask   = be->api_mask ? be->api_mask : 0x0Fu;
    return 1;
}

static int ldr_try_split_dir(p_dxvk_loader_t *l, const char *dir) {
    if (!dir || !dir[0]) return 0;
    uint32_t mask = 0u;
    char path[640];
    for (uint32_t i = 0u; i < P_DXVK_API_COUNT; i++) {
        if (!ldr_join_path(path, sizeof(path), dir, kSplitSpecs[i].dylib_name)) continue;
        bs_os_dl_t *dl = bs_os_dl_open(path);
        if (dl) {
            l->split_dl[kSplitSpecs[i].api_id] = dl;
            mask |= kSplitSpecs[i].api_bit;
        }
    }
    if (mask == 0u) return 0;
    l->kind     = DXVK_LDR_SPLIT;
    l->api_mask = mask;
    return 1;
}

static int ldr_discover_locked(p_dxvk_loader_t *l) {
    if (l->kind != DXVK_LDR_NONE) return 1;
    const char *env_lib = bs_forge_env_path("BLACKSMITH_DXVK_NATIVE_LIB");
    if (env_lib && ldr_try_unified_path(l, env_lib)) return 1;

    const char *dirs[6];
    uint32_t nd = 0u;
    if (l->runtime_dir[0]) dirs[nd++] = l->runtime_dir;
    const char *env_dir = bs_forge_env_path("BLACKSMITH_DXVK_DIR");
    if (env_dir && env_dir[0]) dirs[nd++] = env_dir;
    char app_data[512], app_pat_dir[640], app_rt_dir[640];
    if (ldr_resolve_app_data_dir(app_data, sizeof(app_data))) {
        if (ldr_join_path(app_pat_dir, sizeof(app_pat_dir), app_data, "Patrons/dxvk.patron/Contents/Frameworks")) {
            dirs[nd++] = app_pat_dir;
        }
        if (ldr_join_path(app_rt_dir, sizeof(app_rt_dir), app_data, "Runtime/dxvk")) {
            dirs[nd++] = app_rt_dir;
        }
    }
    dirs[nd++] = kDefaultDirs[0];
    dirs[nd++] = kDefaultDirs[1];

    char path[640];
    for (uint32_t d = 0u; d < nd; d++) {
        for (uint32_t u = 0u; u < 2u; u++) {
            if (ldr_join_path(path, sizeof(path), dirs[d], kUnifiedNames[u]) &&
                ldr_try_unified_path(l, path)) {
                return 1;
            }
        }
        if (ldr_try_split_dir(l, dirs[d])) return 1;
    }
    return 0;
}

p_dxvk_loader_t *p_dxvk_loader_create(struct bs_nibbler *nibbler) {
    p_dxvk_loader_t *l = (p_dxvk_loader_t *)bs_mem_host_calloc(NULL, 1u, sizeof(*l));
    if (!l) return NULL;
    l->nibbler = nibbler;
    l->lock    = (bs_lock_t)BS_LOCK_INIT;
    return l;
}

void p_dxvk_loader_unbind(p_dxvk_loader_t *l) {
    if (!l) return;
    p_dxvk_backend_v1_t snap;
    int do_unbind = 0;
    (void)bs_mem_zero(NULL, &snap, sizeof(snap));

    bs_lock_lock(&l->lock);
    const p_dxvk_backend_v1_t *be = ldr_active_backend_locked(l);
    if (be && l->env_bound) {
        snap      = *be;
        do_unbind = 1;
    }
    l->env_bound = 0u;
    bs_lock_unlock(&l->lock);

    if (do_unbind && snap.unbind_vk_env) snap.unbind_vk_env(snap.ctx);
}

void p_dxvk_loader_destroy(p_dxvk_loader_t *l) {
    if (!l) return;
    p_dxvk_loader_unbind(l);

    p_dxvk_backend_v1_t snap;
    int do_shut = 0;
    (void)bs_mem_zero(NULL, &snap, sizeof(snap));

    bs_lock_lock(&l->lock);
    const p_dxvk_backend_v1_t *be = ldr_active_backend_locked(l);
    if (be && be->shutdown) {
        snap    = *be;
        do_shut = 1;
    }
    bs_lock_unlock(&l->lock);

    if (do_shut) snap.shutdown(snap.ctx);

    bs_lock_lock(&l->lock);
    ldr_close_dls_locked(l);
    l->kind = DXVK_LDR_NONE;
    bs_lock_unlock(&l->lock);
    bs_mem_host_free(NULL, l);
}

int p_dxvk_loader_set_backend(p_dxvk_loader_t *l, const p_dxvk_backend_v1_t *backend_or_null) {
    if (!l) return P_DXVK_ERR_INVALID;
    if (backend_or_null && !ldr_backend_valid(backend_or_null)) return P_DXVK_ERR_INVALID;
    p_dxvk_loader_unbind(l);

    bs_lock_lock(&l->lock);
    ldr_close_dls_locked(l);
    (void)bs_mem_zero(NULL, &l->injected, sizeof(l->injected));
    if (backend_or_null) {
        l->injected = *backend_or_null;
        l->kind     = DXVK_LDR_INJECTED;
        l->api_mask = backend_or_null->api_mask ? backend_or_null->api_mask : 0x0Fu;
    } else {
        l->kind     = DXVK_LDR_NONE;
        l->api_mask = 0u;
    }
    l->env_bound = 0u;
    bs_lock_unlock(&l->lock);
    return P_DXVK_OK;
}

int p_dxvk_loader_set_runtime_dir(p_dxvk_loader_t *l, const char *dir_path_or_null) {
    if (!l) return P_DXVK_ERR_INVALID;
    bs_lock_lock(&l->lock);
    if (!dir_path_or_null || !dir_path_or_null[0]) {
        l->runtime_dir[0] = '\0';
    } else {
        size_t n = strlen(dir_path_or_null);
        if (n >= sizeof(l->runtime_dir)) {
            bs_lock_unlock(&l->lock);
            return P_DXVK_ERR_INVALID;
        }
        (void)bs_mem_copy(NULL, l->runtime_dir, sizeof(l->runtime_dir), dir_path_or_null, n);
        l->runtime_dir[n] = '\0';
    }
    bs_lock_unlock(&l->lock);
    return P_DXVK_OK;
}

int p_dxvk_loader_ensure_ready(p_dxvk_loader_t *l, const p_dxvk_vk_env_v1_t *env) {
    if (!l || !env) return P_DXVK_ERR_INVALID;
    p_dxvk_backend_v1_t snap;
    int need_bind = 0;
    (void)bs_mem_zero(NULL, &snap, sizeof(snap));

    bs_lock_lock(&l->lock);
    if (!ldr_discover_locked(l)) {
        bs_lock_unlock(&l->lock);
        bs_nibbler_fault(l->nibbler, "patron.dxvk", BS_NIB_LEVEL_WARN, "dxvk_runtime_missing",
                         __func__, 0u, 0u, BS_NIB_FMT_U32, "err", 1u);
        return P_DXVK_ERR_NO_RUNTIME;
    }
    const p_dxvk_backend_v1_t *be = ldr_active_backend_locked(l);
    if (be && !l->env_bound && be->bind_vk_env) {
        snap      = *be;
        need_bind = 1;
    } else if (!be) {
        l->env_bound = 1u;
    }
    bs_lock_unlock(&l->lock);

    if (need_bind) {
        int rc = snap.bind_vk_env(snap.ctx, env);
        if (rc != P_DXVK_OK) return rc;
        bs_lock_lock(&l->lock);
        l->env_bound = 1u;
        bs_lock_unlock(&l->lock);
    }
    return P_DXVK_OK;
}

void *p_dxvk_loader_get_proc_addr(p_dxvk_loader_t *l, uint32_t api, const char *sym_name) {
    if (!l || api >= P_DXVK_API_COUNT || !sym_name || !sym_name[0]) return NULL;
    p_dxvk_backend_v1_t snap;
    bs_os_dl_t *dl = NULL;
    uint32_t kind = DXVK_LDR_NONE;
    (void)bs_mem_zero(NULL, &snap, sizeof(snap));

    bs_lock_lock(&l->lock);
    kind = l->kind;
    const p_dxvk_backend_v1_t *be = ldr_active_backend_locked(l);
    if (be) snap = *be;
    else if (kind == DXVK_LDR_SPLIT) dl = l->split_dl[api];
    bs_lock_unlock(&l->lock);

    if ((kind == DXVK_LDR_INJECTED || kind == DXVK_LDR_UNIFIED) && snap.get_proc_addr) {
        return snap.get_proc_addr(snap.ctx, api, sym_name);
    }
    if (kind == DXVK_LDR_SPLIT && dl) return bs_os_dl_sym(dl, sym_name);
    return NULL;
}

static int ldr_snap_backend(p_dxvk_loader_t *l, p_dxvk_backend_v1_t *out_be, uint32_t *out_kind) {
    (void)bs_mem_zero(NULL, out_be, sizeof(*out_be));
    bs_lock_lock(&l->lock);
    *out_kind = l->kind;
    const p_dxvk_backend_v1_t *be = ldr_active_backend_locked(l);
    if (be) *out_be = *be;
    bs_lock_unlock(&l->lock);
    return (*out_kind != DXVK_LDR_NONE) ? 1 : 0;
}

static void ldr_note_device(p_dxvk_loader_t *l) {
    bs_lock_lock(&l->lock);
    l->active_devices++;
    bs_lock_unlock(&l->lock);
}

int p_dxvk_loader_create_dxgi_factory(p_dxvk_loader_t *l, uint32_t flags,
                                      const void *riid, void **out_factory) {
    if (!l || !out_factory) return P_DXVK_ERR_INVALID;
    *out_factory = NULL;
    p_dxvk_backend_v1_t be;
    uint32_t kind = DXVK_LDR_NONE;
    if (!ldr_snap_backend(l, &be, &kind)) return P_DXVK_ERR_NO_RUNTIME;

    if (kind != DXVK_LDR_SPLIT) {
        if (!be.create_dxgi_factory) return P_DXVK_ERR_NO_RUNTIME;
        return be.create_dxgi_factory(be.ctx, flags, riid, out_factory);
    }
    dxvk_fn_create_dxgi2_t fn2 = (dxvk_fn_create_dxgi2_t)p_dxvk_loader_get_proc_addr(
        l, P_DXVK_API_DXGI, "CreateDXGIFactory2");
    if (fn2) return (fn2(flags, riid, out_factory) >= 0) ? P_DXVK_OK : P_DXVK_ERR_FAILED;
    dxvk_fn_create_dxgi1_t fn1 = (dxvk_fn_create_dxgi1_t)p_dxvk_loader_get_proc_addr(
        l, P_DXVK_API_DXGI, "CreateDXGIFactory1");
    if (!fn1) return P_DXVK_ERR_NO_RUNTIME;
    return (fn1(riid, out_factory) >= 0) ? P_DXVK_OK : P_DXVK_ERR_FAILED;
}

int p_dxvk_loader_create_d3d11_device(p_dxvk_loader_t *l, const p_dxvk_d3d11_desc_t *desc,
                                      void **out_device, uint32_t *out_fl, void **out_imm_ctx) {
    if (!l || !out_device) return P_DXVK_ERR_INVALID;
    *out_device = NULL;
    if (out_imm_ctx) *out_imm_ctx = NULL;
    p_dxvk_backend_v1_t be;
    uint32_t kind = DXVK_LDR_NONE;
    if (!ldr_snap_backend(l, &be, &kind)) return P_DXVK_ERR_NO_RUNTIME;

    p_dxvk_d3d11_desc_t def;
    (void)bs_mem_zero(NULL, &def, sizeof(def));
    def.size        = (uint32_t)sizeof(def);
    def.driver_type = 1u; /* D3D_DRIVER_TYPE_HARDWARE */
    def.sdk_version = 7u; /* D3D11_SDK_VERSION */
    const p_dxvk_d3d11_desc_t *d = desc ? desc : &def;

    int rc = P_DXVK_ERR_NO_RUNTIME;
    if (kind != DXVK_LDR_SPLIT) {
        if (!be.create_d3d11_device) return P_DXVK_ERR_NO_RUNTIME;
        rc = be.create_d3d11_device(be.ctx, d, out_device, out_fl, out_imm_ctx);
    } else {
        dxvk_fn_create_d3d11_t fn = (dxvk_fn_create_d3d11_t)p_dxvk_loader_get_proc_addr(
            l, P_DXVK_API_D3D11, "D3D11CreateDevice");
        if (!fn) return P_DXVK_ERR_NO_RUNTIME;
        int32_t hr = fn(d->adapter_or_null, d->driver_type, NULL, d->flags,
                        d->feature_levels, d->feature_level_count,
                        d->sdk_version ? d->sdk_version : 7u, out_device, out_fl, out_imm_ctx);
        rc = (hr >= 0) ? P_DXVK_OK : P_DXVK_ERR_FAILED;
    }
    if (rc == P_DXVK_OK) ldr_note_device(l);
    return rc;
}

int p_dxvk_loader_create_d3d10_device(p_dxvk_loader_t *l, const p_dxvk_d3d10_desc_t *desc,
                                      void **out_device) {
    if (!l || !out_device) return P_DXVK_ERR_INVALID;
    *out_device = NULL;
    p_dxvk_backend_v1_t be;
    uint32_t kind = DXVK_LDR_NONE;
    if (!ldr_snap_backend(l, &be, &kind)) return P_DXVK_ERR_NO_RUNTIME;

    p_dxvk_d3d10_desc_t def;
    (void)bs_mem_zero(NULL, &def, sizeof(def));
    def.size           = (uint32_t)sizeof(def);
    def.hardware_level = 0xA100u; /* D3D10_FEATURE_LEVEL_10_1 */
    def.sdk_version    = 32u;     /* D3D10_1_SDK_VERSION */
    const p_dxvk_d3d10_desc_t *d = desc ? desc : &def;

    int rc = P_DXVK_ERR_NO_RUNTIME;
    if (kind != DXVK_LDR_SPLIT) {
        if (!be.create_d3d10_device) return P_DXVK_ERR_NO_RUNTIME;
        rc = be.create_d3d10_device(be.ctx, d, out_device);
    } else {
        dxvk_fn_create_d3d10_t fn = (dxvk_fn_create_d3d10_t)p_dxvk_loader_get_proc_addr(
            l, P_DXVK_API_D3D10, "D3D10CreateDevice1");
        if (!fn) return P_DXVK_ERR_NO_RUNTIME;
        int32_t hr = fn(d->adapter_or_null, d->driver_type, NULL, d->flags,
                        d->hardware_level ? d->hardware_level : 0xA100u,
                        d->sdk_version ? d->sdk_version : 32u, out_device);
        rc = (hr >= 0) ? P_DXVK_OK : P_DXVK_ERR_FAILED;
    }
    if (rc == P_DXVK_OK) ldr_note_device(l);
    return rc;
}

int p_dxvk_loader_create_d3d9(p_dxvk_loader_t *l, uint32_t sdk_ver, uint32_t ex, void **out_d3d9) {
    if (!l || !out_d3d9) return P_DXVK_ERR_INVALID;
    *out_d3d9 = NULL;
    p_dxvk_backend_v1_t be;
    uint32_t kind = DXVK_LDR_NONE;
    if (!ldr_snap_backend(l, &be, &kind)) return P_DXVK_ERR_NO_RUNTIME;

    uint32_t sv = sdk_ver ? sdk_ver : 32u; /* D3D_SDK_VERSION */
    int rc = P_DXVK_ERR_NO_RUNTIME;
    if (kind != DXVK_LDR_SPLIT) {
        if (!be.create_d3d9) return P_DXVK_ERR_NO_RUNTIME;
        rc = be.create_d3d9(be.ctx, sv, ex, out_d3d9);
    } else if (ex) {
        dxvk_fn_create_d3d9ex_t fn = (dxvk_fn_create_d3d9ex_t)p_dxvk_loader_get_proc_addr(
            l, P_DXVK_API_D3D9, "Direct3DCreate9Ex");
        if (!fn) return P_DXVK_ERR_NO_RUNTIME;
        rc = (fn(sv, out_d3d9) >= 0 && *out_d3d9) ? P_DXVK_OK : P_DXVK_ERR_FAILED;
    } else {
        dxvk_fn_create_d3d9_t fn = (dxvk_fn_create_d3d9_t)p_dxvk_loader_get_proc_addr(
            l, P_DXVK_API_D3D9, "Direct3DCreate9");
        if (!fn) return P_DXVK_ERR_NO_RUNTIME;
        *out_d3d9 = fn(sv);
        rc = (*out_d3d9 != NULL) ? P_DXVK_OK : P_DXVK_ERR_FAILED;
    }
    if (rc == P_DXVK_OK) ldr_note_device(l);
    return rc;
}

void p_dxvk_loader_fill_status(p_dxvk_loader_t *l, p_dxvk_status_t *out) {
    if (!l || !out) return;
    bs_lock_lock(&l->lock);
    out->backend_loaded   = (l->kind != DXVK_LDR_NONE) ? 1u : 0u;
    out->backend_api_mask = l->api_mask;
    out->active_devices   = l->active_devices;
    bs_lock_unlock(&l->lock);
}
