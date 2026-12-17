/*
 * Blacksmith/patrons/patron_dxvk/src/p_dxvk_session.c
 * Opaque borrowed Khronos Vulkan 1.4 session module for patron_dxvk.
 *
 * Uses private, _Static_assert-verified Khronos Vulkan 1.4 C ABI PODs so
 * p_dxvk.dylib has zero compile-time dependency on external Vulkan SDK headers.
 * ZERO Apple frameworks, ZERO mutable globals, 100% Bellows memory & locks.
 */
#include "p_dxvk_session.h"

#include "bs_bellows_lock.h"
#include "bs_bellows_mem_ops.h"
#include "bs_nibbler.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Verified Khronos Vulkan 1.4 C ABI constants & POD layouts (arm64 Darwin). */
#define DXVK_VK_SUCCESS                         0
#define DXVK_VK_API_1_3                         0x00403000u
#define DXVK_VK_STYPE_APP_INFO                  0u
#define DXVK_VK_STYPE_INSTANCE_CREATE_INFO      1u
#define DXVK_VK_STYPE_PHYS_DEV_FEATURES_2       1000059000u
#define DXVK_VK_STYPE_DEPTH_CLIP_ENABLE_FEAT    1000102000u
#define DXVK_VK_STYPE_ROBUSTNESS_2_FEAT         1000286000u
#define DXVK_VK_STYPE_TRANSFORM_FEEDBACK_FEAT   1000028000u

typedef struct dxvk_vk_app_info {
    uint32_t    sType;
    uint32_t    pad0_;
    const void *pNext;
    const char *pApplicationName;
    uint32_t    applicationVersion;
    uint32_t    pad1_;
    const char *pEngineName;
    uint32_t    engineVersion;
    uint32_t    apiVersion;
} dxvk_vk_app_info_t;

typedef struct dxvk_vk_inst_ci {
    uint32_t                sType;
    uint32_t                pad0_;
    const void             *pNext;
    uint32_t                flags;
    uint32_t                pad1_;
    const dxvk_vk_app_info_t *pApplicationInfo;
    uint32_t                enabledLayerCount;
    uint32_t                pad2_;
    const char *const      *ppEnabledLayerNames;
    uint32_t                enabledExtensionCount;
    uint32_t                pad3_;
    const char *const      *ppEnabledExtensionNames;
} dxvk_vk_inst_ci_t;

typedef struct dxvk_vk_pd_props {
    uint32_t apiVersion;
    uint32_t driverVersion;
    uint32_t vendorID;
    uint32_t deviceID;
    uint32_t deviceType;
    char     deviceName[256];
    uint8_t  tail_pad_[824u - 276u];
} dxvk_vk_pd_props_t;

typedef struct dxvk_vk_pd_features2 {
    uint32_t sType;
    uint32_t pad0_;
    void    *pNext;
    uint32_t features[55];
    uint32_t pad1_;
} dxvk_vk_pd_features2_t;

typedef struct dxvk_vk_dce_feat {
    uint32_t sType;
    uint32_t pad0_;
    void    *pNext;
    uint32_t depthClipEnable;
    uint32_t pad1_;
} dxvk_vk_dce_feat_t;

typedef struct dxvk_vk_rob2_feat {
    uint32_t sType;
    uint32_t pad0_;
    void    *pNext;
    uint32_t robustBufferAccess2;
    uint32_t robustImageAccess2;
    uint32_t nullDescriptor;
    uint32_t pad1_;
} dxvk_vk_rob2_feat_t;

typedef struct dxvk_vk_xfb_feat {
    uint32_t sType;
    uint32_t pad0_;
    void    *pNext;
    uint32_t transformFeedback;
    uint32_t geometryStreams;
} dxvk_vk_xfb_feat_t;

