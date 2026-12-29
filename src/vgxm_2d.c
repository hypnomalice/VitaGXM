/* SPDX-License-Identifier: MIT */
#include <vitagxm/vitagxm_2d.h>
#include "vgxm_internal.h"
#include "vgxm_builtin_shaders.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

#define VGXM_2D_MAX_QUADS  1024u
#define VGXM_2D_BATCH_VERTS 1024u /* Direct transient batch capacity (256 quads / 341 tris = 20 KiB) */

typedef struct {
    float    x, y;
    float    u, v;
    uint32_t abgr;
} Vgxm2DVert;

typedef struct {
    bool               initialized;
    bool               in_batch;
    bool               batch_is_tris;
    VgxmShader        *vs;
    VgxmShader        *fs;
    VgxmPipeline      *pipe;
    VgxmUniform        u_inv_size;
    VgxmTexture       *white_tex;
    VgxmTexture       *font_tex;
    const VgxmTexture *cur_tex;
    VgxmBuffer        *ibo;
    /* Direct-to-transient vertex stream (eliminates CPU staging buffer & memcpy double-copy) */
    Vgxm2DVert        *vb_cur;
    uint32_t           vb_cap_verts;
    uint32_t           vert_count;
    uint32_t           ring_slot;
    size_t             ring_start_off;
    size_t             ring_end_off;
} Vgxm2DState;

static Vgxm2DState g_2d;

/*
 * Clean-room compact 5x7 ASCII bitmap font (glyphs 32..95, lowercase folds to uppercase).
 * Each glyph is 5 columns x 7 rows packed into 5 bytes (LSB = top row).
 */
