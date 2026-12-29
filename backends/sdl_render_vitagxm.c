/* SPDX-License-Identifier: MIT */
#include "sdl_render_vitagxm.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define R2D_MAX_QUADS 2048u

typedef struct {
    float    x, y;
    float    u, v;
    uint32_t col;
} R2DVert;

struct VgxmR2DTexture {
    VgxmTexture     *tex;
    VgxmTarget      *target; /* Non-NULL if created with as_target=true */
    uint32_t         w, h;
    VgxmR2DBlendMode blend;
    uint32_t         mod_abgr;
};

struct VgxmR2D {
    VgxmShader      *vs;
    VgxmShader      *fs;
    VgxmPipeline    *pipes[4]; /* NONE, ALPHA, ADD, MOD */
    VgxmUniform      u_inv_size;
    VgxmTexture     *white_tex;

    R2DVert         *verts;
    uint16_t        *indices;
    uint32_t         quad_count;

    const VgxmTexture *cur_tex;
    VgxmR2DBlendMode   cur_pipe_blend;
    VgxmR2DBlendMode   draw_blend;
    uint32_t           draw_abgr;
    uint8_t            draw_r, draw_g, draw_b, draw_a;

    VgxmR2DTexture  *active_target;
    bool             pass_open;
    bool             frame_open;
    bool             clip_enabled;
    VgxmR2DRect      clip_rect;
};

