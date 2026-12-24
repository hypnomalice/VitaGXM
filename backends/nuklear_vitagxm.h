/* SPDX-License-Identifier: MIT */
#ifndef NK_VITAGXM_H
#define NK_VITAGXM_H

/*
 * Pure-C, Pure-MIT Nuklear Immediate-Mode GUI Backend for VitaGXM.
 *
 * Uses VitaGXM's embedded pure-MIT 2D shaders (zero external shader files, zero libshacccg,
 * zero C++ required). Include `nuklear.h` BEFORE this header and define
 * `NK_VITAGXM_IMPLEMENTATION` in one C/C++ translation unit.
 *
 * Usage:
 *   nk_vitagxm_init(&ctx);
 *   struct nk_font_atlas *atlas;
 *   nk_vitagxm_font_stash_begin(&atlas);
 *   // nk_font_atlas_add_default(atlas, 16.0f, NULL);
 *   nk_vitagxm_font_stash_end();
 *   ...
 *   // Inside render pass:
 *   nk_vitagxm_render(NK_ANTI_ALIASING_ON);
 *   ...
 *   nk_vitagxm_shutdown();
 */

#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float    pos[2];
    float    uv[2];
    uint32_t col; /* RGBA8 little-endian (matches NK_FORMAT_R8G8B8A8) */
} NkVgxmVertex;

VgxmResult nk_vitagxm_init(struct nk_context *ctx);
void       nk_vitagxm_shutdown(void);
void       nk_vitagxm_font_stash_begin(struct nk_font_atlas **atlas);
void       nk_vitagxm_font_stash_end(void);
void       nk_vitagxm_render(enum nk_anti_aliasing aa);

/** Helper to wrap any VgxmTexture* as a Nuklear nk_handle for nk_image(). */
static inline nk_handle nk_vitagxm_handle(const VgxmTexture *tex) {
    return nk_handle_ptr((void *)tex);
}

#ifdef NK_VITAGXM_IMPLEMENTATION

typedef struct {
    struct nk_context   *ctx;
    struct nk_font_atlas atlas;
    struct nk_buffer     cmds;
    struct nk_draw_null_texture null_tex;
    VgxmShader          *vs;
    VgxmShader          *fs;
    VgxmPipeline        *pipe;
    VgxmUniform          u_inv_size;
    VgxmTexture         *font_tex;
    bool                 initialized;
} NkVgxmState;

static NkVgxmState g_nk_vgxm;