static const uint8_t kFont5x7[64][5] = {
    {0x00,0x00,0x00,0x00,0x00}, /* ' ' */
    {0x00,0x00,0x5F,0x00,0x00}, /* '!' */
    {0x00,0x07,0x00,0x07,0x00}, /* '"' */
    {0x14,0x7F,0x14,0x7F,0x14}, /* '#' */
    {0x24,0x2A,0x7F,0x2A,0x12}, /* '$' */
    {0x23,0x13,0x08,0x64,0x62}, /* '%' */
    {0x36,0x49,0x55,0x22,0x50}, /* '&' */
    {0x00,0x05,0x03,0x00,0x00}, /* ''' */
    {0x00,0x1C,0x22,0x41,0x00}, /* '(' */
    {0x00,0x41,0x22,0x1C,0x00}, /* ')' */
    {0x14,0x08,0x3E,0x08,0x14}, /* '*' */
    {0x08,0x08,0x3E,0x08,0x08}, /* '+' */
    {0x00,0x50,0x30,0x00,0x00}, /* ',' */
    {0x08,0x08,0x08,0x08,0x08}, /* '-' */
    {0x00,0x60,0x60,0x00,0x00}, /* '.' */
    {0x20,0x10,0x08,0x04,0x02}, /* '/' */
    {0x3E,0x51,0x49,0x45,0x3E}, /* '0' */
    {0x00,0x42,0x7F,0x40,0x00}, /* '1' */
    {0x42,0x61,0x51,0x49,0x46}, /* '2' */
    {0x21,0x41,0x45,0x4B,0x31}, /* '3' */
    {0x18,0x14,0x12,0x7F,0x10}, /* '4' */
    {0x27,0x45,0x45,0x45,0x39}, /* '5' */
    {0x3C,0x4A,0x49,0x49,0x30}, /* '6' */
    {0x01,0x71,0x09,0x05,0x03}, /* '7' */
    {0x36,0x49,0x49,0x49,0x36}, /* '8' */
    {0x06,0x49,0x49,0x29,0x1E}, /* '9' */
    {0x00,0x36,0x36,0x00,0x00}, /* ':' */
    {0x00,0x56,0x36,0x00,0x00}, /* ';' */
    {0x08,0x14,0x22,0x41,0x00}, /* '<' */
    {0x14,0x14,0x14,0x14,0x14}, /* '=' */
    {0x00,0x41,0x22,0x14,0x08}, /* '>' */
    {0x02,0x01,0x51,0x09,0x06}, /* '?' */
    {0x32,0x49,0x79,0x41,0x3E}, /* '@' */
    {0x7E,0x11,0x11,0x11,0x7E}, /* 'A' */
    {0x7F,0x49,0x49,0x49,0x36}, /* 'B' */
    {0x3E,0x41,0x41,0x41,0x22}, /* 'C' */
    {0x7F,0x41,0x41,0x22,0x1C}, /* 'D' */
    {0x7F,0x49,0x49,0x49,0x41}, /* 'E' */
    {0x7F,0x09,0x09,0x09,0x01}, /* 'F' */
    {0x3E,0x41,0x49,0x49,0x7A}, /* 'G' */
    {0x7F,0x08,0x08,0x08,0x7F}, /* 'H' */
    {0x00,0x41,0x7F,0x41,0x00}, /* 'I' */
    {0x20,0x40,0x41,0x3F,0x01}, /* 'J' */
    {0x7F,0x08,0x14,0x22,0x41}, /* 'K' */
    {0x7F,0x40,0x40,0x40,0x40}, /* 'L' */
    {0x7F,0x02,0x0C,0x02,0x7F}, /* 'M' */
    {0x7F,0x04,0x08,0x10,0x7F}, /* 'N' */
    {0x3E,0x41,0x41,0x41,0x3E}, /* 'O' */
    {0x7F,0x09,0x09,0x09,0x06}, /* 'P' */
    {0x3E,0x41,0x51,0x21,0x5E}, /* 'Q' */
    {0x7F,0x09,0x19,0x29,0x46}, /* 'R' */
    {0x46,0x49,0x49,0x49,0x31}, /* 'S' */
    {0x01,0x01,0x7F,0x01,0x01}, /* 'T' */
    {0x3F,0x40,0x40,0x40,0x3F}, /* 'U' */
    {0x1F,0x20,0x40,0x20,0x1F}, /* 'V' */
    {0x3F,0x40,0x38,0x40,0x3F}, /* 'W' */
    {0x63,0x14,0x08,0x14,0x63}, /* 'X' */
    {0x07,0x08,0x70,0x08,0x07}, /* 'Y' */
    {0x61,0x51,0x49,0x45,0x43}, /* 'Z' */
    {0x00,0x7F,0x41,0x41,0x00}, /* '[' */
    {0x02,0x04,0x08,0x10,0x20}, /* '\' */
    {0x00,0x41,0x41,0x7F,0x00}, /* ']' */
    {0x04,0x02,0x01,0x02,0x04}, /* '^' */
    {0x40,0x40,0x40,0x40,0x40}  /* '_' */
};

static VgxmTexture *build_font_atlas(void) {
    /* 16 cols x 4 rows of 8x8 cells = 128x32 RGBA8 texture */
    const uint32_t w = 128u, h = 32u;
    uint32_t *pix = (uint32_t *)calloc((size_t)w * h, sizeof(uint32_t));
    if (!pix) return NULL;

    for (uint32_t g = 0; g < 64u; ++g) {
        uint32_t gx = (g & 15u) * 8u;
        uint32_t gy = (g >> 4) * 8u;
        for (uint32_t col = 0; col < 5u; ++col) {
            uint8_t bits = kFont5x7[g][col];
            for (uint32_t row = 0; row < 7u; ++row) {
                if (bits & (1u << row)) {
                    pix[(gy + row) * w + (gx + col + 1u)] = 0xFFFFFFFFu;
                }
            }
        }
    }

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = w;
    td.height = h;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_NEAREST;
    td.mag_filter = VGXM_FILTER_NEAREST;
    td.wrap_u = VGXM_WRAP_CLAMP;
    td.wrap_v = VGXM_WRAP_CLAMP;
    td.initial_data = pix;
    VgxmTexture *tex = vgxm_texture_create(&td);
    free(pix);
    return tex;
}