static VgxmPipeline *make_r2d_pipe(const VgxmShader *vs, const VgxmShader *fs, VgxmBlendPreset blend) {
    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader   = vs;
    pd.fragment_shader = fs;
    pd.attrib_count    = 3u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, 2u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[2] = (VgxmVertexAttrib){ "a_col", 0, 4u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(R2DVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.blend       = blend;
    pd.depth_test  = false;
    pd.depth_write = false;
    pd.cull        = VGXM_CULL_NONE;
    return vgxm_pipeline_create(&pd);
}

VgxmR2D *vgxm_r2d_create(void) {
    VgxmR2D *r = (VgxmR2D *)calloc(1, sizeof(VgxmR2D));
    if (!r) return NULL;

    const void *vs_gxp = NULL, *fs_gxp = NULL;
    size_t vs_sz = 0u, fs_sz = 0u;
    vgxm_builtin_2d_shaders(&vs_gxp, &vs_sz, &fs_gxp, &fs_sz);

    r->vs = vgxm_shader_from_gxp(vs_gxp, vs_sz, VGXM_STAGE_VERTEX);
    r->fs = vgxm_shader_from_gxp(fs_gxp, fs_sz, VGXM_STAGE_FRAGMENT);
    if (!r->vs || !r->fs) {
        vgxm_r2d_destroy(r);
        return NULL;
    }

    r->pipes[VGXM_R2D_BLEND_NONE]  = make_r2d_pipe(r->vs, r->fs, VGXM_BLEND_NONE);
    r->pipes[VGXM_R2D_BLEND_ALPHA] = make_r2d_pipe(r->vs, r->fs, VGXM_BLEND_ALPHA);
    r->pipes[VGXM_R2D_BLEND_ADD]   = make_r2d_pipe(r->vs, r->fs, VGXM_BLEND_ADDITIVE);
    r->pipes[VGXM_R2D_BLEND_MOD]   = make_r2d_pipe(r->vs, r->fs, VGXM_BLEND_MULTIPLY);
    r->u_inv_size = vgxm_shader_uniform(r->vs, "u_inv_size");

    uint32_t white[16];
    for (int i = 0; i < 16; ++i) white[i] = 0xFFFFFFFFu;
    VgxmTextureDesc wd;
    memset(&wd, 0, sizeof(wd));
    wd.width = 4u; wd.height = 4u;
    wd.format = VGXM_TEX_RGBA8;
    wd.domain = VGXM_MEM_CDRAM;
    wd.initial_data = white;
    r->white_tex = vgxm_texture_create(&wd);

    r->verts   = (R2DVert *)malloc(R2D_MAX_QUADS * 4u * sizeof(R2DVert));
    r->indices = (uint16_t *)malloc(R2D_MAX_QUADS * 6u * sizeof(uint16_t));
    if (!r->pipes[0] || !r->pipes[1] || !r->pipes[2] || !r->pipes[3] ||
        !r->white_tex || !r->verts || !r->indices) {
        vgxm_r2d_destroy(r);
        return NULL;
    }

    for (uint32_t i = 0; i < R2D_MAX_QUADS; ++i) {
        uint16_t v = (uint16_t)(i * 4u);
        r->indices[i * 6u + 0u] = (uint16_t)(v + 0u);
        r->indices[i * 6u + 1u] = (uint16_t)(v + 1u);
        r->indices[i * 6u + 2u] = (uint16_t)(v + 2u);
        r->indices[i * 6u + 3u] = (uint16_t)(v + 0u);
        r->indices[i * 6u + 4u] = (uint16_t)(v + 2u);
        r->indices[i * 6u + 5u] = (uint16_t)(v + 3u);
    }

    r->draw_blend = VGXM_R2D_BLEND_ALPHA;
    r->draw_r = r->draw_g = r->draw_b = r->draw_a = 255u;
    r->draw_abgr = 0xFFFFFFFFu;
    return r;
}

void vgxm_r2d_destroy(VgxmR2D *r) {
    if (!r) return;
    free(r->verts);
    free(r->indices);
    if (r->white_tex) vgxm_texture_destroy(r->white_tex);
    for (int i = 0; i < 4; ++i) {
        if (r->pipes[i]) vgxm_pipeline_destroy(r->pipes[i]);
    }
    if (r->fs) vgxm_shader_destroy(r->fs);
    if (r->vs) vgxm_shader_destroy(r->vs);
    free(r);
}

VgxmR2DTexture *vgxm_r2d_create_texture(VgxmR2D *r, uint32_t w, uint32_t h,
                                        VgxmTextureFormat fmt, bool as_target) {
    (void)r;
    if (w == 0u || h == 0u) return NULL;
    VgxmR2DTexture *t = (VgxmR2DTexture *)calloc(1, sizeof(VgxmR2DTexture));
    if (!t) return NULL;
    t->w = w;
    t->h = h;
    t->blend = VGXM_R2D_BLEND_ALPHA;
    t->mod_abgr = 0xFFFFFFFFu;

    if (as_target) {
        VgxmTargetDesc td;
        vgxm_target_desc_defaults(&td, w, h);
        td.with_depth = false;
        td.color_format = (fmt == VGXM_TEX_RGB565) ? VGXM_COLOR_RGB565 : VGXM_COLOR_RGBA8;
        t->target = vgxm_target_create(&td);
        if (!t->target) { free(t); return NULL; }
    } else {
        VgxmTextureDesc td;
        memset(&td, 0, sizeof(td));
        td.width = w; td.height = h;
        td.format = fmt;
        td.domain = VGXM_MEM_CDRAM;
        td.swizzled = false;
        td.min_filter = VGXM_FILTER_LINEAR;
        td.mag_filter = VGXM_FILTER_LINEAR;
        td.wrap_u = VGXM_WRAP_CLAMP;
        td.wrap_v = VGXM_WRAP_CLAMP;
        t->tex = vgxm_texture_create(&td);
        if (!t->tex) { free(t); return NULL; }
    }
    return t;
}

void vgxm_r2d_destroy_texture(VgxmR2DTexture *tex) {
    if (!tex) return;
    if (tex->target) vgxm_target_destroy(tex->target);
    if (tex->tex)    vgxm_texture_destroy(tex->tex);
    free(tex);
}

const VgxmTexture *vgxm_r2d_texture_raw(const VgxmR2DTexture *tex) {
    if (!tex) return NULL;
    return tex->target ? vgxm_target_texture(tex->target) : tex->tex;
}

VgxmResult vgxm_r2d_update_texture(VgxmR2DTexture *tex, const void *pixels, uint32_t pitch_bytes) {
    if (!tex || !pixels || !tex->tex) return VGXM_ERR_INVALID_ARG;
    return vgxm_texture_update_rect(tex->tex, 0u, 0u, tex->w, tex->h, pixels, pitch_bytes);
}

void vgxm_r2d_set_texture_blend(VgxmR2DTexture *tex, VgxmR2DBlendMode mode) {
    if (tex) tex->blend = mode;
}

void vgxm_r2d_set_texture_color_mod(VgxmR2DTexture *tex, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    if (tex) tex->mod_abgr = vgxm_rgba8(cr, cg, cb, ca);
}

void vgxm_r2d_set_texture_filter(VgxmR2DTexture *tex, VgxmFilter filter) {
    if (!tex) return;
    if (tex->tex) vgxm_texture_set_sampler(tex->tex, filter, filter, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP);
}

static void r2d_target_size(const VgxmR2D *r, uint32_t *out_w, uint32_t *out_h) {
    if (r->active_target && r->active_target->target) {
        vgxm_target_size(r->active_target->target, out_w, out_h);
    } else {
        vgxm_get_render_resolution(out_w, out_h);
    }
}

static VgxmResult ensure_pass(VgxmR2D *r, const VgxmClear *clr) {
    if (!r->frame_open) {
        VgxmResult rc = vgxm_begin_frame();
        if (rc != VGXM_OK) return rc;
        r->frame_open = true;
    }
    if (!r->pass_open) {
        VgxmTarget *t = r->active_target ? r->active_target->target : NULL;
        VgxmResult rc = vgxm_begin_pass(t, clr);
        if (rc != VGXM_OK) return rc;
        r->pass_open = true;
    }
    return VGXM_OK;
}

void vgxm_r2d_set_draw_color(VgxmR2D *r, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
    if (!r) return;
    r->draw_r = cr; r->draw_g = cg; r->draw_b = cb; r->draw_a = ca;
    r->draw_abgr = vgxm_rgba8(cr, cg, cb, ca);
}

void vgxm_r2d_set_draw_blend_mode(VgxmR2D *r, VgxmR2DBlendMode mode) {
    if (r) r->draw_blend = mode;
}

VgxmResult vgxm_r2d_set_target(VgxmR2D *r, VgxmR2DTexture *target) {
    if (!r) return VGXM_ERR_INVALID_ARG;
    if (target && !target->target) return VGXM_ERR_INVALID_ARG;
    if (r->pass_open) {
        vgxm_r2d_flush(r);
        vgxm_end_pass();
        r->pass_open = false;
    }
    r->active_target = target;
    return VGXM_OK;
}

void vgxm_r2d_set_clip_rect(VgxmR2D *r, const VgxmR2DRect *clip) {
    if (!r) return;
    vgxm_r2d_flush(r);
    if (clip) {
        r->clip_enabled = true;
        r->clip_rect = *clip;
    } else {
        r->clip_enabled = false;
    }
}

VgxmResult vgxm_r2d_clear(VgxmR2D *r) {
    if (!r) return VGXM_ERR_INVALID_ARG;
    VgxmClear clr;
    memset(&clr, 0, sizeof(clr));
    clr.clear_color = true;
    clr.r = (float)r->draw_r / 255.0f;
    clr.g = (float)r->draw_g / 255.0f;
    clr.b = (float)r->draw_b / 255.0f;
    clr.a = (float)r->draw_a / 255.0f;

    if (r->pass_open) {
        vgxm_r2d_flush(r);
        vgxm_clear(&clr);
        return VGXM_OK;
    }
    return ensure_pass(r, &clr);
}

void vgxm_r2d_flush(VgxmR2D *r) {
    if (!r || r->quad_count == 0u || !r->pass_open) return;

    size_t vb_sz = (size_t)r->quad_count * 4u * sizeof(R2DVert);
    size_t ib_sz = (size_t)r->quad_count * 6u * sizeof(uint16_t);
    void *vb = vgxm_alloc_transient(vb_sz, 16u);
    void *ib = vgxm_alloc_transient(ib_sz, 16u);
    if (vb && ib) {
        memcpy(vb, r->verts, vb_sz);
        memcpy(ib, r->indices, ib_sz);

        uint32_t tw = 0u, th = 0u;
        r2d_target_size(r, &tw, &th);

        vgxm_bind_pipeline(r->pipes[(uint32_t)r->cur_pipe_blend & 3u]);
        vgxm_set_viewport(0.0f, 0.0f, (float)tw, (float)th, 0.0f, 1.0f);
        if (r->clip_enabled) {
            float rx = r->clip_rect.x;
            float ry = r->clip_rect.y;
            float rw = r->clip_rect.w;
            float rh = r->clip_rect.h;
            if (rx < 0.0f) { rw += rx; rx = 0.0f; }
            if (ry < 0.0f) { rh += ry; ry = 0.0f; }
            if (rw > 0.0f && rh > 0.0f) {
                vgxm_set_scissor((uint32_t)rx, (uint32_t)ry, (uint32_t)rw, (uint32_t)rh);
            } else {
                vgxm_set_scissor(0u, 0u, 0u, 0u);
            }
        } else {
            vgxm_set_scissor(0u, 0u, tw, th);
        }

        vgxm_bind_vertex_stream(0u, vb);
        vgxm_bind_texture(0u, r->cur_tex ? r->cur_tex : r->white_tex);

        float inv_sz[2] = { 1.0f / (float)tw, 1.0f / (float)th };
        void *vu = vgxm_reserve_vertex_uniforms();
        vgxm_uniform_write_fast(vu, r->u_inv_size, inv_sz, 2u);

        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, ib, r->quad_count * 6u);
    }
    r->quad_count = 0u;
}

static void push_r2d_quad(VgxmR2D *r, const VgxmTexture *tex, VgxmR2DBlendMode blend,
                          float x0, float y0, float u0, float v0,
                          float x1, float y1, float u1, float v1,
                          float x2, float y2, float u2, float v2,
                          float x3, float y3, float u3, float v3,
                          uint32_t abgr) {
    if (!r->pass_open && ensure_pass(r, NULL) != VGXM_OK) return;
    const VgxmTexture *t = tex ? tex : r->white_tex;
    if (((t != r->cur_tex || blend != r->cur_pipe_blend) && r->quad_count > 0u) ||
        r->quad_count >= R2D_MAX_QUADS) {
        vgxm_r2d_flush(r);
    }
    r->cur_tex = t;
    r->cur_pipe_blend = blend;

    R2DVert *v = &r->verts[r->quad_count * 4u];
    v[0] = (R2DVert){ x0, y0, u0, v0, abgr };
    v[1] = (R2DVert){ x1, y1, u1, v1, abgr };
    v[2] = (R2DVert){ x2, y2, u2, v2, abgr };
    v[3] = (R2DVert){ x3, y3, u3, v3, abgr };
    r->quad_count++;
}

void vgxm_r2d_fill_rect(VgxmR2D *r, const VgxmR2DRect *rect) {
    if (!r) return;
    float x = 0.0f, y = 0.0f, w, h;
    if (rect) {
        x = rect->x; y = rect->y; w = rect->w; h = rect->h;
    } else {
        uint32_t tw = 0u, th = 0u;
        r2d_target_size(r, &tw, &th);
        w = (float)tw; h = (float)th;
    }
    push_r2d_quad(r, r->white_tex, r->draw_blend,
                  x, y, 0.0f, 0.0f,
                  x + w, y, 1.0f, 0.0f,
                  x + w, y + h, 1.0f, 1.0f,
                  x, y + h, 0.0f, 1.0f,
                  r->draw_abgr);
}

void vgxm_r2d_draw_rect(VgxmR2D *r, const VgxmR2DRect *rect) {
    if (!r || !rect) return;
    VgxmR2DRect top    = { rect->x, rect->y, rect->w, 1.0f };
    VgxmR2DRect bottom = { rect->x, rect->y + rect->h - 1.0f, rect->w, 1.0f };
    VgxmR2DRect left   = { rect->x, rect->y, 1.0f, rect->h };
    VgxmR2DRect right  = { rect->x + rect->w - 1.0f, rect->y, 1.0f, rect->h };
    vgxm_r2d_fill_rect(r, &top);
    vgxm_r2d_fill_rect(r, &bottom);
    vgxm_r2d_fill_rect(r, &left);
    vgxm_r2d_fill_rect(r, &right);
}

void vgxm_r2d_draw_line(VgxmR2D *r, float x0, float y0, float x1, float y1) {
    if (!r) return;
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-4f) return;
    float nx = (-dy / len) * 0.5f;
    float ny = ( dx / len) * 0.5f;
    push_r2d_quad(r, r->white_tex, r->draw_blend,
                  x0 + nx, y0 + ny, 0.0f, 0.0f,
                  x1 + nx, y1 + ny, 1.0f, 0.0f,
                  x1 - nx, y1 - ny, 1.0f, 1.0f,
                  x0 - nx, y0 - ny, 0.0f, 1.0f,
                  r->draw_abgr);
}

