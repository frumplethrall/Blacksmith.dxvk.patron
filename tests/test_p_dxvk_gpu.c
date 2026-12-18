/*
 * Blacksmith/patrons/patron_dxvk/tests/test_p_dxvk_gpu.c
 * Real-boundary native host GPU verification for Kind #5:
 *   patron_dxvk (dxvk.patron) over "vk.v1"'s borrowed Khronos Vulkan 1.4 bridge.
 *
 * Links STRICTLY against blacksmith.bsmith (zero libpatrons.a, zero
 * libbs_ingress.a, zero blacksmith_vk_icd.bsmith), dynamically loads dxvk.patron
 * and vk.patron in BOTH orders (dxvk.patron before vk.patron matching alphabetical Patrons/
 * scan, and vk.patron before dxvk.patron), verifies upgradeable "driver.d3d{9,10,11}" caps,
 * fail-closed missing-runtime guards, DIP DxvkInstanceImportInfo handoff executing
 * real Vulkan 1.4 GPU work on the EXACT SAME bs_core_t, and refcounted re-borrow.
 */
#include <vulkan/vulkan.h>

#include "bs_bellows_mem_ops.h"
#include "bs_bellows_os.h"
#include "bs_core.h"
#include "bs_shopkeep_host.h"
#include "p_dxvk_contract.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_fails = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (cond) {                                                            \
            printf("[PASS] ");                                                 \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
        } else {                                                               \
            fprintf(stderr, "[FAIL] ");                                        \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            g_fails++;                                                         \
        }                                                                      \
    } while (0)

static uint32_t find_host_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits) {
    const VkMemoryPropertyFlags want =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (uint32_t i = 0u; i < mp->memoryTypeCount; i++) {
        if ((bits & (1u << i)) != 0u && (mp->memoryTypes[i].propertyFlags & want) == want) return i;
    }
    return 0u;
}