_Static_assert(sizeof(dxvk_vk_app_info_t) == 48u, "VkApplicationInfo ABI mismatch");
_Static_assert(sizeof(dxvk_vk_inst_ci_t) == 64u, "VkInstanceCreateInfo ABI mismatch");
_Static_assert(sizeof(dxvk_vk_pd_props_t) == 824u, "VkPhysicalDeviceProperties ABI mismatch");
_Static_assert(offsetof(dxvk_vk_pd_props_t, deviceName) == 20u, "deviceName offset mismatch");
_Static_assert(sizeof(dxvk_vk_pd_features2_t) == 240u, "VkPhysicalDeviceFeatures2 ABI mismatch");
_Static_assert(sizeof(dxvk_vk_dce_feat_t) == 24u, "VkPhysicalDeviceDepthClipEnableFeaturesEXT mismatch");
_Static_assert(sizeof(dxvk_vk_rob2_feat_t) == 32u, "VkPhysicalDeviceRobustness2FeaturesEXT mismatch");
_Static_assert(sizeof(dxvk_vk_xfb_feat_t) == 24u, "VkPhysicalDeviceTransformFeedbackFeaturesEXT mismatch");

typedef void (*dxvk_pfn_destroy_inst_t)(void *inst, const void *alloc);
typedef void (*dxvk_pfn_destroy_surf_t)(void *inst, void *surf, const void *alloc);
typedef int  (*dxvk_pfn_enum_phys_t)(void *inst, uint32_t *count, void **pds);
typedef void (*dxvk_pfn_get_props_t)(void *pd, dxvk_vk_pd_props_t *props);
typedef void (*dxvk_pfn_get_feats2_t)(void *pd, dxvk_vk_pd_features2_t *f2);

static const char *const kDxvkInstExts[1] = { "VK_KHR_surface" };

struct p_dxvk_session {
    struct bs_nibbler       *nibbler;
    bs_lock_t                lock;
    const p_vk_service_v1_t *bound_vk;
    p_vk_khronos_bridge_v1_t bridge;
    void                    *vk_instance;
    void                    *vk_surface;
    uint32_t                 ref_count;
    uint32_t                 sessions_opened;
    uint32_t                 probed_once;
    uint32_t                 vk_api_version;
    uint32_t                 dxvk_ext_mask;
    char                     vk_device_name[128];
};

static int sess_bridge_valid(const p_vk_khronos_bridge_v1_t *b) {
    return (b && b->size >= (uint32_t)sizeof(*b) &&
            b->abi_version == P_VK_KHRONOS_BRIDGE_ABI_V1 &&
            b->get_instance_proc_addr && b->create_borrowed_instance &&
            b->create_host_surface && b->bridge_ctx) ? 1 : 0;
}

static void sess_copy_cstr(char *dst, size_t dst_cap, const char *src) {
    if (!dst || dst_cap == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_cap) n = dst_cap - 1u;
    if (n > 0u) (void)bs_mem_copy(NULL, dst, dst_cap, src, n);
    dst[n] = '\0';
}