void vgxm_r2d_copy_ex(VgxmR2D *r, const VgxmR2DTexture *tex,
                      const VgxmR2DRect *src, const VgxmR2DRect *dst,
                      float angle_deg, const VgxmR2DPoint *center, uint32_t flip) {
    if (!r || !tex) return;
    const VgxmTexture *raw = vgxm_r2d_texture_raw(tex);
    if (!raw) return;

    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
    if (src && tex->w > 0u && tex->h > 0u) {
        u0 = src->x / (float)tex->w;
        v0 = src->y / (float)tex->h;
        u1 = (src->x + src->w) / (float)tex->w;
        v1 = (src->y + src->h) / (float)tex->h;
    }
    if (flip & VGXM_R2D_FLIP_HORIZONTAL) { float tmp = u0; u0 = u1; u1 = tmp; }
    if (flip & VGXM_R2D_FLIP_VERTICAL)   { float tmp = v0; v0 = v1; v1 = tmp; }

    float dx = 0.0f, dy = 0.0f, dw, dh;
    if (dst) {
        dx = dst->x; dy = dst->y; dw = dst->w; dh = dst->h;
    } else {
        uint32_t tw = 0u, th = 0u;
        r2d_target_size(r, &tw, &th);
        dw = (float)tw; dh = (float)th;
    }

    if (angle_deg == 0.0f) {
        push_r2d_quad(r, raw, tex->blend,
                      dx,      dy,      u0, v0,
                      dx + dw, dy,      u1, v0,
                      dx + dw, dy + dh, u1, v1,
                      dx,      dy + dh, u0, v1,
                      tex->mod_abgr);
        return;
    }

    float ox = center ? center->x : (dw * 0.5f);
    float oy = center ? center->y : (dh * 0.5f);
    float rad = angle_deg * 0.01745329252f;
    float c = cosf(rad), s = sinf(rad);
    float px = dx + ox, py = dy + oy;
    float lx0 = -ox, ly0 = -oy, lx1 = dw - ox, ly1 = dh - oy;

    push_r2d_quad(r, raw, tex->blend,
                  px + lx0 * c - ly0 * s, py + lx0 * s + ly0 * c, u0, v0,
                  px + lx1 * c - ly0 * s, py + lx1 * s + ly0 * c, u1, v0,
                  px + lx1 * c - ly1 * s, py + lx1 * s + ly1 * c, u1, v1,
                  px + lx0 * c - ly1 * s, py + lx0 * s + ly1 * c, u0, v1,
                  tex->mod_abgr);
}

void vgxm_r2d_copy(VgxmR2D *r, const VgxmR2DTexture *tex,
                   const VgxmR2DRect *src, const VgxmR2DRect *dst) {
    vgxm_r2d_copy_ex(r, tex, src, dst, 0.0f, NULL, VGXM_R2D_FLIP_NONE);
}

VgxmResult vgxm_r2d_present(VgxmR2D *r) {
    if (!r) return VGXM_ERR_INVALID_ARG;
    if (r->pass_open) {
        vgxm_r2d_flush(r);
        vgxm_end_pass();
        r->pass_open = false;
    }
    if (r->frame_open) {
        r->frame_open = false;
        return vgxm_end_frame();
    }
    return VGXM_OK;
}