VgxmResult nk_vitagxm_init(struct nk_context *ctx) {
    if (!ctx) return VGXM_ERR_INVALID_ARG;
    memset(&g_nk_vgxm, 0, sizeof(g_nk_vgxm));
    g_nk_vgxm.ctx = ctx;

    const void *vs_gxp = NULL, *fs_gxp = NULL;
    size_t vs_sz = 0u, fs_sz = 0u;
    vgxm_builtin_2d_shaders(&vs_gxp, &vs_sz, &fs_gxp, &fs_sz);

    g_nk_vgxm.vs = vgxm_shader_from_gxp(vs_gxp, vs_sz, VGXM_STAGE_VERTEX);
    g_nk_vgxm.fs = vgxm_shader_from_gxp(fs_gxp, fs_sz, VGXM_STAGE_FRAGMENT);
    if (!g_nk_vgxm.vs || !g_nk_vgxm.fs) {
        nk_vitagxm_shutdown();
        return VGXM_ERR_SHADER;
    }

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader   = g_nk_vgxm.vs;
    pd.fragment_shader = g_nk_vgxm.fs;
    pd.attrib_count    = 3u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, (uint16_t)offsetof(NkVgxmVertex, pos), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, (uint16_t)offsetof(NkVgxmVertex, uv),  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[2] = (VgxmVertexAttrib){ "a_col", 0, (uint16_t)offsetof(NkVgxmVertex, col), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(NkVgxmVertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.blend       = VGXM_BLEND_ALPHA;
    pd.depth_test  = false;
    pd.depth_write = false;
    pd.cull        = VGXM_CULL_NONE;

    g_nk_vgxm.pipe = vgxm_pipeline_create(&pd);
    g_nk_vgxm.u_inv_size = vgxm_shader_uniform(g_nk_vgxm.vs, "u_inv_size");
    if (!g_nk_vgxm.pipe) {
        nk_vitagxm_shutdown();
        return VGXM_ERR_GXM;
    }

    nk_buffer_init_default(&g_nk_vgxm.cmds);
    g_nk_vgxm.initialized = true;
    return VGXM_OK;
}

void nk_vitagxm_font_stash_begin(struct nk_font_atlas **atlas) {
    nk_font_atlas_init_default(&g_nk_vgxm.atlas);
    nk_font_atlas_begin(&g_nk_vgxm.atlas);
    if (atlas) *atlas = &g_nk_vgxm.atlas;
}

void nk_vitagxm_font_stash_end(void) {
    int w = 0, h = 0;
    const void *image = nk_font_atlas_bake(&g_nk_vgxm.atlas, &w, &h, NK_FONT_ATLAS_RGBA32);
    if (image && w > 0 && h > 0) {
        if (g_nk_vgxm.font_tex) vgxm_texture_destroy(g_nk_vgxm.font_tex);
        VgxmTextureDesc td;
        memset(&td, 0, sizeof(td));
        td.width        = (uint32_t)w;
        td.height       = (uint32_t)h;
        td.format       = VGXM_TEX_RGBA8;
        td.domain       = VGXM_MEM_CDRAM;
        td.swizzled     = true;
        td.min_filter   = VGXM_FILTER_LINEAR;
        td.mag_filter   = VGXM_FILTER_LINEAR;
        td.wrap_u       = VGXM_WRAP_CLAMP;
        td.wrap_v       = VGXM_WRAP_CLAMP;
        td.initial_data = image;
        g_nk_vgxm.font_tex = vgxm_texture_create(&td);
    }
    nk_font_atlas_end(&g_nk_vgxm.atlas, nk_handle_ptr(g_nk_vgxm.font_tex), &g_nk_vgxm.null_tex);
    if (g_nk_vgxm.atlas.default_font && g_nk_vgxm.ctx) {
        nk_style_set_font(g_nk_vgxm.ctx, &g_nk_vgxm.atlas.default_font->handle);
    }
}

void nk_vitagxm_render(enum nk_anti_aliasing aa) {
    if (!g_nk_vgxm.initialized || !g_nk_vgxm.ctx) return;

    static const struct nk_draw_vertex_layout_element layout[] = {
        { NK_VERTEX_POSITION, NK_FORMAT_FLOAT,    offsetof(NkVgxmVertex, pos) },
        { NK_VERTEX_TEXCOORD, NK_FORMAT_FLOAT,    offsetof(NkVgxmVertex, uv)  },
        { NK_VERTEX_COLOR,    NK_FORMAT_R8G8B8A8, offsetof(NkVgxmVertex, col) },
        { NK_VERTEX_LAYOUT_END }
    };

    struct nk_convert_config cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.vertex_layout        = layout;
    cfg.vertex_size          = sizeof(NkVgxmVertex);
    cfg.vertex_alignment     = NK_ALIGNOF(NkVgxmVertex);
    cfg.null                 = g_nk_vgxm.null_tex;
    cfg.circle_segment_count = 22;
    cfg.curve_segment_count  = 22;
    cfg.arc_segment_count    = 22;
    cfg.global_alpha         = 1.0f;
    cfg.shape_AA             = aa;
    cfg.line_AA              = aa;

    const size_t max_vb = 256u * 1024u;
    const size_t max_ib = 64u * 1024u;
    void *vb_mem = vgxm_alloc_transient(max_vb, 16u);
    void *ib_mem = vgxm_alloc_transient(max_ib, 16u);
    if (!vb_mem || !ib_mem) {
        nk_clear(g_nk_vgxm.ctx);
        return;
    }

    struct nk_buffer vbuf, ebuf;
    nk_buffer_init_fixed(&vbuf, vb_mem, max_vb);
    nk_buffer_init_fixed(&ebuf, ib_mem, max_ib);
    nk_convert(g_nk_vgxm.ctx, &g_nk_vgxm.cmds, &vbuf, &ebuf, &cfg);

    uint32_t rw = VGXM_DISPLAY_WIDTH, rh = VGXM_DISPLAY_HEIGHT;
    vgxm_get_render_resolution(&rw, &rh);

    vgxm_bind_pipeline(g_nk_vgxm.pipe);
    vgxm_set_viewport(0.0f, 0.0f, (float)rw, (float)rh, 0.0f, 1.0f);
    vgxm_bind_vertex_stream(0u, vb_mem);

    float inv_sz[2] = { 1.0f / (float)rw, 1.0f / (float)rh };
    void *vu = vgxm_reserve_vertex_uniforms();
    vgxm_uniform_write_fast(vu, g_nk_vgxm.u_inv_size, inv_sz, 2u);

    const uint16_t *indices = (const uint16_t *)ib_mem;
    uint32_t offset = 0u;
    const struct nk_draw_command *cmd;
    nk_draw_foreach(cmd, g_nk_vgxm.ctx, &g_nk_vgxm.cmds) {
        if (!cmd->elem_count) continue;
        const VgxmTexture *tex = (const VgxmTexture *)cmd->texture.ptr;
        if (!tex) tex = g_nk_vgxm.font_tex;
        if (tex) vgxm_bind_texture(0u, tex);

        int32_t sx = (int32_t)cmd->clip_rect.x;
        int32_t sy = (int32_t)cmd->clip_rect.y;
        int32_t sw = (int32_t)cmd->clip_rect.w;
        int32_t sh = (int32_t)cmd->clip_rect.h;
        if (sx < 0) { sw += sx; sx = 0; }
        if (sy < 0) { sh += sy; sy = 0; }
        if (sw > 0 && sh > 0) {
            vgxm_set_scissor((uint32_t)sx, (uint32_t)sy, (uint32_t)sw, (uint32_t)sh);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16,
                              indices + offset, (uint32_t)cmd->elem_count);
        }
        offset += (uint32_t)cmd->elem_count;
    }

    vgxm_set_scissor(0u, 0u, rw, rh);
    nk_clear(g_nk_vgxm.ctx);
    nk_buffer_clear(&g_nk_vgxm.cmds);
}

void nk_vitagxm_shutdown(void) {
    if (g_nk_vgxm.initialized) {
        nk_font_atlas_clear(&g_nk_vgxm.atlas);
        nk_buffer_free(&g_nk_vgxm.cmds);
    }
    if (g_nk_vgxm.font_tex) vgxm_texture_destroy(g_nk_vgxm.font_tex);
    if (g_nk_vgxm.pipe)     vgxm_pipeline_destroy(g_nk_vgxm.pipe);
    if (g_nk_vgxm.fs)       vgxm_shader_destroy(g_nk_vgxm.fs);
    if (g_nk_vgxm.vs)       vgxm_shader_destroy(g_nk_vgxm.vs);
    memset(&g_nk_vgxm, 0, sizeof(g_nk_vgxm));
}

#endif /* NK_VITAGXM_IMPLEMENTATION */

#ifdef __cplusplus
}
#endif

#endif /* NK_VITAGXM_H */