static int run_vk_copy_on_env(bs_core_t *core, const p_dxvk_vk_env_v1_t *env,
                              uint32_t pattern_base, const char *tag) {
    if (!core || !env || !env->get_instance_proc_addr || !env->vk_instance) return -1;
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)(void *)env->get_instance_proc_addr;
    VkInstance inst = (VkInstance)env->vk_instance;

    PFN_vkGetDeviceProcAddr gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    PFN_vkEnumeratePhysicalDevices enum_pd =
        (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceMemoryProperties get_mp =
        (PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkCreateDevice create_dev = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    if (!gdpa || !enum_pd || !get_mp || !create_dev) return -1;

    uint32_t pd_cnt = 1u;
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    if (enum_pd(inst, &pd_cnt, &pd) != VK_SUCCESS || pd_cnt == 0u || !pd) return -1;

    const char *dev_exts[] = {
        "VK_KHR_swapchain", "VK_EXT_depth_clip_enable",
        "VK_EXT_robustness2", "VK_EXT_transform_feedback",
    };
    float qprio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = 0u,
        .queueCount       = 1u,
        .pQueuePriorities = &qprio,
    };
    VkDeviceCreateInfo dci = {
        .sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount    = 1u,
        .pQueueCreateInfos       = &qci,
        .enabledExtensionCount   = 4u,
        .ppEnabledExtensionNames = dev_exts,
    };
    VkDevice dev = VK_NULL_HANDLE;
    VkResult vr = create_dev(pd, &dci, NULL, &dev);
    CHECK(vr == VK_SUCCESS && dev != VK_NULL_HANDLE, "%s vkCreateDevice via dxvk env rc=%d", tag, (int)vr);
    if (vr != VK_SUCCESS || !dev) return -1;

    PFN_vkDestroyDevice destroy_dev       = (PFN_vkDestroyDevice)gdpa(dev, "vkDestroyDevice");
    PFN_vkGetDeviceQueue get_q            = (PFN_vkGetDeviceQueue)gdpa(dev, "vkGetDeviceQueue");
    PFN_vkDeviceWaitIdle wait_idle        = (PFN_vkDeviceWaitIdle)gdpa(dev, "vkDeviceWaitIdle");
    PFN_vkCreateBuffer create_buf         = (PFN_vkCreateBuffer)gdpa(dev, "vkCreateBuffer");
    PFN_vkDestroyBuffer destroy_buf       = (PFN_vkDestroyBuffer)gdpa(dev, "vkDestroyBuffer");
    PFN_vkGetBufferMemoryRequirements req = (PFN_vkGetBufferMemoryRequirements)gdpa(dev, "vkGetBufferMemoryRequirements");
    PFN_vkAllocateMemory alloc_mem        = (PFN_vkAllocateMemory)gdpa(dev, "vkAllocateMemory");
    PFN_vkFreeMemory free_mem             = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    PFN_vkBindBufferMemory bind_buf       = (PFN_vkBindBufferMemory)gdpa(dev, "vkBindBufferMemory");
    PFN_vkMapMemory map_mem               = (PFN_vkMapMemory)gdpa(dev, "vkMapMemory");
    PFN_vkUnmapMemory unmap_mem           = (PFN_vkUnmapMemory)gdpa(dev, "vkUnmapMemory");
    PFN_vkCreateCommandPool create_pool   = (PFN_vkCreateCommandPool)gdpa(dev, "vkCreateCommandPool");
    PFN_vkDestroyCommandPool destroy_pool = (PFN_vkDestroyCommandPool)gdpa(dev, "vkDestroyCommandPool");
    PFN_vkAllocateCommandBuffers alloc_cb = (PFN_vkAllocateCommandBuffers)gdpa(dev, "vkAllocateCommandBuffers");
    PFN_vkBeginCommandBuffer begin_cb     = (PFN_vkBeginCommandBuffer)gdpa(dev, "vkBeginCommandBuffer");
    PFN_vkEndCommandBuffer end_cb         = (PFN_vkEndCommandBuffer)gdpa(dev, "vkEndCommandBuffer");
    PFN_vkCmdCopyBuffer cmd_copy          = (PFN_vkCmdCopyBuffer)gdpa(dev, "vkCmdCopyBuffer");
    PFN_vkQueueSubmit queue_submit        = (PFN_vkQueueSubmit)gdpa(dev, "vkQueueSubmit");

    VkQueue q = VK_NULL_HANDLE;
    get_q(dev, 0u, 0u, &q);

    VkPhysicalDeviceMemoryProperties mp;
    (void)bs_mem_zero(NULL, &mp, sizeof(mp));
    get_mp(pd, &mp);

    const uint32_t kWords = 64u;
    const VkDeviceSize kBytes = (VkDeviceSize)(kWords * sizeof(uint32_t));
    VkBufferCreateInfo bci = {
        .sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size        = kBytes,
        .usage       = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkBuffer sb = VK_NULL_HANDLE, db = VK_NULL_HANDLE;
    (void)create_buf(dev, &bci, NULL, &sb);
    (void)create_buf(dev, &bci, NULL, &db);

    VkMemoryRequirements mr;
    (void)bs_mem_zero(NULL, &mr, sizeof(mr));
    req(dev, sb, &mr);
    VkMemoryAllocateInfo mai = {
        .sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize  = mr.size ? mr.size : kBytes,
        .memoryTypeIndex = find_host_mem_type(&mp, mr.memoryTypeBits),
    };
    VkDeviceMemory sm = VK_NULL_HANDLE, dm = VK_NULL_HANDLE;
    (void)alloc_mem(dev, &mai, NULL, &sm);
    (void)alloc_mem(dev, &mai, NULL, &dm);
    (void)bind_buf(dev, sb, sm, 0u);
    (void)bind_buf(dev, db, dm, 0u);

    void *sp = NULL, *dp = NULL;
    (void)map_mem(dev, sm, 0u, kBytes, 0u, &sp);
    (void)map_mem(dev, dm, 0u, kBytes, 0u, &dp);
    if (sp && dp) {
        uint32_t *su = (uint32_t *)sp;
        uint32_t *du = (uint32_t *)dp;
        for (uint32_t i = 0u; i < kWords; i++) {
            su[i] = pattern_base + i * 13u;
            du[i] = 0xBAD0BEEFu;
        }
    }

    bs_core_stats_t st0, st1;
    (void)bs_mem_zero(NULL, &st0, sizeof(st0));
    (void)bs_mem_zero(NULL, &st1, sizeof(st1));
    bs_core_get_stats(core, &st0);

    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo pci = {
        .sType            = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = 0u,
    };
    (void)create_pool(dev, &pci, NULL, &pool);
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = {
        .sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool        = pool,
        .level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1u,
    };
    (void)alloc_cb(dev, &cbai, &cb);
    VkCommandBufferBeginInfo bi = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    (void)begin_cb(cb, &bi);
    VkBufferCopy cpy = { 0u, 0u, kBytes };
    cmd_copy(cb, sb, db, 1u, &cpy);
    (void)end_cb(cb);

    VkSubmitInfo si = {
        .sType              = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1u,
        .pCommandBuffers    = &cb,
    };
    vr = queue_submit(q, 1u, &si, VK_NULL_HANDLE);
    VkResult wr = wait_idle(dev);

    uint32_t bad = 0u;
    if (dp) {
        const uint32_t *du = (const uint32_t *)dp;
        for (uint32_t i = 0u; i < kWords; i++) {
            if (du[i] != pattern_base + i * 13u) bad++;
        }
    } else {
        bad = kWords;
    }

    bs_core_flush_contracts(core);
    bs_core_get_stats(core, &st1);
    const uint64_t real_faults =
        st1.contract_stale_res + st1.contract_oob_bind + st1.contract_argbuf_bad +
        st1.contract_drops + st1.contract_manifest_mismatch +
        st1.contract_unbound_slots + st1.contract_leaks;
    const uint64_t non_lag =
        (st1.contract_violations >= st1.contract_station_lag)
            ? (st1.contract_violations - st1.contract_station_lag)
            : st1.contract_violations;

    CHECK(vr == VK_SUCCESS && wr == VK_SUCCESS && bad == 0u &&
          st1.frames_committed > st0.frames_committed && real_faults == 0ull && non_lag == 0ull,
          "%s GPU copy exact (%u/%u words, commits %llu -> %llu, faults=%llu)",
          tag, kWords - bad, kWords, (unsigned long long)st0.frames_committed,
          (unsigned long long)st1.frames_committed, (unsigned long long)non_lag);

    if (sp) unmap_mem(dev, sm);
    if (dp) unmap_mem(dev, dm);
    destroy_pool(dev, pool, NULL);
    destroy_buf(dev, sb, NULL);
    destroy_buf(dev, db, NULL);
    free_mem(dev, sm, NULL);
    free_mem(dev, dm, NULL);
    destroy_dev(dev, NULL);
    return (bad == 0u) ? 0 : -1;
}

/* ---- DIP Test Backend (simulating quarantined libdxvk_native handoff) ---- */

typedef struct test_dip_backend {
    bs_core_t         *core;
    p_dxvk_vk_env_v1_t bound_env;
    uint32_t           bind_calls;
    uint32_t           unbind_calls;
    uint32_t           shutdown_calls;
    uint32_t           dummy_handles[4];
} test_dip_backend_t;

static int dip_bind_env(void *vctx, const p_dxvk_vk_env_v1_t *env) {
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    if (!b || !env || !env->vk_instance || !env->get_instance_proc_addr) return P_DXVK_ERR_INVALID;
    b->bound_env = *env;
    b->bind_calls++;
    return P_DXVK_OK;
}

static void dip_unbind_env(void *vctx) {
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    if (!b) return;
    b->unbind_calls++;
    (void)bs_mem_zero(NULL, &b->bound_env, sizeof(b->bound_env));
}

static void *dip_get_proc(void *vctx, uint32_t api, const char *sym) {
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    if (!b || !sym || api >= P_DXVK_API_COUNT) return NULL;
    if (strcmp(sym, "D3D11CreateDevice") == 0) return &b->dummy_handles[3];
    return NULL;
}

static int dip_create_dxgi(void *vctx, uint32_t flags, const void *riid, void **out_fac) {
    (void)flags;
    (void)riid;
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    *out_fac = &b->dummy_handles[0];
    return P_DXVK_OK;
}

static int dip_create_d3d11(void *vctx, const p_dxvk_d3d11_desc_t *desc, void **out_dev,
                            uint32_t *out_fl, void **out_imm) {
    (void)desc;
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    if (!b || !b->bound_env.vk_instance) return P_DXVK_ERR_STATE;
    if (run_vk_copy_on_env(b->core, &b->bound_env, 0x22334400u, "D5 dip_d3d11") != 0) {
        return P_DXVK_ERR_FAILED;
    }
    *out_dev = &b->dummy_handles[3];
    if (out_fl) *out_fl = 0xB100u; /* D3D_FEATURE_LEVEL_11_1 */
    if (out_imm) *out_imm = &b->dummy_handles[3];
    return P_DXVK_OK;
}

static int dip_create_d3d10(void *vctx, const p_dxvk_d3d10_desc_t *desc, void **out_dev) {
    (void)desc;
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    *out_dev = &b->dummy_handles[2];
    return P_DXVK_OK;
}

static int dip_create_d3d9(void *vctx, uint32_t sdk_ver, uint32_t ex, void **out_d3d9) {
    (void)sdk_ver;
    (void)ex;
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    *out_d3d9 = &b->dummy_handles[1];
    return P_DXVK_OK;
}

static void dip_shutdown(void *vctx) {
    test_dip_backend_t *b = (test_dip_backend_t *)vctx;
    if (b) b->shutdown_calls++;
}

/* ---- Higher-Priority "driver.d3d11" Override Patron (proves upgradeable slot) ---- */

static int ovr_init(const bs_forge_services_v1_t *svc, void **out_ctx) {
    uint32_t *tok = (uint32_t *)bs_mem_host_calloc(NULL, 1u, sizeof(*tok));
    if (!tok) return BS_FORGE_ERR_NOMEM;
    *tok = 0xD3D11001u;
    bs_cap_desc_v1_t cap = {
        (uint32_t)sizeof(bs_cap_desc_v1_t), BS_CAP_DOMAIN_DRIVER,
        P_DXVK_CAP_D3D11, "native.d3d11.override", BS_CAP_VERSION(2u, 0u, 0u),
        BS_CAP_PRIO_DROPIN, 1u, 0u, tok
    };
    (void)svc->register_capability(svc->host_ctx, svc->self_service_id, &cap);
    *out_ctx = tok;
    return BS_FORGE_OK;
}

static void ovr_shutdown(void *ctx) {
    bs_mem_host_free(NULL, ctx);
}

static const bs_forge_services_contract_v1_t kOverrideD3D11Abi = {
    .size           = (uint32_t)sizeof(bs_forge_services_contract_v1_t),
    .abi_version    = BS_FORGE_ABI_VERSION,
    .service_id     = 0u,
    .name           = "test.d3d11.override.v1",
    .init           = ovr_init,
    .shutdown       = ovr_shutdown,
    .on_event       = NULL,
    .on_async_job   = NULL,
    .query_service  = NULL,
    .event_priority = BS_FORGE_PRIO_NORMAL,
};

static bs_host_t *create_headless_host(void) {
    bs_host_create_info_t hci;
    (void)bs_mem_zero(NULL, &hci, sizeof(hci));
    hci.size           = (uint32_t)sizeof(hci);
    hci.abi_version    = BS_HOST_ABI_VERSION;
    hci.width          = 64u;
    hci.height         = 64u;
    hci.window_mode    = BS_HOST_WINDOW_HEADLESS;
    hci.async_workers  = 2u;
    hci.uma_pool_bytes = 0u;
    return bs_host_create(&hci);
}

static void test_suite_a_dxvk_before_vk(const char *dxvk_dylib, const char *vk_dylib) {
    bs_host_t *host = create_headless_host();
    CHECK(host != NULL, "D0 bs_host_create (alphabetical load order: p_dxvk before p_vk)");
    if (!host) return;

    uint32_t dxvk_id = 0u;
    int rc = bs_host_load_plugin(host, dxvk_dylib, &dxvk_id);
    p_dxvk_service_v1_t *dxvk = (p_dxvk_service_v1_t *)bs_host_lookup_service(host, P_DXVK_SERVICE_NAME);
    bs_cap_info_v1_t c9, c10, c11;
    int r9  = bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D9, &c9);
    int r10 = bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D10, &c10);
    int r11 = bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D11, &c11);
    CHECK(rc == BS_FORGE_OK && dxvk_id == P_DXVK_PATRON_ID && dxvk != NULL &&
          r9 == BS_FORGE_OK && r10 == BS_FORGE_OK && r11 == BS_FORGE_OK &&
          c9.service_ptr == dxvk && c10.service_ptr == dxvk && c11.service_ptr == dxvk &&
          c11.priority == BS_CAP_PRIO_BUILTIN,
          "D1 loaded dxvk.patron first & published driver.d3d{9,10,11} at PRIO_BUILTIN");
    if (!dxvk) { bs_host_destroy(host); return; }

    p_dxvk_status_t st;
    (void)dxvk->get_status(dxvk->ctx, &st);
    p_dxvk_vk_env_v1_t env;
    int arc0 = dxvk->acquire_vk_env(dxvk->ctx, &env);
    void *dev0 = NULL;
    int drc0 = dxvk->create_d3d11_device(dxvk->ctx, NULL, &dev0, NULL, NULL);
    CHECK(st.vk_bridge_ready == 0u && st.vk_session_active == 0u && st.backend_loaded == 0u &&
          arc0 == P_DXVK_ERR_NO_VK && drc0 == P_DXVK_ERR_NO_VK,
          "D1b without vk.v1 fails closed cleanly (NO_VK=%d)", arc0);

    uint32_t vk_id = 0u;
    int vkrc = bs_host_load_plugin(host, vk_dylib, &vk_id);
    CHECK(vkrc == BS_FORGE_OK && vk_id != 0u, "D2 loaded vk.patron second rc=%d id=%u", vkrc, vk_id);

    (void)dxvk->get_status(dxvk->ctx, &st);
    CHECK(st.vk_bridge_ready == 1u && st.vk_session_active == 0u &&
          st.vk_api_version >= VK_API_VERSION_1_3 &&
          st.vk_dxvk_ext_mask == P_DXVK_EXT_ALL_REQUIRED &&
          st.sessions_opened >= 1u && st.vk_device_name[0] != '\0',
          "D2b lazy vk.v1 probe live (api=0x%x exts=0x%x dev=%s)",
          st.vk_api_version, st.vk_dxvk_ext_mask, st.vk_device_name);

    void *fac = NULL, *d11 = NULL, *d10 = NULL, *d9 = NULL;
    int nr_f  = dxvk->create_dxgi_factory(dxvk->ctx, 0u, NULL, &fac);
    int nr_11 = dxvk->create_d3d11_device(dxvk->ctx, NULL, &d11, NULL, NULL);
    int nr_10 = dxvk->create_d3d10_device(dxvk->ctx, NULL, &d10);
    int nr_9  = dxvk->create_d3d9(dxvk->ctx, 32u, 1u, &d9);
    void *gp0 = dxvk->get_proc_addr(dxvk->ctx, P_DXVK_API_D3D11, "D3D11CreateDevice");
    (void)dxvk->get_status(dxvk->ctx, &st);
    CHECK(nr_f == P_DXVK_ERR_NO_RUNTIME && nr_11 == P_DXVK_ERR_NO_RUNTIME &&
          nr_10 == P_DXVK_ERR_NO_RUNTIME && nr_9 == P_DXVK_ERR_NO_RUNTIME &&
          gp0 == NULL && st.vk_session_active == 0u,
          "D3 missing dxvk-native runtime fails closed (NO_RUNTIME, 0 leaked VkInstance)");

    int orc = bs_host_register_contract(host, &kOverrideD3D11Abi);
    bs_cap_info_v1_t o11, o9;
    (void)bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D11, &o11);
    (void)bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D9, &o9);
    CHECK(orc == BS_FORGE_OK && o11.priority == BS_CAP_PRIO_DROPIN &&
          o11.service_ptr != dxvk && o9.service_ptr == dxvk,
          "D4 upgradeable driver.d3d11 overridden by PRIO_DROPIN (driver.d3d9 kept on dxvk)");

    test_dip_backend_t dip;
    (void)bs_mem_zero(NULL, &dip, sizeof(dip));
    dip.core = bs_host_get_core(host);
    p_dxvk_backend_v1_t be = {
        .size                = (uint32_t)sizeof(p_dxvk_backend_v1_t),
        .abi_version         = P_DXVK_ABI_V1,
        .api_mask            = 0x0Fu,
        .ctx                 = &dip,
        .bind_vk_env         = dip_bind_env,
        .unbind_vk_env       = dip_unbind_env,
        .get_proc_addr       = dip_get_proc,
        .create_dxgi_factory = dip_create_dxgi,
        .create_d3d11_device = dip_create_d3d11,
        .create_d3d10_device = dip_create_d3d10,
        .create_d3d9         = dip_create_d3d9,
        .shutdown            = dip_shutdown,
    };
    int sbrc = dxvk->set_backend(dxvk->ctx, &be);
    uint32_t fl = 0u;
    void *imm = NULL;
    int cf   = dxvk->create_dxgi_factory(dxvk->ctx, 0u, NULL, &fac);
    int c11r = dxvk->create_d3d11_device(dxvk->ctx, NULL, &d11, &fl, &imm);
    int c10r = dxvk->create_d3d10_device(dxvk->ctx, NULL, &d10);
    int c9r  = dxvk->create_d3d9(dxvk->ctx, 32u, 1u, &d9);
    void *gp1 = dxvk->get_proc_addr(dxvk->ctx, P_DXVK_API_D3D11, "D3D11CreateDevice");
    (void)dxvk->get_status(dxvk->ctx, &st);
    CHECK(sbrc == P_DXVK_OK && cf == P_DXVK_OK && c11r == P_DXVK_OK && c10r == P_DXVK_OK &&
          c9r == P_DXVK_OK && fl == 0xB100u && imm != NULL && gp1 == &dip.dummy_handles[3] &&
          dip.bind_calls == 1u && dip.bound_env.vk_surface != NULL &&
          dip.bound_env.enabled_extension_count == 1u &&
          st.backend_loaded == 1u && st.vk_session_active == 1u && st.active_devices == 3u,
          "D5b DIP backend D3D9/10/11/DXGI + single bind_vk_env ok (devs=%u)", st.active_devices);

    /* D6: Tear down with p_vk registered AFTER p_dxvk (so p_vk shuts down FIRST). */
    bs_host_destroy(host);
    CHECK(dip.unbind_calls == 1u && dip.shutdown_calls == 1u,
          "D6 reverse-order teardown (p_vk before p_dxvk) clean (unbind=%u shut=%u)",
          dip.unbind_calls, dip.shutdown_calls);
}

