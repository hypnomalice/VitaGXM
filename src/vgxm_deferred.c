/* SPDX-License-Identifier: MIT */
#include "vgxm_internal.h"

struct VgxmDeferredContext {
    SceGxmContext      *ctx;
    void               *host_mem;
    VgxmGpuBlock        slot_mem[VGXM_FB_COUNT];
    uint32_t            vdm_bytes;
    uint32_t            vertex_bytes;
    uint32_t            fragment_bytes;
    uint32_t            transient_bytes;
    uint32_t            slot;
    size_t              vdm_off;
    size_t              vertex_off;
    size_t              fragment_off;
    size_t              transient_off;
    bool                recording;
    const VgxmPipeline *bound_pipe;
    VgxmPassShadow      shadow;
};

static void *slab_alloc(uint8_t *base, size_t *off, size_t cap, SceSize req, SceSize *out_size) {
    size_t aligned = vgxm_align_up(*off, 64u);
    if (aligned >= cap) {
        if (out_size) *out_size = 0u;
        return NULL;
    }
    size_t avail = cap - aligned;
    if (avail < (size_t)req) {
        if (out_size) *out_size = 0u;
        return NULL;
    }
    /* Hand out up to 32 KiB (or requested size if larger) to minimize callback round-trips */
    size_t grant = (size_t)req;
    if (grant < 32u * 1024u) grant = 32u * 1024u;
    if (grant > avail) grant = avail;
    *off = aligned + grant;
    if (out_size) *out_size = (SceSize)grant;
    return base + aligned;
}

static void *dctx_vdm_cb(void *args, SceSize req, SceSize *out_size) {
    VgxmDeferredContext *d = (VgxmDeferredContext *)args;
    uint8_t *base = (uint8_t *)d->slot_mem[d->slot].ptr;
    return slab_alloc(base, &d->vdm_off, d->vdm_bytes, req, out_size);
}

static void *dctx_vertex_cb(void *args, SceSize req, SceSize *out_size) {
    VgxmDeferredContext *d = (VgxmDeferredContext *)args;
    uint8_t *base = (uint8_t *)d->slot_mem[d->slot].ptr + d->vdm_bytes;
    return slab_alloc(base, &d->vertex_off, d->vertex_bytes, req, out_size);
}

static void *dctx_fragment_cb(void *args, SceSize req, SceSize *out_size) {
    VgxmDeferredContext *d = (VgxmDeferredContext *)args;
    uint8_t *base = (uint8_t *)d->slot_mem[d->slot].ptr + d->vdm_bytes + d->vertex_bytes;
    return slab_alloc(base, &d->fragment_off, d->fragment_bytes, req, out_size);
}

void vgxm_deferred_desc_defaults(VgxmDeferredDesc *desc) {
    if (!desc) return;
    memset(desc, 0, sizeof(*desc));
    desc->vdm_bytes       = 64u * 1024u;
    desc->vertex_bytes    = 512u * 1024u;
    desc->fragment_bytes  = 256u * 1024u;
    desc->transient_bytes = 1024u * 1024u;
}