VgxmResult vgxm_2d_init(void) {
    if (!g_vgxm.initialized) return VGXM_ERR_NOT_INIT;
    if (g_2d.initialized) return VGXM_OK;
    memset(&g_2d, 0, sizeof(g_2d));

    g_2d.vs = vgxm_shader_from_gxp(kVgxmBatch2DVertGxp, sizeof(kVgxmBatch2DVertGxp), VGXM_STAGE_VERTEX);
    g_2d.fs = vgxm_shader_from_gxp(kVgxmBatch2DFragGxp, sizeof(kVgxmBatch2DFragGxp), VGXM_STAGE_FRAGMENT);
    if (!g_2d.vs || !g_2d.fs) {
        vgxm_2d_shutdown();
        return VGXM_ERR_SHADER;
    }

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = g_2d.vs;
    pd.fragment_shader = g_2d.fs;
    pd.attrib_count = 3u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                   SCE_GXM_ATTRIBUTE_FORMAT_F32,  2 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, 2u * sizeof(float),  SCE_GXM_ATTRIBUTE_FORMAT_F32,  2 };
    pd.attribs[2] = (VgxmVertexAttrib){ "a_col", 0, 4u * sizeof(float),  SCE_GXM_ATTRIBUTE_FORMAT_U8N,  4 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(Vgxm2DVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.blend = VGXM_BLEND_ALPHA;
    pd.depth_test = false;
    pd.depth_write = false;
    pd.cull = VGXM_CULL_NONE;
    pd.msaa = g_vgxm.desc.msaa;

    g_2d.pipe = vgxm_pipeline_create(&pd);
    g_2d.u_inv_size = vgxm_shader_uniform(g_2d.vs, "u_inv_size");

    /* 4x4 solid white texture */
    uint32_t white[16];
    for (int i = 0; i < 16; ++i) white[i] = 0xFFFFFFFFu;
    VgxmTextureDesc wd;
    memset(&wd, 0, sizeof(wd));
    wd.width = 4u;
    wd.height = 4u;
    wd.format = VGXM_TEX_RGBA8;
    wd.domain = VGXM_MEM_CDRAM;
    wd.min_filter = VGXM_FILTER_NEAREST;
    wd.mag_filter = VGXM_FILTER_NEAREST;
    wd.initial_data = white;
    g_2d.white_tex = vgxm_texture_create(&wd);
    g_2d.font_tex = build_font_atlas();

    VgxmBufferDesc ibd;
    memset(&ibd, 0, sizeof(ibd));
    ibd.size   = VGXM_2D_MAX_QUADS * 6u * sizeof(uint16_t);
    ibd.align  = 16u;
    ibd.domain = VGXM_MEM_CDRAM;
    g_2d.ibo   = vgxm_buffer_create(&ibd);
    if (!g_2d.pipe || !g_2d.white_tex || !g_2d.font_tex || !g_2d.ibo) {
        vgxm_2d_shutdown();
        return VGXM_ERR_OUT_OF_MEMORY;
    }

    uint16_t *idx = (uint16_t *)vgxm_buffer_ptr(g_2d.ibo);
    for (uint32_t i = 0; i < VGXM_2D_MAX_QUADS; ++i) {
        uint16_t v = (uint16_t)(i * 4u);
        idx[i * 6u + 0u] = (uint16_t)(v + 0u);
        idx[i * 6u + 1u] = (uint16_t)(v + 1u);
        idx[i * 6u + 2u] = (uint16_t)(v + 2u);
        idx[i * 6u + 3u] = (uint16_t)(v + 0u);
        idx[i * 6u + 4u] = (uint16_t)(v + 2u);
        idx[i * 6u + 5u] = (uint16_t)(v + 3u);
    }

    g_2d.initialized = true;
    return VGXM_OK;
}

void vgxm_2d_shutdown(void) {
    if (g_2d.ibo)       vgxm_buffer_destroy(g_2d.ibo);
    if (g_2d.font_tex)  vgxm_texture_destroy(g_2d.font_tex);
    if (g_2d.white_tex) vgxm_texture_destroy(g_2d.white_tex);
    if (g_2d.pipe)      vgxm_pipeline_destroy(g_2d.pipe);
    if (g_2d.fs)        vgxm_shader_destroy(g_2d.fs);
    if (g_2d.vs)        vgxm_shader_destroy(g_2d.vs);
    memset(&g_2d, 0, sizeof(g_2d));
}

static bool ensure_2d_transient_vb(uint32_t min_verts) {
    if (g_2d.vb_cur && g_2d.vert_count + min_verts <= g_2d.vb_cap_verts) {
        return true;
    }
    if (g_2d.vert_count > 0u) {
        vgxm_2d_flush();
    }
    uint32_t caps[3] = { VGXM_2D_BATCH_VERTS, 256u, 64u };
    for (uint32_t i = 0; i < 3u; ++i) {
        uint32_t cap = caps[i];
        if (cap < min_verts) continue;
        size_t req = (size_t)cap * sizeof(Vgxm2DVert);
        size_t start_off = vgxm_align_up(g_vgxm.transient_offset, 16u);
        VgxmGpuBlock *blk = &g_vgxm.transient_mem[g_vgxm.transient_slot];
        if (start_off <= blk->size && req <= blk->size - start_off) {
            void *ptr = vgxm_alloc_transient(req, 16u);
            if (ptr) {
                g_2d.vb_cur         = (Vgxm2DVert *)ptr;
                g_2d.vb_cap_verts   = cap;
                g_2d.vert_count     = 0u;
                g_2d.ring_slot      = g_vgxm.transient_slot;
                g_2d.ring_start_off = start_off;
                g_2d.ring_end_off   = g_vgxm.transient_offset;
                return true;
            }
        }
    }
    return false;
}

void vgxm_2d_begin(void) {
    if (!g_2d.initialized || !g_vgxm.in_pass) return;
    g_2d.in_batch = true;
    g_2d.batch_is_tris = false;
    g_2d.vb_cur = NULL;
    g_2d.vb_cap_verts = 0u;
    g_2d.vert_count = 0u;
    g_2d.cur_tex = g_2d.white_tex;
}

void vgxm_2d_flush(void) {
    if (!g_2d.in_batch || !g_vgxm.in_pass) return;
    if (g_2d.vert_count == 0u || !g_2d.vb_cur) {
        if (g_2d.vb_cur &&
            g_vgxm.transient_slot == g_2d.ring_slot &&
            g_vgxm.transient_offset == g_2d.ring_end_off) {
            g_vgxm.transient_offset = g_2d.ring_start_off;
        }
        g_2d.vb_cur = NULL;
        g_2d.vb_cap_verts = 0u;
        g_2d.vert_count = 0u;
        return;
    }

    const void *ib = g_2d.batch_is_tris ? g_vgxm.seq_indices.ptr : vgxm_buffer_ptr(g_2d.ibo);
    uint32_t index_count = g_2d.batch_is_tris ? g_2d.vert_count : ((g_2d.vert_count / 4u) * 6u);
    if (ib && index_count > 0u) {
        vgxm_bind_pipeline(g_2d.pipe);
        vgxm_bind_vertex_stream(0u, g_2d.vb_cur);
        vgxm_bind_texture(0u, g_2d.cur_tex ? g_2d.cur_tex : g_2d.white_tex);

        float inv_sz[2] = { 1.0f / (float)g_vgxm.pass_w, 1.0f / (float)g_vgxm.pass_h };
        void *vu = vgxm_reserve_vertex_uniforms();
        vgxm_uniform_write_fast(vu, g_2d.u_inv_size, inv_sz, 2u);

        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, ib, index_count);
    }

    /* Reclaim unused tail of direct transient chunk if no interleaved allocation occurred */
    if (g_vgxm.transient_slot == g_2d.ring_slot &&
        g_vgxm.transient_offset == g_2d.ring_end_off) {
        size_t used = vgxm_align_up((size_t)g_2d.vert_count * sizeof(Vgxm2DVert), 16u);
        g_vgxm.transient_offset = g_2d.ring_start_off + used;
    }
    g_2d.vb_cur = NULL;
    g_2d.vb_cap_verts = 0u;
    g_2d.vert_count = 0u;
}