static void test_suite_b_vk_before_dxvk_and_reborrow(const char *dxvk_dylib, const char *vk_dylib) {
    bs_host_t *host = create_headless_host();
    CHECK(host != NULL, "D7 bs_host_create (standard load order: p_vk before p_dxvk)");
    if (!host) return;

    uint32_t vk_id = 0u, dxvk_id = 0u;
    int r1 = bs_host_load_plugin(host, vk_dylib, &vk_id);
    int r2 = bs_host_load_plugin(host, dxvk_dylib, &dxvk_id);
    p_dxvk_service_v1_t *dxvk = (p_dxvk_service_v1_t *)bs_host_lookup_service(host, P_DXVK_SERVICE_NAME);
    CHECK(r1 == BS_FORGE_OK && r2 == BS_FORGE_OK && dxvk != NULL,
          "D7b loaded p_vk then p_dxvk ok");
    if (!dxvk) { bs_host_destroy(host); return; }

    p_dxvk_vk_env_v1_t e1, e2, e3;
    int a1 = dxvk->acquire_vk_env(dxvk->ctx, &e1);
    int a2 = dxvk->acquire_vk_env(dxvk->ctx, &e2);
    p_dxvk_status_t st;
    (void)dxvk->get_status(dxvk->ctx, &st);
    CHECK(a1 == P_DXVK_OK && a2 == P_DXVK_OK && e1.vk_instance != NULL &&
          e1.vk_instance == e2.vk_instance && st.vk_session_active == 1u,
          "D7c refcounted acquire_vk_env shares single borrowed VkInstance");

    int rel1 = dxvk->release_vk_env(dxvk->ctx);
    (void)dxvk->get_status(dxvk->ctx, &st);
    uint32_t active_mid = st.vk_session_active;
    int rel2 = dxvk->release_vk_env(dxvk->ctx);
    (void)dxvk->get_status(dxvk->ctx, &st);
    CHECK(rel1 == P_DXVK_OK && active_mid == 1u && rel2 == P_DXVK_OK && st.vk_session_active == 0u,
          "D7d refcount 2 -> 1 -> 0 cleanly closes borrowed VkInstance");

    int a3 = dxvk->acquire_vk_env(dxvk->ctx, &e3);
    CHECK(a3 == P_DXVK_OK && e3.vk_instance != NULL && e3.dxvk_ext_mask == P_DXVK_EXT_ALL_REQUIRED,
          "D7e re-acquired fresh borrowed VkInstance after release");
    if (a3 == P_DXVK_OK) {
        (void)run_vk_copy_on_env(bs_host_get_core(host), &e3, 0x77889900u, "D7f reborrow_gpu");
    }

    /* Leave e3 acquired so bs_host_destroy exercises p_dxvk shutdown BEFORE p_vk shutdown. */
    bs_host_destroy(host);
}