VgxmDeferredContext *vgxm_deferred_create(const VgxmDeferredDesc *user_desc) {
    if (!g_vgxm.initialized) {
        vgxm_report_error(VGXM_ERR_NOT_INIT, "vgxm_deferred_create", "VitaGXM not initialized");
        return NULL;
    }

    VgxmDeferredDesc d;
    vgxm_deferred_desc_defaults(&d);
    if (user_desc) {
        if (user_desc->vdm_bytes)       d.vdm_bytes       = user_desc->vdm_bytes;
        if (user_desc->vertex_bytes)    d.vertex_bytes    = user_desc->vertex_bytes;
        if (user_desc->fragment_bytes)  d.fragment_bytes  = user_desc->fragment_bytes;
        if (user_desc->transient_bytes) d.transient_bytes = user_desc->transient_bytes;
    }

    VgxmDeferredContext *dctx = (VgxmDeferredContext *)calloc(1, sizeof(VgxmDeferredContext));
    if (!dctx) return NULL;

    dctx->vdm_bytes       = (uint32_t)vgxm_align_up(d.vdm_bytes, 4096u);
    dctx->vertex_bytes    = (uint32_t)vgxm_align_up(d.vertex_bytes, 4096u);
    dctx->fragment_bytes  = (uint32_t)vgxm_align_up(d.fragment_bytes, 4096u);
    dctx->transient_bytes = (uint32_t)vgxm_align_up(d.transient_bytes, 4096u);

    size_t slot_total = (size_t)dctx->vdm_bytes + dctx->vertex_bytes +
                        dctx->fragment_bytes + dctx->transient_bytes;

    for (uint32_t i = 0; i < VGXM_FB_COUNT; ++i) {
        if (vgxm_block_alloc(&dctx->slot_mem[i], slot_total, VGXM_BLOCK_LPDDR,
                             SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) != VGXM_OK) {
            for (uint32_t j = 0; j < i; ++j) vgxm_block_free(&dctx->slot_mem[j]);
            free(dctx);
            return NULL;
        }
    }

    const size_t host_sz = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE * 2u;
    dctx->host_mem = malloc(host_sz);
    if (!dctx->host_mem) {
        for (uint32_t i = 0; i < VGXM_FB_COUNT; ++i) vgxm_block_free(&dctx->slot_mem[i]);
        free(dctx);
        return NULL;
    }

    SceGxmDeferredContextParams params;
    memset(&params, 0, sizeof(params));
    params.hostMem               = dctx->host_mem;
    params.hostMemSize           = host_sz;
    params.vdmCallback           = dctx_vdm_cb;
    params.vertexCallback        = dctx_vertex_cb;
    params.fragmentCallback      = dctx_fragment_cb;
    params.callbackData          = dctx;
    params.vdmRingBufferMem      = NULL;
    params.vdmRingBufferMemSize  = 0u;
    params.vertexRingBufferMem   = NULL;
    params.vertexRingBufferMemSize = 0u;
    params.fragmentRingBufferMem = NULL;
    params.fragmentRingBufferMemSize = 0u;

    if (sceGxmCreateDeferredContext(&params, &dctx->ctx) < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_deferred_create", "sceGxmCreateDeferredContext failed");
        free(dctx->host_mem);
        for (uint32_t i = 0; i < VGXM_FB_COUNT; ++i) vgxm_block_free(&dctx->slot_mem[i]);
        free(dctx);
        return NULL;
    }

    dctx->slot = VGXM_FB_COUNT - 1u; /* First begin() advances to slot 0 */
    return dctx;
}

static void deferred_free_now(void *obj) {
    VgxmDeferredContext *dctx = (VgxmDeferredContext *)obj;
    if (!dctx) return;
    if (dctx->ctx) sceGxmDestroyDeferredContext(dctx->ctx);
    free(dctx->host_mem);
    for (uint32_t i = 0; i < VGXM_FB_COUNT; ++i) {
        vgxm_block_free(&dctx->slot_mem[i]);
    }
    free(dctx);
}

void vgxm_deferred_destroy(VgxmDeferredContext *dctx) {
    if (!dctx) return;
    vgxm_defer(deferred_free_now, dctx);
}

VgxmResult vgxm_deferred_begin(VgxmDeferredContext *dctx) {
    if (!dctx || !dctx->ctx || dctx->recording) return VGXM_ERR_INVALID_ARG;

    dctx->slot = (dctx->slot + 1u) % VGXM_FB_COUNT;
    dctx->vdm_off = 0u;
    dctx->vertex_off = 0u;
    dctx->fragment_off = 0u;
    dctx->transient_off = 0u;
    dctx->bound_pipe = NULL;
    memset(&dctx->shadow, 0, sizeof(dctx->shadow));

    if (sceGxmBeginCommandList(dctx->ctx) < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_deferred_begin", "sceGxmBeginCommandList failed");
        return VGXM_ERR_GXM;
    }
    dctx->recording = true;
    return VGXM_OK;
}