static void sess_probe_vk_instance(const p_vk_khronos_bridge_v1_t *b, void *inst,
                                   uint32_t *out_api, uint32_t *out_mask,
                                   char *out_name, size_t out_name_cap) {
    *out_api  = 0u;
    *out_mask = 0u;
    if (out_name && out_name_cap > 0u) out_name[0] = '\0';
    if (!b || !b->get_instance_proc_addr || !inst) return;

    dxvk_pfn_enum_phys_t  enum_phys  = (dxvk_pfn_enum_phys_t)b->get_instance_proc_addr(inst, "vkEnumeratePhysicalDevices");
    dxvk_pfn_get_props_t  get_props  = (dxvk_pfn_get_props_t)b->get_instance_proc_addr(inst, "vkGetPhysicalDeviceProperties");
    dxvk_pfn_get_feats2_t get_feats2 = (dxvk_pfn_get_feats2_t)b->get_instance_proc_addr(inst, "vkGetPhysicalDeviceFeatures2");
    if (!enum_phys || !get_props || !get_feats2) return;

    uint32_t cnt = 1u;
    void *pd = NULL;
    if (enum_phys(inst, &cnt, &pd) != DXVK_VK_SUCCESS || cnt == 0u || !pd) return;

    dxvk_vk_pd_props_t props;
    (void)bs_mem_zero(NULL, &props, sizeof(props));
    get_props(pd, &props);
    *out_api = props.apiVersion;
    sess_copy_cstr(out_name, out_name_cap, props.deviceName);

    dxvk_vk_xfb_feat_t xfb;
    dxvk_vk_rob2_feat_t rob2;
    dxvk_vk_dce_feat_t dce;
    dxvk_vk_pd_features2_t f2;
    (void)bs_mem_zero(NULL, &xfb, sizeof(xfb));
    (void)bs_mem_zero(NULL, &rob2, sizeof(rob2));
    (void)bs_mem_zero(NULL, &dce, sizeof(dce));
    (void)bs_mem_zero(NULL, &f2, sizeof(f2));
    xfb.sType  = DXVK_VK_STYPE_TRANSFORM_FEEDBACK_FEAT;
    rob2.sType = DXVK_VK_STYPE_ROBUSTNESS_2_FEAT;
    rob2.pNext = &xfb;
    dce.sType  = DXVK_VK_STYPE_DEPTH_CLIP_ENABLE_FEAT;
    dce.pNext  = &rob2;
    f2.sType   = DXVK_VK_STYPE_PHYS_DEV_FEATURES_2;
    f2.pNext   = &dce;
    get_feats2(pd, &f2);

    uint32_t mask = 0u;
    if (dce.depthClipEnable)     mask |= P_DXVK_EXT_DEPTH_CLIP_ENABLE;
    if (rob2.robustBufferAccess2) mask |= P_DXVK_EXT_ROBUSTNESS2_BUF;
    if (rob2.nullDescriptor)     mask |= P_DXVK_EXT_NULL_DESCRIPTOR;
    if (xfb.transformFeedback)   mask |= P_DXVK_EXT_TRANSFORM_FEEDBACK;
    if (xfb.geometryStreams)     mask |= P_DXVK_EXT_GEOMETRY_STREAMS;
    *out_mask = mask;
}

static void sess_destroy_vk_handles(const p_vk_khronos_bridge_v1_t *b, void *inst, void *surf) {
    if (!b || !b->get_instance_proc_addr || !inst) return;
    if (surf) {
        dxvk_pfn_destroy_surf_t ds =
            (dxvk_pfn_destroy_surf_t)b->get_instance_proc_addr(inst, "vkDestroySurfaceKHR");
        if (ds) ds(inst, surf, NULL);
    }
    dxvk_pfn_destroy_inst_t di =
        (dxvk_pfn_destroy_inst_t)b->get_instance_proc_addr(inst, "vkDestroyInstance");
    if (di) di(inst, NULL);
}

static void sess_fill_env_locked(const p_dxvk_session_t *s, p_dxvk_vk_env_v1_t *out) {
    (void)bs_mem_zero(NULL, out, sizeof(*out));
    out->size                     = (uint32_t)sizeof(*out);
    out->abi_version              = P_DXVK_ABI_V1;
    out->bridge_ctx               = s->bridge.bridge_ctx;
    out->vk_instance              = s->vk_instance;
    out->vk_surface               = s->vk_surface;
    out->get_instance_proc_addr   = s->bridge.get_instance_proc_addr;
    out->create_borrowed_instance = s->bridge.create_borrowed_instance;
    out->create_host_surface      = s->bridge.create_host_surface;
    out->enabled_extensions       = kDxvkInstExts;
    out->enabled_extension_count  = 1u;
    out->vk_api_version           = s->vk_api_version;
    out->dxvk_ext_mask            = s->dxvk_ext_mask;
}