/* ---- Suite C: patrons.conf Load Authority + Disable Skip ---- */

static int fut_d3d10_init(const bs_forge_services_v1_t *svc, void **out_ctx) {
    uint32_t *tok = (uint32_t *)bs_mem_host_calloc(NULL, 1u, sizeof(*tok));
    if (!tok) return BS_FORGE_ERR_NOMEM;
    *tok = 0xD3D10AAAu;
    bs_cap_desc_v1_t cap = {
        (uint32_t)sizeof(bs_cap_desc_v1_t), BS_CAP_DOMAIN_DRIVER,
        P_DXVK_CAP_D3D10, "native.d3d10.future", BS_CAP_VERSION(1u, 0u, 0u),
        BS_CAP_PRIO_BUILTIN, 1u, 0u, tok
    };
    (void)svc->register_capability(svc->host_ctx, svc->self_service_id, &cap);
    *out_ctx = tok;
    return BS_FORGE_OK;
}

static void fut_d3d10_shutdown(void *ctx) { bs_mem_host_free(NULL, ctx); }

static const bs_forge_services_contract_v1_t kFutureD3D10Abi = {
    .size           = (uint32_t)sizeof(bs_forge_services_contract_v1_t),
    .abi_version    = BS_FORGE_ABI_VERSION,
    .service_id     = 0u,
    .name           = "d3d10.v1",
    .init           = fut_d3d10_init,
    .shutdown       = fut_d3d10_shutdown,
    .event_priority = BS_FORGE_PRIO_NORMAL,
    .display_name   = "Future Native D3D10 Patron",
};