VgxmResult vgxm_deferred_end(VgxmDeferredContext *dctx, VgxmCommandList *out_list) {
    if (!dctx || !dctx->ctx || !dctx->recording || !out_list) return VGXM_ERR_INVALID_ARG;
    memset(out_list, 0, sizeof(*out_list));
    int rc = sceGxmEndCommandList(dctx->ctx, &out_list->gxm_list);
    dctx->recording = false;
    if (rc < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_deferred_end", "sceGxmEndCommandList failed");
        return VGXM_ERR_GXM;
    }
    out_list->valid = true;
    return VGXM_OK;
}

/* SGX543 VDM hardware patches the tail return-link inside a SceGxmCommandList's
 * VDM buffer during sceGxmExecuteCommandList(). Re-executing the exact same
 * command list while an earlier frame is still in flight on the GPU corrupts
 * that return link and triggers a hard GPU fault. Track recently executed lists
 * so accidental reuse fails safely with VGXM_ERR_VALIDATION instead of crashing. */
#define VGXM_CMDLIST_INFLIGHT_CAP 32u

typedef struct {
    SceGxmCommandList list;
    uint64_t          frame;
    bool              used;
} VgxmInflightCmdList;

static VgxmInflightCmdList s_inflight_lists[VGXM_CMDLIST_INFLIGHT_CAP];
static uint32_t            s_inflight_cursor = 0u;

VgxmResult vgxm_execute_command_list(const VgxmCommandList *list) {
    if (!g_vgxm.initialized || !g_vgxm.in_pass) {
        vgxm_report_error(VGXM_ERR_VALIDATION, "vgxm_execute_command_list", "must be called inside an active pass");
        return VGXM_ERR_VALIDATION;
    }
    if (!list || !list->valid) return VGXM_ERR_INVALID_ARG;

    for (uint32_t i = 0u; i < VGXM_CMDLIST_INFLIGHT_CAP; ++i) {
        if (s_inflight_lists[i].used &&
            (g_vgxm.stats.frame_index - s_inflight_lists[i].frame) < VGXM_FB_COUNT &&
            memcmp(&s_inflight_lists[i].list, &list->gxm_list, sizeof(SceGxmCommandList)) == 0) {
            vgxm_report_error(VGXM_ERR_VALIDATION, "vgxm_execute_command_list",
                              "SceGxmCommandList cannot be re-executed while previous submission is in flight; record per-frame into triple-buffered VgxmDeferredCtx");
            return VGXM_ERR_VALIDATION;
        }
    }

    SceGxmCommandList tmp = list->gxm_list;
    int rc = sceGxmExecuteCommandList(g_vgxm.ctx, &tmp);
    /* Invalidate main pass shadow cache since the command list modified GPU state */
    vgxm_flush_state_cache();
    g_vgxm.bound_pipe = NULL;
    if (rc < 0) {
        vgxm_report_error(VGXM_ERR_GXM, "vgxm_execute_command_list", "sceGxmExecuteCommandList failed");
        return VGXM_ERR_GXM;
    }
    VgxmInflightCmdList *slot = &s_inflight_lists[s_inflight_cursor];
    slot->list  = list->gxm_list;
    slot->frame = g_vgxm.stats.frame_index;
    slot->used  = true;
    s_inflight_cursor = (s_inflight_cursor + 1u) % VGXM_CMDLIST_INFLIGHT_CAP;
    return VGXM_OK;
}

void *vgxm_dctx_alloc_transient(VgxmDeferredContext *dctx, size_t bytes, size_t align) {
    if (!dctx || bytes == 0u) return NULL;
    if (align < 16u) align = 16u;
    size_t aligned = vgxm_align_up(dctx->transient_off, align);
    if (aligned + bytes > dctx->transient_bytes) return NULL;
    uint8_t *base = (uint8_t *)dctx->slot_mem[dctx->slot].ptr +
                    dctx->vdm_bytes + dctx->vertex_bytes + dctx->fragment_bytes;
    dctx->transient_off = aligned + bytes;
    return base + aligned;
}

void vgxm_dctx_bind_pipeline(VgxmDeferredContext *dctx, const VgxmPipeline *pipe) {
    if (!dctx || !dctx->recording || !pipe) return;
    vgxm_ctx_bind_pipeline(dctx->ctx, &dctx->shadow, &dctx->bound_pipe, pipe, NULL);
}