static void push_quad(const VgxmTexture *tex,
                      float x0, float y0, float u0, float v0,
                      float x1, float y1, float u1, float v1,
                      float x2, float y2, float u2, float v2,
                      float x3, float y3, float u3, float v3,
                      uint32_t abgr) {
    if (!g_2d.in_batch) return;
    const VgxmTexture *t = tex ? tex : g_2d.white_tex;
    if ((g_2d.batch_is_tris || t != g_2d.cur_tex) && g_2d.vert_count > 0u) {
        vgxm_2d_flush();
    }
    g_2d.batch_is_tris = false;
    g_2d.cur_tex = t;
    if (!ensure_2d_transient_vb(4u)) return;

    Vgxm2DVert *v = &g_2d.vb_cur[g_2d.vert_count];
    v[0] = (Vgxm2DVert){ x0, y0, u0, v0, abgr };
    v[1] = (Vgxm2DVert){ x1, y1, u1, v1, abgr };
    v[2] = (Vgxm2DVert){ x2, y2, u2, v2, abgr };
    v[3] = (Vgxm2DVert){ x3, y3, u3, v3, abgr };
    g_2d.vert_count += 4u;
}

void vgxm_2d_sprite(const VgxmTexture *tex,
                    float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1,
                    uint32_t abgr) {
    push_quad(tex,
              x,     y,     u0, v0,
              x + w, y,     u1, v0,
              x + w, y + h, u1, v1,
              x,     y + h, u0, v1,
              abgr);
}

