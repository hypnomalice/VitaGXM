/* SPDX-License-Identifier: MIT */
#ifndef VGXM_INTERNAL_H
#define VGXM_INTERNAL_H

#include <vitagxm/vitagxm.h>

#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/sysmodule.h>

#include <stdlib.h>
#include <string.h>

#define VGXM_FB_COUNT          3u
#define VGXM_DEFER_SLOTS       4u
#define VGXM_SEQ_INDEX_COUNT   65536u

typedef enum {
    VGXM_BLOCK_LPDDR = 0,
    VGXM_BLOCK_CDRAM = 1,
    VGXM_BLOCK_VUSSE = 2,
    VGXM_BLOCK_FUSSE = 3
} VgxmBlockKind;

typedef struct {
    SceUID        uid;
    void         *ptr;
    size_t        size;
    uint32_t      usse_offset;
    VgxmBlockKind kind;
} VgxmGpuBlock;

typedef struct VgxmPoolNode {
    size_t               offset;
    size_t               size;
    bool                 used;
    struct VgxmPoolNode *next;
} VgxmPoolNode;

typedef struct {
    VgxmGpuBlock  block;
    VgxmPoolNode *head;
    size_t        used_bytes;
} VgxmPool;

typedef struct {
    VgxmMemDomain domain;
    size_t        offset;
    size_t        size;
    void         *ptr;
} VgxmAlloc;

typedef void (*VgxmDeferredFn)(void *obj);

typedef struct VgxmDeferredItem {
    VgxmDeferredFn           fn;
    void                    *obj;
    struct VgxmDeferredItem *next;
} VgxmDeferredItem;

typedef struct {
    void *fb_addr;
} VgxmDisplayCallbackData;

struct VgxmBuffer {
    VgxmAlloc alloc;
    size_t    logical_size;
};

struct VgxmTexture {
    SceGxmTexture     gxm_tex;
    VgxmAlloc         alloc;
    VgxmAlloc         palette_alloc;
    uint32_t          width;
    uint32_t          height;
    uint32_t          stride;
    uint32_t          mip_levels;
    VgxmTextureFormat format;
    bool              swizzled;
    bool              pre_swizzled;
    bool              borrowed; /* true for VgxmTarget's color/depth texture views */
    VgxmFilter        min_filter;
    VgxmFilter        mag_filter;
    VgxmWrap          wrap_u;
    VgxmWrap          wrap_v;
};

struct VgxmTarget {
    uint32_t                  width;
    uint32_t                  height;
    uint32_t                  stride;
    bool                      has_color;
    bool                      with_depth;
    bool                      depth_sampleable;
    bool                      preserve_depth;
    SceGxmMultisampleMode     msaa;
    SceGxmRenderTarget       *rt;
    SceGxmColorSurface        color_surface;
    SceGxmDepthStencilSurface depth_surface;
    VgxmAlloc                 color_alloc;
    VgxmAlloc                 depth_alloc;
    VgxmTexture               color_tex;
    VgxmTexture               depth_tex;
};

struct VgxmShader {
    VgxmShaderStage       stage;
    SceGxmProgram        *program;       /* Owned aligned copy of .gxp bytes */
    SceGxmShaderPatcherId patcher_id;
};

typedef struct {
    uint64_t hash;
    uint32_t name_offset;
    uint32_t data_offset;
    uint32_t data_size;
    uint32_t reserved;
} VgxmBankEntry;

struct VgxmBank {
    uint8_t             *blob;
    size_t               size;
    uint32_t             count;
    const VgxmBankEntry *entries;
};

struct VgxmPipeline {
    SceGxmVertexProgram   *vprog;
    SceGxmFragmentProgram *fprog;
    bool                   depth_test;
    bool                   depth_write;
    VgxmDepthFunc          depth_func;
    VgxmCullMode           cull;
    VgxmStencilDesc        stencil;
    VgxmPolygonMode        polygon_mode;
    int32_t                depth_bias_factor;
    int32_t                depth_bias_units;
    uint32_t               line_width;
};