void vgxm_dctx_set_cull(VgxmDeferredContext *dctx, VgxmCullMode cull) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_cull(dctx->ctx, &dctx->shadow, cull, NULL);
}

void vgxm_dctx_set_depth_state(VgxmDeferredContext *dctx, bool depth_test, bool depth_write, VgxmDepthFunc func) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_depth_state(dctx->ctx, &dctx->shadow, depth_test, depth_write, func, NULL);
}

void vgxm_dctx_set_depth_bias(VgxmDeferredContext *dctx, int32_t factor, int32_t units) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_depth_bias(dctx->ctx, &dctx->shadow, factor, units, NULL);
}

void vgxm_dctx_set_stencil_state(VgxmDeferredContext *dctx, const VgxmStencilDesc *stencil) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_stencil_state(dctx->ctx, &dctx->shadow, stencil, NULL);
}

void vgxm_dctx_set_stencil_ref(VgxmDeferredContext *dctx, uint8_t front_ref, uint8_t back_ref) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_stencil_ref(dctx->ctx, &dctx->shadow, front_ref, back_ref, NULL);
}

void vgxm_dctx_set_polygon_mode(VgxmDeferredContext *dctx, VgxmPolygonMode mode) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_polygon_mode(dctx->ctx, &dctx->shadow, mode, NULL);
}

void vgxm_dctx_set_line_width(VgxmDeferredContext *dctx, uint32_t width) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_line_width(dctx->ctx, &dctx->shadow, width, NULL);
}

void vgxm_dctx_set_viewport(VgxmDeferredContext *dctx, float x, float y, float w, float h, float zmin, float zmax) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_viewport(dctx->ctx, &dctx->shadow, x, y, w, h, zmin, zmax, NULL);
}

void vgxm_dctx_set_scissor(VgxmDeferredContext *dctx, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_set_scissor(dctx->ctx, &dctx->shadow, x, y, w, h, NULL);
}

void vgxm_dctx_bind_vertex_stream(VgxmDeferredContext *dctx, uint32_t stream_index, const void *ptr) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_bind_vertex_stream(dctx->ctx, &dctx->shadow, stream_index, ptr, NULL);
}

void vgxm_dctx_bind_texture(VgxmDeferredContext *dctx, uint32_t unit, const VgxmTexture *tex) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_bind_texture(dctx->ctx, &dctx->shadow, unit, tex, NULL);
}

void vgxm_dctx_bind_vertex_texture(VgxmDeferredContext *dctx, uint32_t unit, const VgxmTexture *tex) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_bind_vertex_texture(dctx->ctx, &dctx->shadow, unit, tex, NULL);
}

void vgxm_dctx_bind_vertex_ubo(VgxmDeferredContext *dctx, uint32_t buffer_index, const void *gpu_ptr) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_bind_vertex_ubo(dctx->ctx, &dctx->shadow, buffer_index, gpu_ptr, NULL);
}

void vgxm_dctx_bind_fragment_ubo(VgxmDeferredContext *dctx, uint32_t buffer_index, const void *gpu_ptr) {
    if (!dctx || !dctx->recording) return;
    vgxm_ctx_bind_fragment_ubo(dctx->ctx, &dctx->shadow, buffer_index, gpu_ptr, NULL);
}

void *vgxm_dctx_reserve_vertex_uniforms(VgxmDeferredContext *dctx) {
    if (!dctx || !dctx->recording || !dctx->bound_pipe) return NULL;
    if (dctx->shadow.precomp_vs_pipe) {
        vgxm_ctx_ensure_dynamic_vs(dctx->ctx, &dctx->shadow, dctx->bound_pipe);
    }
    void *buf = NULL;
    if (sceGxmReserveVertexDefaultUniformBuffer(dctx->ctx, &buf) < 0) return NULL;
    return buf;
}

void *vgxm_dctx_reserve_fragment_uniforms(VgxmDeferredContext *dctx) {
    if (!dctx || !dctx->recording || !dctx->bound_pipe) return NULL;
    if (dctx->shadow.precomp_fs_pipe) {
        vgxm_ctx_ensure_dynamic_fs(dctx->ctx, &dctx->shadow, dctx->bound_pipe);
    }
    void *buf = NULL;
    if (sceGxmReserveFragmentDefaultUniformBuffer(dctx->ctx, &buf) < 0) return NULL;
    return buf;
}