static void test_suite_c_patrons_conf_authority(const char *dxvk_dylib, const char *vk_dylib,
                                                const char *patrons_dir) {
    const char *conf1 = "/tmp/bs_test_patrons_auth_1.conf";
    const char *text1 = "# Authority test\nvk\nd3d10\ndxvk\n";
    (void)bs_os_write_file_atomic(conf1, text1, strlen(text1));

    bs_host_create_info_t hci;
    (void)bs_mem_zero(NULL, &hci, sizeof(hci));
    hci.size              = (uint32_t)sizeof(hci);
    hci.abi_version       = BS_HOST_ABI_VERSION;
    hci.width             = 64u;
    hci.height            = 64u;
    hci.window_mode       = BS_HOST_WINDOW_HEADLESS;
    hci.async_workers     = 2u;
    hci.patrons_conf_path = conf1;
    bs_host_t *host = bs_host_create(&hci);
    CHECK(host != NULL, "D8 bs_host_create with patrons.conf (vk > d3d10 > dxvk)");
    if (host) {
        (void)bs_host_load_plugin(host, dxvk_dylib, NULL);
        (void)bs_host_load_plugin(host, vk_dylib, NULL);
        (void)bs_host_register_contract(host, &kFutureD3D10Abi);

        p_dxvk_service_v1_t *dxvk = (p_dxvk_service_v1_t *)bs_host_lookup_service(host, P_DXVK_SERVICE_NAME);
        bs_cap_info_v1_t r9, r10, r11, r10_flip;
        (void)bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D9, &r9);
        (void)bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D10, &r10);
        (void)bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D11, &r11);
        CHECK(dxvk != NULL && r9.service_ptr == dxvk && r11.service_ptr == dxvk &&
              r10.service_ptr != dxvk && *(uint32_t *)r10.service_ptr == 0xD3D10AAAu,
              "D8b patrons.conf routes DX10 -> d3d10 and DX9/DX11 -> dxvk");

        const char *flip[3] = { "vk", "dxvk", "d3d10" };
        int frc = bs_host_set_patron_authority(host, flip, 3u);
        (void)bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_DXVK_CAP_D3D10, &r10_flip);
        CHECK(frc == BS_FORGE_OK && r10_flip.service_ptr == dxvk,
              "D8c live reorder (vk > dxvk > d3d10) flips DX10 -> dxvk");
        bs_host_destroy(host);
    }
    (void)bs_os_unlink(conf1);

    if (patrons_dir && patrons_dir[0]) {
        const char *conf2 = "/tmp/bs_test_patrons_auth_2.conf";
        const char *text2 = "vk\n-dxvk\n-spotify\n-overlay\n-display\n-gdi\n-xess\n-fsr\n-dlss\n";
        (void)bs_os_write_file_atomic(conf2, text2, strlen(text2));
        hci.patrons_conf_path = conf2;
        hci.patrons_dir       = patrons_dir;
        bs_host_t *h2 = bs_host_create(&hci);
        CHECK(h2 != NULL &&
              bs_host_is_patron_disabled(h2, "dxvk.patron") == 1 &&
              bs_host_is_patron_disabled(h2, "p_dxvk.dylib") == 1 &&
              bs_host_lookup_service(h2, "vk.v1") != NULL &&
              bs_host_lookup_service(h2, P_DXVK_SERVICE_NAME) == NULL,
              "D8d patrons.conf -dxvk skips loading dxvk.patron from Patrons/ dir (vk.v1 loaded)");
        if (h2) bs_host_destroy(h2);
        (void)bs_os_unlink(conf2);
    }
}

int main(int argc, char **argv) {
    if (argc < 3 || !argv[1] || !argv[2]) {
        fprintf(stderr, "Usage: %s <path/to/dxvk.patron> <path/to/vk.patron> [patrons_dir]\n", argv[0]);
        return 2;
    }
    test_suite_a_dxvk_before_vk(argv[1], argv[2]);
    test_suite_b_vk_before_dxvk_and_reborrow(argv[1], argv[2]);
    test_suite_c_patrons_conf_authority(argv[1], argv[2], (argc >= 4) ? argv[3] : NULL);
    printf("P_DXVK_GPU: fails=%d\n", g_fails);
    return (g_fails == 0) ? 0 : 1;
}