void vgxm_2d_sprite_ex(const VgxmTexture *tex,
                       float x, float y, float w, float h,
                       float u0, float v0, float u1, float v1,
                       float origin_x, float origin_y, float angle_rad,
                       uint32_t abgr) {
    float c = cosf(angle_rad);
    float s = sinf(angle_rad);
    float lx0 = -origin_x;
    float ly0 = -origin_y;
    float lx1 = w - origin_x;
    float ly1 = h - origin_y;

    float x0 = x + lx0 * c - ly0 * s;
    float y0 = y + lx0 * s + ly0 * c;
    float x1 = x + lx1 * c - ly0 * s;
    float y1 = y + lx1 * s + ly0 * c;
    float x2 = x + lx1 * c - ly1 * s;
    float y2 = y + lx1 * s + ly1 * c;
    float x3 = x + lx0 * c - ly1 * s;
    float y3 = y + lx0 * s + ly1 * c;

    push_quad(tex, x0, y0, u0, v0, x1, y1, u1, v0, x2, y2, u1, v1, x3, y3, u0, v1, abgr);
}

void vgxm_2d_nineslice(const VgxmTexture *tex,
                       float x, float y, float w, float h,
                       float border_l, float border_t, float border_r, float border_b,
                       uint32_t abgr) {
    if (!g_2d.in_batch || !tex || w <= 0.0f || h <= 0.0f) return;
    uint32_t tw = 0u, th = 0u;
    vgxm_texture_size(tex, &tw, &th);
    if (tw == 0u || th == 0u) return;

    float bl = border_l, br = border_r, bt = border_t, bb = border_b;
    if (bl + br > w) { float s = w / (bl + br); bl *= s; br *= s; }
    if (bt + bb > h) { float s = h / (bt + bb); bt *= s; bb *= s; }

    float xs[4] = { x, x + bl, x + w - br, x + w };
    float ys[4] = { y, y + bt, y + h - bb, y + h };
    float us[4] = { 0.0f, border_l / (float)tw, 1.0f - border_r / (float)tw, 1.0f };
    float vs[4] = { 0.0f, border_t / (float)th, 1.0f - border_b / (float)th, 1.0f };

    for (int row = 0; row < 3; ++row) {
        float rh = ys[row + 1] - ys[row];
        if (rh <= 0.0f) continue;
        for (int col = 0; col < 3; ++col) {
            float cw = xs[col + 1] - xs[col];
            if (cw <= 0.0f) continue;
            vgxm_2d_sprite(tex, xs[col], ys[row], cw, rh,
                           us[col], vs[row], us[col + 1], vs[row + 1], abgr);
        }
    }
}

