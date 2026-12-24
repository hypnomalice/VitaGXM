/* SPDX-License-Identifier: MIT */
#include "vgxm_internal.h"

#define VGXM_SGX_CORES 4u

struct VgxmQueryPool {
    uint32_t  count;
    uint32_t  stride_bytes;
    VgxmAlloc alloc;
};

VgxmQueryPool *vgxm_query_pool_create(uint32_t count) {
    if (!g_vgxm.initialized || count == 0u) {
        vgxm_report_error(VGXM_ERR_INVALID_ARG, "vgxm_query_pool_create", "not initialized or count == 0");
        return NULL;
    }

    VgxmQueryPool *pool = (VgxmQueryPool *)calloc(1, sizeof(VgxmQueryPool));
    if (!pool) return NULL;

    /* Align each GPU core's slice to 64 bytes to avoid cross-core cache-line contention */
    pool->count = count;
    pool->stride_bytes = (uint32_t)vgxm_align_up((size_t)count * sizeof(uint32_t), 64u);
    size_t total_bytes = (size_t)pool->stride_bytes * VGXM_SGX_CORES;

    if (vgxm_pool_alloc(VGXM_MEM_LPDDR, total_bytes, 64u, &pool->alloc) != VGXM_OK) {
        free(pool);
        return NULL;
    }
    memset(pool->alloc.ptr, 0, total_bytes);
    return pool;
}

static void query_pool_free_now(void *obj) {
    VgxmQueryPool *pool = (VgxmQueryPool *)obj;
    if (!pool) return;
    vgxm_pool_free(&pool->alloc);
    free(pool);
}

void vgxm_query_pool_destroy(VgxmQueryPool *pool) {
    if (!pool) return;
    vgxm_defer(query_pool_free_now, pool);
}

VgxmResult vgxm_query_pool_bind(VgxmQueryPool *pool) {
    if (!g_vgxm.initialized) return VGXM_ERR_NOT_INIT;
    int rc = sceGxmSetVisibilityBuffer(g_vgxm.ctx,
                                       pool ? pool->alloc.ptr : NULL,
                                       pool ? pool->stride_bytes : 0u);
    if (rc < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_query_pool_bind", "sceGxmSetVisibilityBuffer failed");
        return VGXM_ERR_GXM;
    }
    return VGXM_OK;
}

void vgxm_query_pool_reset(VgxmQueryPool *pool) {
    if (!pool || !pool->alloc.ptr) return;
    memset(pool->alloc.ptr, 0, (size_t)pool->stride_bytes * VGXM_SGX_CORES);
}

void vgxm_query_pool_reset_index(VgxmQueryPool *pool, uint32_t index) {
    if (!pool || !pool->alloc.ptr || index >= pool->count) return;
    volatile uint32_t *base = (volatile uint32_t *)pool->alloc.ptr;
    const uint32_t stride_u32 = pool->stride_bytes / sizeof(uint32_t);
    for (uint32_t c = 0; c < VGXM_SGX_CORES; ++c) {
        base[c * stride_u32 + index] = 0u;
    }
}

void vgxm_query_begin(uint32_t index, VgxmQueryOp op) {
    if (!g_vgxm.in_pass) return;
    SceGxmVisibilityTestOp gop = (op == VGXM_QUERY_OP_SET)
                                     ? SCE_GXM_VISIBILITY_TEST_OP_SET
                                     : SCE_GXM_VISIBILITY_TEST_OP_INCREMENT;
    sceGxmSetFrontVisibilityTestIndex(g_vgxm.ctx, index);
    sceGxmSetBackVisibilityTestIndex(g_vgxm.ctx, index);
    sceGxmSetFrontVisibilityTestOp(g_vgxm.ctx, gop);
    sceGxmSetBackVisibilityTestOp(g_vgxm.ctx, gop);
    sceGxmSetFrontVisibilityTestEnable(g_vgxm.ctx, SCE_GXM_VISIBILITY_TEST_ENABLED);
    sceGxmSetBackVisibilityTestEnable(g_vgxm.ctx, SCE_GXM_VISIBILITY_TEST_ENABLED);
}

void vgxm_query_end(void) {
    if (!g_vgxm.in_pass) return;
    sceGxmSetFrontVisibilityTestEnable(g_vgxm.ctx, SCE_GXM_VISIBILITY_TEST_DISABLED);
    sceGxmSetBackVisibilityTestEnable(g_vgxm.ctx, SCE_GXM_VISIBILITY_TEST_DISABLED);
}

uint32_t vgxm_query_get_result(const VgxmQueryPool *pool, uint32_t index) {
    if (!pool || !pool->alloc.ptr || index >= pool->count) return 0u;
    const volatile uint32_t *base = (const volatile uint32_t *)pool->alloc.ptr;
    const uint32_t stride_u32 = pool->stride_bytes / sizeof(uint32_t);
    uint32_t total = 0u;
    for (uint32_t c = 0; c < VGXM_SGX_CORES; ++c) {
        total += base[c * stride_u32 + index];
    }
    return total;
}