void vgxm_dctx_draw_indexed(VgxmDeferredContext *dctx, VgxmPrimitive prim, VgxmIndexType index_type,
                            const void *indices, uint32_t index_count) {
    if (!dctx || !dctx->recording || !indices || index_count == 0u) return;
    SceGxmIndexFormat fmt = (index_type == VGXM_INDEX_U32) ? SCE_GXM_INDEX_FORMAT_U32 : SCE_GXM_INDEX_FORMAT_U16;
    sceGxmDraw(dctx->ctx, vgxm_to_gxm_prim(prim), fmt, indices, index_count);
}

void vgxm_dctx_draw_instanced(VgxmDeferredContext *dctx, VgxmPrimitive prim, VgxmIndexType index_type,
                              const void *indices, uint32_t index_count, uint32_t instance_count) {
    if (!dctx || !dctx->recording || !indices || index_count == 0u || instance_count == 0u) return;
    SceGxmIndexFormat fmt = (index_type == VGXM_INDEX_U32) ? SCE_GXM_INDEX_FORMAT_U32 : SCE_GXM_INDEX_FORMAT_U16;
    sceGxmDrawInstanced(dctx->ctx, vgxm_to_gxm_prim(prim), fmt,
                        indices, index_count * instance_count, index_count);
}

void vgxm_dctx_draw(VgxmDeferredContext *dctx, VgxmPrimitive prim, uint32_t first_vertex, uint32_t vertex_count) {
    if (!dctx || !dctx->recording || vertex_count == 0u || !g_vgxm.seq_indices.ptr) return;
    const uint16_t *seq = (const uint16_t *)g_vgxm.seq_indices.ptr;
    if (first_vertex <= VGXM_SEQ_INDEX_COUNT && vertex_count <= VGXM_SEQ_INDEX_COUNT - first_vertex) {
        sceGxmDraw(dctx->ctx, vgxm_to_gxm_prim(prim), SCE_GXM_INDEX_FORMAT_U16, seq + first_vertex, vertex_count);
        return;
    }
    if (!dctx->bound_pipe) return;

    /* Chunk >65536 or high-offset non-indexed draws by rebasing per-vertex streams */
    const VgxmPipeline *p = dctx->bound_pipe;
    const void *saved[VGXM_MAX_STREAMS];
    memcpy(saved, dctx->shadow.streams, sizeof(saved));

    uint32_t step = (prim == VGXM_PRIM_TRIANGLES) ? 65535u :
                    (prim == VGXM_PRIM_LINES)     ? 65534u : 65536u;
    uint32_t remaining = vertex_count;
    uint32_t cur_first = first_vertex;

    while (remaining > 0u) {
        uint32_t chunk = (remaining > step) ? step : remaining;
        for (uint32_t i = 0; i < p->stream_count; ++i) {
            if (saved[i] && p->stream_strides[i] > 0u &&
                p->stream_index_source[i] != SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT &&
                p->stream_index_source[i] != SCE_GXM_INDEX_SOURCE_INSTANCE_32BIT) {
                const uint8_t *rebased = (const uint8_t *)saved[i] +
                                         (size_t)cur_first * p->stream_strides[i];
                sceGxmSetVertexStream(dctx->ctx, i, rebased);
            }
        }
        sceGxmDraw(dctx->ctx, vgxm_to_gxm_prim(prim), SCE_GXM_INDEX_FORMAT_U16, seq, chunk);
        cur_first += chunk;
        remaining -= chunk;
    }

    for (uint32_t i = 0; i < p->stream_count; ++i) {
        if (saved[i] && p->stream_strides[i] > 0u &&
            p->stream_index_source[i] != SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT &&
            p->stream_index_source[i] != SCE_GXM_INDEX_SOURCE_INSTANCE_32BIT) {
            sceGxmSetVertexStream(dctx->ctx, i, saved[i]);
        }
    }
}

SceGxmContext *vgxm_dctx_raw(VgxmDeferredContext *dctx) {
    return dctx ? dctx->ctx : NULL;
}