p_dxvk_session_t *p_dxvk_session_create(struct bs_nibbler *nibbler) {
    p_dxvk_session_t *s = (p_dxvk_session_t *)bs_mem_host_calloc(NULL, 1u, sizeof(*s));
    if (!s) return NULL;
    s->nibbler = nibbler;
    s->lock    = (bs_lock_t)BS_LOCK_INIT;
    return s;
}

void p_dxvk_session_force_close(p_dxvk_session_t *s, const p_vk_service_v1_t *live_vk_or_null) {
    if (!s) return;
    bs_lock_lock(&s->lock);
    p_vk_khronos_bridge_v1_t b = s->bridge;
    const p_vk_service_v1_t *bvk = s->bound_vk;
    void *inst = s->vk_instance;
    void *surf = s->vk_surface;
    s->vk_instance = NULL;
    s->vk_surface  = NULL;
    s->ref_count   = 0u;
    s->bound_vk    = NULL;
    (void)bs_mem_zero(NULL, &s->bridge, sizeof(s->bridge));
    bs_lock_unlock(&s->lock);

    if (inst && bvk && live_vk_or_null == bvk) {
        sess_destroy_vk_handles(&b, inst, surf);
    }
}

void p_dxvk_session_destroy(p_dxvk_session_t *s, const p_vk_service_v1_t *live_vk_or_null) {
    if (!s) return;
    p_dxvk_session_force_close(s, live_vk_or_null);
    bs_mem_host_free(NULL, s);
}

int p_dxvk_session_acquire(p_dxvk_session_t *s, const p_vk_service_v1_t *vk_svc,
                           p_dxvk_vk_env_v1_t *out_env) {
    if (!s || !out_env) return P_DXVK_ERR_INVALID;
    if (!vk_svc || !vk_svc->get_khronos_bridge) return P_DXVK_ERR_NO_VK;

    bs_lock_lock(&s->lock);
    if (s->vk_instance && s->bound_vk == vk_svc) {
        s->ref_count++;
        sess_fill_env_locked(s, out_env);
        bs_lock_unlock(&s->lock);
        return P_DXVK_OK;
    }
    bs_lock_unlock(&s->lock);

    p_vk_khronos_bridge_v1_t b;
    (void)bs_mem_zero(NULL, &b, sizeof(b));
    int brc = vk_svc->get_khronos_bridge(vk_svc->ctx, &b);
    if (brc != BS_FORGE_OK || !sess_bridge_valid(&b)) {
        bs_nibbler_fault(s->nibbler, "patron.dxvk", BS_NIB_LEVEL_WARN, "vk_bridge_unavailable",
                         __func__, (uint32_t)brc, 0u, BS_NIB_FMT_I32, "rc", (uint32_t)brc);
        return P_DXVK_ERR_NO_VK;
    }

    dxvk_vk_app_info_t app;
    dxvk_vk_inst_ci_t ici;
    (void)bs_mem_zero(NULL, &app, sizeof(app));
    (void)bs_mem_zero(NULL, &ici, sizeof(ici));
    app.sType                   = DXVK_VK_STYPE_APP_INFO;
    app.pApplicationName        = "BlacksmithDXVK";
    app.pEngineName             = "patron_dxvk";
    app.apiVersion              = DXVK_VK_API_1_3;
    ici.sType                   = DXVK_VK_STYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo        = &app;
    ici.enabledExtensionCount   = 1u;
    ici.ppEnabledExtensionNames = kDxvkInstExts;

    void *inst = NULL;
    int irc = b.create_borrowed_instance(b.bridge_ctx, &ici, &inst);
    if (irc != DXVK_VK_SUCCESS || !inst) {
        bs_nibbler_fault(s->nibbler, "patron.dxvk", BS_NIB_LEVEL_ERROR, "vk_instance_fail",
                         __func__, (uint32_t)irc, 0u, BS_NIB_FMT_I32, "vk_rc", (uint32_t)irc);
        return P_DXVK_ERR_VK_FAIL;
    }

    uint32_t api_ver = 0u, ext_mask = 0u;
    char dev_name[128];
    sess_probe_vk_instance(&b, inst, &api_ver, &ext_mask, dev_name, sizeof(dev_name));

    void *surf = NULL;
    if (b.create_host_surface(b.bridge_ctx, inst, &surf) != DXVK_VK_SUCCESS) {
        surf = NULL;
    }

    bs_lock_lock(&s->lock);
    if (s->vk_instance && s->bound_vk == vk_svc) {
        s->ref_count++;
        sess_fill_env_locked(s, out_env);
        bs_lock_unlock(&s->lock);
        sess_destroy_vk_handles(&b, inst, surf);
        return P_DXVK_OK;
    }
    s->bound_vk       = vk_svc;
    s->bridge         = b;
    s->vk_instance    = inst;
    s->vk_surface     = surf;
    s->ref_count      = 1u;
    s->sessions_opened++;
    s->probed_once    = 1u;
    s->vk_api_version = api_ver;
    s->dxvk_ext_mask  = ext_mask;
    sess_copy_cstr(s->vk_device_name, sizeof(s->vk_device_name), dev_name);
    sess_fill_env_locked(s, out_env);
    bs_lock_unlock(&s->lock);
    return P_DXVK_OK;
}