typedef struct {
    bool                 initialized;
    bool                 in_frame;
    bool                 in_pass;
    bool                 vsync;
    bool                 runtime_cg_ready;
    VgxmDesc             desc;

    SceGxmContext       *ctx;
    void                *ctx_host_mem;
    VgxmGpuBlock         vdm_ring;
    VgxmGpuBlock         vertex_ring;
    VgxmGpuBlock         fragment_ring;
    VgxmGpuBlock         fragment_usse_ring;

    SceGxmShaderPatcher *patcher;
    VgxmGpuBlock         patcher_buf;
    VgxmGpuBlock         patcher_vusse;
    VgxmGpuBlock         patcher_fusse;

    SceGxmRenderTarget  *display_rt;
    VgxmGpuBlock         fb_mem[VGXM_FB_COUNT];
    SceGxmColorSurface   fb_surf[VGXM_FB_COUNT];
    SceGxmSyncObject    *fb_sync[VGXM_FB_COUNT];
    VgxmGpuBlock         display_depth_mem;
    SceGxmDepthStencilSurface display_depth_surf;
    uint32_t             fb_back;
    uint32_t             fb_front;

    VgxmPool             cdram_pool;
    VgxmPool             lpddr_pool;

    VgxmGpuBlock         transient_mem[VGXM_FB_COUNT];
    size_t               transient_offset;
    uint32_t             transient_slot;

    VgxmGpuBlock         seq_indices;     /* 0..65535 u16 for non-indexed draws */

    /* Built-in fullscreen clear support */
    VgxmShader          *clear_vs_owned;
    VgxmShader          *clear_fs_owned;
    VgxmPipeline        *clear_pipe_color;
    VgxmPipeline        *clear_pipe_depth;
    VgxmPipeline        *clear_pipe_both;
    const SceGxmProgramParameter *clear_u_color;
    const SceGxmProgramParameter *clear_u_depth;
    VgxmAlloc            clear_quad_vbo;
    VgxmAlloc            clear_quad_ibo;

    /* Active pass state */
    VgxmTarget          *active_target;
    uint32_t             pass_w;
    uint32_t             pass_h;
    const VgxmPipeline  *bound_pipe;
    bool                 display_pass_rendered;

    /* Deferred GPU destruction ring */
    VgxmDeferredItem    *defer_ring[VGXM_DEFER_SLOTS];
    uint32_t             defer_slot;

    /* Telemetry */
    uint64_t             frame_start_us;
    VgxmStats            stats;
    VgxmStats            last_stats;
} VgxmState;

extern VgxmState g_vgxm;

/* Internal helpers */
size_t      vgxm_align_up(size_t value, size_t align);
VgxmResult  vgxm_block_alloc(VgxmGpuBlock *out, size_t size, VgxmBlockKind kind, uint32_t gxm_attribs);
void        vgxm_block_free(VgxmGpuBlock *blk);

VgxmResult  vgxm_pool_init(VgxmPool *pool, size_t size, VgxmMemDomain domain);
void        vgxm_pool_shutdown(VgxmPool *pool);
VgxmResult  vgxm_pool_alloc(VgxmMemDomain domain, size_t size, size_t align, VgxmAlloc *out);
void        vgxm_pool_free(VgxmAlloc *alloc);

void        vgxm_defer(VgxmDeferredFn fn, void *obj);
void        vgxm_defer_flush_slot(uint32_t slot);
void        vgxm_defer_flush_all(void);

VgxmResult  vgxm_clear_init_builtin(void);
VgxmResult  vgxm_clear_init_runtime_cg(void);
void        vgxm_clear_shutdown(void);
void        vgxm_clear_draw(const VgxmClear *clear);

SceGxmTextureAddrMode vgxm_to_gxm_wrap(VgxmWrap w);
SceGxmTextureFilter   vgxm_to_gxm_filter(VgxmFilter f);

#endif /* VGXM_INTERNAL_H */