void vgxm_2d_rect(float x, float y, float w, float h, uint32_t abgr) {
    vgxm_2d_sprite(g_2d.white_tex, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, abgr);
}

void vgxm_2d_rect_outline(float x, float y, float w, float h, float thickness, uint32_t abgr) {
    if (thickness <= 0.0f) thickness = 1.0f;
    vgxm_2d_rect(x, y, w, thickness, abgr);
    vgxm_2d_rect(x, y + h - thickness, w, thickness, abgr);
    if (h > 2.0f * thickness) {
        vgxm_2d_rect(x, y + thickness, thickness, h - 2.0f * thickness, abgr);
        vgxm_2d_rect(x + w - thickness, y + thickness, thickness, h - 2.0f * thickness, abgr);
    }
}

void vgxm_2d_line(float x0, float y0, float x1, float y1, float thickness, uint32_t abgr) {
    if (!g_2d.in_batch) return;
    if (thickness <= 0.0f) thickness = 1.0f;
    float dx = x1 - x0;
    float dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1e-4f) {
        vgxm_2d_rect(x0 - thickness * 0.5f, y0 - thickness * 0.5f, thickness, thickness, abgr);
        return;
    }
    float nx = (-dy / len) * (thickness * 0.5f);
    float ny = ( dx / len) * (thickness * 0.5f);
    push_quad(g_2d.white_tex,
              x0 + nx, y0 + ny, 0.0f, 0.0f,
              x1 + nx, y1 + ny, 1.0f, 0.0f,
              x1 - nx, y1 - ny, 1.0f, 1.0f,
              x0 - nx, y0 - ny, 0.0f, 1.0f,
              abgr);
}

void vgxm_2d_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t abgr) {
    if (!g_2d.in_batch) return;
    if ((!g_2d.batch_is_tris || g_2d.cur_tex != g_2d.white_tex) && g_2d.vert_count > 0u) {
        vgxm_2d_flush();
    }
    g_2d.batch_is_tris = true;
    g_2d.cur_tex = g_2d.white_tex;
    if (!ensure_2d_transient_vb(3u)) return;

    Vgxm2DVert *v = &g_2d.vb_cur[g_2d.vert_count];
    v[0] = (Vgxm2DVert){ x0, y0, 0.0f, 0.0f, abgr };
    v[1] = (Vgxm2DVert){ x1, y1, 1.0f, 0.0f, abgr };
    v[2] = (Vgxm2DVert){ x2, y2, 1.0f, 1.0f, abgr };
    g_2d.vert_count += 3u;
}

void vgxm_2d_circle(float cx, float cy, float radius, uint32_t segments, uint32_t abgr) {
    if (!g_2d.in_batch || radius <= 0.0f) return;
    if (segments < 3u) segments = 24u;
    const float step = 6.28318530718f / (float)segments;
    const float cs = cosf(step);
    const float sn = sinf(step);
    float rx = radius;
    float ry = 0.0f;
    for (uint32_t i = 0; i < segments; ++i) {
        float nx, ny;
        if (i + 1u == segments) {
            nx = radius;
            ny = 0.0f;
        } else {
            nx = rx * cs - ry * sn;
            ny = rx * sn + ry * cs;
        }
        vgxm_2d_triangle(cx, cy, cx + rx, cy + ry, cx + nx, cy + ny, abgr);
        rx = nx;
        ry = ny;
    }
}