int p_dxvk_session_release(p_dxvk_session_t *s, const p_vk_service_v1_t *live_vk_or_null) {
    if (!s) return P_DXVK_ERR_INVALID;
    bs_lock_lock(&s->lock);
    if (s->ref_count == 0u) {
        bs_lock_unlock(&s->lock);
        return P_DXVK_ERR_STATE;
    }
    s->ref_count--;
    if (s->ref_count > 0u) {
        bs_lock_unlock(&s->lock);
        return P_DXVK_OK;
    }
    p_vk_khronos_bridge_v1_t b = s->bridge;
    const p_vk_service_v1_t *bvk = s->bound_vk;
    void *inst = s->vk_instance;
    void *surf = s->vk_surface;
    s->vk_instance = NULL;
    s->vk_surface  = NULL;
    s->bound_vk    = NULL;
    (void)bs_mem_zero(NULL, &s->bridge, sizeof(s->bridge));
    bs_lock_unlock(&s->lock);

    if (inst && bvk && live_vk_or_null == bvk) {
        sess_destroy_vk_handles(&b, inst, surf);
    }
    return P_DXVK_OK;
}

void p_dxvk_session_fill_status(p_dxvk_session_t *s, const p_vk_service_v1_t *live_vk_or_null,
                                p_dxvk_status_t *out) {
    if (!s || !out) return;
    int need_probe = 0;
    bs_lock_lock(&s->lock);
    if (!s->probed_once && live_vk_or_null && live_vk_or_null->get_khronos_bridge) {
        need_probe = 1;
    }
    bs_lock_unlock(&s->lock);

    if (need_probe) {
        p_dxvk_vk_env_v1_t tmp;
        if (p_dxvk_session_acquire(s, live_vk_or_null, &tmp) == P_DXVK_OK) {
            (void)p_dxvk_session_release(s, live_vk_or_null);
        }
    }

    bs_lock_lock(&s->lock);
    out->vk_bridge_ready   = (live_vk_or_null && live_vk_or_null->get_khronos_bridge) ? 1u : 0u;
    out->vk_session_active = (s->vk_instance != NULL && s->ref_count > 0u) ? 1u : 0u;
    out->vk_api_version    = s->vk_api_version;
    out->vk_dxvk_ext_mask  = s->dxvk_ext_mask;
    out->sessions_opened   = s->sessions_opened;
    sess_copy_cstr(out->vk_device_name, sizeof(out->vk_device_name), s->vk_device_name);
    bs_lock_unlock(&s->lock);
}