void vgxm_2d_circle_outline(float cx, float cy, float radius, float thickness, uint32_t segments, uint32_t abgr) {
    if (!g_2d.in_batch || radius <= 0.0f) return;
    if (segments < 3u) segments = 24u;
    const float step = 6.28318530718f / (float)segments;
    const float cs = cosf(step);
    const float sn = sinf(step);
    float rx = radius;
    float ry = 0.0f;
    for (uint32_t i = 0; i < segments; ++i) {
        float nx, ny;
        if (i + 1u == segments) {
            nx = radius;
            ny = 0.0f;
        } else {
            nx = rx * cs - ry * sn;
            ny = rx * sn + ry * cs;
        }
        vgxm_2d_line(cx + rx, cy + ry, cx + nx, cy + ny, thickness, abgr);
        rx = nx;
        ry = ny;
    }
}

void vgxm_2d_measure_text(float scale, const char *text, float *out_w, float *out_h) {
    if (out_w) *out_w = 0.0f;
    if (out_h) *out_h = 0.0f;
    if (!text || !text[0]) return;
    if (scale <= 0.0f) scale = 1.0f;
    float max_w = 0.0f, cur_w = 0.0f;
    uint32_t lines = 1u;
    for (const char *p = text; *p; ++p) {
        if (*p == '\n') {
            if (cur_w > max_w) max_w = cur_w;
            cur_w = 0.0f;
            lines++;
        } else {
            cur_w += 6.0f * scale;
        }
    }
    if (cur_w > max_w) max_w = cur_w;
    if (out_w) *out_w = max_w + (max_w > 0.0f ? 2.0f * scale : 0.0f);
    if (out_h) *out_h = (float)(lines - 1u) * 9.0f * scale + 8.0f * scale;
}

void vgxm_2d_text(float x, float y, float scale, uint32_t abgr, const char *text) {
    if (!g_2d.in_batch || !text) return;
    if (scale <= 0.0f) scale = 1.0f;
    float cx = x;
    float cy = y;
    const float adv = 6.0f * scale;
    const float gw  = 8.0f * scale;
    const float gh  = 8.0f * scale;

    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        unsigned char c = *p;
        if (c == '\n') {
            cx = x;
            cy += 9.0f * scale;
            continue;
        }
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
        if (c < 32u || c > 95u) c = '?';
        uint32_t idx = (uint32_t)(c - 32u);
        float u0 = (float)((idx & 15u) * 8u) / 128.0f;
        float v0 = (float)((idx >> 4) * 8u) / 32.0f;
        float u1 = u0 + (8.0f / 128.0f);
        float v1 = v0 + (8.0f / 32.0f);
        vgxm_2d_sprite(g_2d.font_tex, cx, cy, gw, gh, u0, v0, u1, v1, abgr);
        cx += adv;
    }
}

void vgxm_2d_printf(float x, float y, float scale, uint32_t abgr, const char *fmt, ...) {
    if (!g_2d.in_batch || !fmt) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    vgxm_2d_text(x, y, scale, abgr, buf);
}

void vgxm_2d_end(void) {
    if (!g_2d.in_batch) return;
    vgxm_2d_flush();
    g_2d.in_batch = false;
}

bool vgxm_2d_is_initialized(void) {
    return g_2d.initialized;
}

bool vgxm_2d_in_batch(void) {
    return g_2d.in_batch;
}

void vgxm_builtin_2d_shaders(const void **out_vs_gxp, size_t *out_vs_size,
                             const void **out_fs_gxp, size_t *out_fs_size) {
    if (out_vs_gxp)  *out_vs_gxp  = kVgxmBatch2DVertGxp;
    if (out_vs_size) *out_vs_size = sizeof(kVgxmBatch2DVertGxp);
    if (out_fs_gxp)  *out_fs_gxp  = kVgxmBatch2DFragGxp;
    if (out_fs_size) *out_fs_size = sizeof(kVgxmBatch2DFragGxp);
}
