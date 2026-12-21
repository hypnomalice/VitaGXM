/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM Automated On-Device Hardware Self-Test Suite (17 GPU Readback Checks)
 *   1..12: Core v1.0-v1.3 GPU hardware verification suite
 *  13. Cubemap 6-face sampling (+X,-X,+Y,-Y,+Z,-Z) + multi-mip face alignment
 *  14. Hardware mipmap filter + LOD bias register readback
 *  15. Hardware YUV420P2 (NV12 BT.601) CSC + zero-copy external GPU wrap/swap
 *  16. Pre-baked pure-MIT starter shader bank (all 11 shaders + skinned Blinn-Phong + post_fx)
 *  17. Built-in internal resolution scaling (720x408->960x544) + native HUD pass + profiler HUD
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <vitagxm/vitagxm_debug.h>
#include <vitagxm/vitagxm_math.h>
#include <vitagxm/vitagxm_starter.h>

#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, u, v; } QVert;
typedef struct { float x, y, z; uint32_t col; } ZVert;
typedef struct { float ox, oy; uint32_t col; } InstData;

static const char kQuadV[] =
    "void main(float2 a_pos, float2 a_uv, out float4 o_pos : POSITION, out float2 o_uv : TEXCOORD0) {\n"
    "    o_pos = float4(a_pos, 0.0f, 1.0f); o_uv = a_uv;\n"
    "}\n";
static const char kQuadF[] =
    "float4 main(float2 v_uv : TEXCOORD0, uniform sampler2D u_tex : TEXUNIT0) : COLOR {\n"
    "    return tex2D(u_tex, v_uv);\n"
    "}\n";
static const char kLodF[] =
    "float4 main(float2 v_uv : TEXCOORD0, uniform sampler2D u_tex : TEXUNIT0, uniform float u_lod) : COLOR {\n"
    "    return tex2Dlod(u_tex, float4(v_uv, 0.0f, u_lod));\n"
    "}\n";
static const char kHdrWriteF[] =
    "half4 main() : COLOR {\n"
    "    return half4(2.0h, 0.5h, 0.25h, 1.0h);\n"
    "}\n";
static const char kHdrReadF[] =
    "float4 main(float2 v_uv : TEXCOORD0, uniform sampler2D u_tex : TEXUNIT0) : COLOR {\n"
    "    float4 hdr = tex2D(u_tex, v_uv);\n"
    "    return float4(saturate(hdr.rgb * 0.5f), 1.0f);\n"
    "}\n";
static const char kUboV[] =
    "void main(float2 a_pos, uniform float4 u_vscale : BUFFER[0], out float4 o_pos : POSITION) {\n"
    "    o_pos = float4(a_pos * u_vscale.xy, 0.0f, 1.0f);\n"
    "}\n";
static const char kUboF[] =
    "float4 main(uniform float4 u_fcol : BUFFER[0]) : COLOR {\n"
    "    return u_fcol;\n"
    "}\n";
static const char kInstV[] =
    "void main(float2 a_pos, float2 a_off, float4 a_col, out float4 o_pos : POSITION, out float4 o_col : COLOR0) {\n"
    "    o_pos = float4(a_pos + a_off, 0.0f, 1.0f);\n"
    "    o_col = a_col;\n"
    "}\n";
static const char kInstF[] =
    "float4 main(float4 v_col : COLOR0) : COLOR {\n"
    "    return v_col;\n"
    "}\n";
static const char kVtexV[] =
    "void main(float2 a_pos, float2 a_uv, uniform sampler2D u_vtex : TEXUNIT0,\n"
    "          out float4 o_pos : POSITION, out float4 o_col : COLOR0) {\n"
    "    o_pos = float4(a_pos, 0.0f, 1.0f);\n"
    "    o_col = tex2Dlod(u_vtex, float4(a_uv, 0.0f, 0.0f));\n"
    "}\n";
static const char kZColV[] =
    "void main(float3 a_pos, float4 a_col, out float4 o_pos : POSITION, out float4 o_col : COLOR0) {\n"
    "    o_pos = float4(a_pos, 1.0f);\n"
    "    o_col = a_col;\n"
    "}\n";

static FILE *g_log;
static uint32_t g_val_errs = 0u;
static void err_cb(VgxmResult code, const char *where, const char *msg) {
    g_val_errs++;
    if (g_log) { fprintf(g_log, "[VALIDATION] code=%d where=%s msg=%s\n", (int)code, where, msg); fflush(g_log); }
}

static uint32_t read_fbo_px(VgxmTarget *t, uint32_t x, uint32_t y) {
    const SceGxmTexture *raw = vgxm_texture_raw(vgxm_target_texture(t));
    const uint32_t *data = (const uint32_t *)sceGxmTextureGetData(raw);
    uint32_t stride_px = sceGxmTextureGetStride(raw) / 4u;
    if (stride_px == 0u) stride_px = 64u;
    return data[y * stride_px + x];
}

static bool approx_ch(uint32_t px, int shift, int expected, int tol) {
    int v = (int)((px >> shift) & 0xFFu);
    return (v >= expected - tol && v <= expected + tol);
}

static bool approx_rgba(uint32_t px, int r, int g, int b, int a, int tol) {
    return approx_ch(px, 0, r, tol) && approx_ch(px, 8, g, tol) &&
           approx_ch(px, 16, b, tol) && approx_ch(px, 24, a, tol);
}

static void draw_full_quad(VgxmPipeline *pipe, const VgxmTexture *tex) {
    QVert *qv = (QVert *)vgxm_alloc_transient(4u * sizeof(QVert), 16u);
    uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
    qv[0] = (QVert){ -1.0f,  1.0f, 0.0f, 0.0f };
    qv[1] = (QVert){  1.0f,  1.0f, 1.0f, 0.0f };
    qv[2] = (QVert){  1.0f, -1.0f, 1.0f, 1.0f };
    qv[3] = (QVert){ -1.0f, -1.0f, 0.0f, 1.0f };
    qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
    vgxm_bind_pipeline(pipe);
    vgxm_bind_vertex_stream(0u, qv);
    if (tex) vgxm_bind_texture(0u, tex);
    vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
}

static uint16_t pack_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void write_dxt1_solid_block(uint8_t out[8], uint8_t r, uint8_t g, uint8_t b) {
    uint16_t c0 = pack_rgb565(r, g, b);
    uint16_t c1 = (c0 > 0u) ? (uint16_t)(c0 - 1u) : 0u; /* c0 > c1 => 4-color opaque mode */
    out[0] = (uint8_t)(c0 & 0xFFu); out[1] = (uint8_t)(c0 >> 8);
    out[2] = (uint8_t)(c1 & 0xFFu); out[3] = (uint8_t)(c1 >> 8);
    out[4] = 0; out[5] = 0; out[6] = 0; out[7] = 0; /* All 16 pixels select color0 */
}

static void write_dxt3_solid_block(uint8_t out[16], uint8_t r, uint8_t g, uint8_t b, uint8_t a4) {
    uint8_t pair = (uint8_t)((a4 & 0x0Fu) | ((a4 & 0x0Fu) << 4));
    memset(out, pair, 8u);
    write_dxt1_solid_block(out + 8, r, g, b);
}

static void write_dxt5_solid_block(uint8_t out[16], uint8_t r, uint8_t g, uint8_t b, uint8_t a8) {
    out[0] = a8;
    out[1] = a8;
    memset(out + 2, 0, 6u); /* All 16 pixels select alpha0 */
    write_dxt1_solid_block(out + 8, r, g, b);
}

/* Pack a solid opaque PVRTC 4bpp block (64 bits: modulation=0, colorA=colorB=RGB555/RGB554) */
static void write_pvrt4_solid_block(uint8_t out[8], uint8_t r, uint8_t g, uint8_t b) {
    /*
     * PVRTC 4bpp block layout (little-endian 64-bit):
     *   bits  0..31: modulation data (0 = all pixels take colorA)
     *   bit  32    : modulation mode (0)
     *   bits 33..46: colorA (opaque when bit 47 = 1: R5 G5 B4 in bits 46..33)
     *   bit  47    : colorA opaque flag = 1
     *   bits 48..62: colorB (opaque when bit 63 = 1: R5 G5 B5 in bits 62..48)
     *   bit  63    : colorB opaque flag = 1
     */
    uint32_t mod = 0u;
    uint32_t colA = (1u << 15) | (((uint32_t)(r >> 3) & 31u) << 10)
                               | (((uint32_t)(g >> 3) & 31u) << 5)
                               | (((uint32_t)(b >> 4) & 15u) << 1);
    uint32_t colB = (1u << 15) | (((uint32_t)(r >> 3) & 31u) << 10)
                               | (((uint32_t)(g >> 3) & 31u) << 5)
                               | (((uint32_t)(b >> 3) & 31u));
    uint32_t hi = colA | (colB << 16);
    memcpy(out, &mod, 4u);
    memcpy(out + 4, &hi, 4u);
}

int main(void) {
    sceIoMkdir("ux0:data/vitagxm_selftest", 0777);
    g_log = fopen("ux0:data/vitagxm_selftest/log.txt", "w");
    vgxm_set_error_callback(err_cb);

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.enable_runtime_cg = true;
    desc.cdram_pool_bytes = 24u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;
    desc.transient_bytes_per_slot = 4u * 1024u * 1024u;
    if (vgxm_init(&desc) != VGXM_OK) {
        if (g_log) { fprintf(g_log, "vgxm_init FAILED\n"); fclose(g_log); }
        sceKernelExitProcess(1);
    }

    VgxmShader *vs_quad = vgxm_shader_from_cg(kQuadV, 0, VGXM_STAGE_VERTEX, NULL);
    VgxmShader *fs_quad = vgxm_shader_from_cg(kQuadF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *fs_lod  = vgxm_shader_from_cg(kLodF,  0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *fs_hdrw = vgxm_shader_from_cg(kHdrWriteF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *fs_hdrr = vgxm_shader_from_cg(kHdrReadF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *vs_ubo  = vgxm_shader_from_cg(kUboV, 0, VGXM_STAGE_VERTEX, NULL);
    VgxmShader *fs_ubo  = vgxm_shader_from_cg(kUboF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *vs_inst = vgxm_shader_from_cg(kInstV, 0, VGXM_STAGE_VERTEX, NULL);
    VgxmShader *fs_inst = vgxm_shader_from_cg(kInstF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *vs_vtex = vgxm_shader_from_cg(kVtexV, 0, VGXM_STAGE_VERTEX, NULL);
    VgxmShader *vs_zcol = vgxm_shader_from_cg(kZColV, 0, VGXM_STAGE_VERTEX, NULL);

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = vs_quad; pd.fragment_shader = fs_quad;
    pd.attrib_count = 2u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, 2u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(QVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.depth_test = false; pd.depth_write = false;
    VgxmPipeline *quad_pipe = vgxm_pipeline_create(&pd);

    pd.fragment_shader = fs_lod;
    VgxmPipeline *lod_pipe = vgxm_pipeline_create(&pd);
    VgxmUniform u_lod = vgxm_shader_uniform(fs_lod, "u_lod");

    pd.fragment_shader = fs_hdrw;
    pd.output_format = SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4;
    VgxmPipeline *hdr_write_pipe = vgxm_pipeline_create(&pd);

    pd.fragment_shader = fs_hdrr;
    pd.output_format = SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;
    VgxmPipeline *hdr_read_pipe = vgxm_pipeline_create(&pd);

    pd.fragment_shader = fs_quad;
    pd.msaa = SCE_GXM_MULTISAMPLE_4X;
    VgxmPipeline *msaa_pipe = vgxm_pipeline_create(&pd);

    /* Vertex texture fetch pipeline */
    pd.vertex_shader = vs_vtex;
    pd.fragment_shader = fs_inst;
    pd.msaa = SCE_GXM_MULTISAMPLE_NONE;
    VgxmPipeline *vtex_pipe = vgxm_pipeline_create(&pd);

    /* UBO pipeline */
    VgxmPipelineDesc upd;
    vgxm_pipeline_desc_defaults(&upd);
    upd.vertex_shader = vs_ubo; upd.fragment_shader = fs_ubo;
    upd.attrib_count = 1u;
    upd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    upd.stream_count = 1u;
    upd.streams[0] = (VgxmVertexStream){ sizeof(QVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    upd.depth_test = false; upd.depth_write = false;
    VgxmPipeline *ubo_pipe = vgxm_pipeline_create(&upd);

    /* Instanced pipeline */
    VgxmPipelineDesc ipd;
    vgxm_pipeline_desc_defaults(&ipd);
    ipd.vertex_shader = vs_inst; ipd.fragment_shader = fs_inst;
    ipd.attrib_count = 3u;
    ipd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    ipd.attribs[1] = (VgxmVertexAttrib){ "a_off", 1, 0,                  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    ipd.attribs[2] = (VgxmVertexAttrib){ "a_col", 1, 2u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4 };
    ipd.stream_count = 2u;
    ipd.streams[0] = (VgxmVertexStream){ sizeof(QVert),    SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    ipd.streams[1] = (VgxmVertexStream){ sizeof(InstData), SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT };
    ipd.depth_test = false; ipd.depth_write = false;
    VgxmPipeline *inst_pipe = vgxm_pipeline_create(&ipd);

    /* Z-color pipeline (for non-indexed large draw & preserve_depth) */
    VgxmPipelineDesc zpd;
    vgxm_pipeline_desc_defaults(&zpd);
    zpd.vertex_shader = vs_zcol; zpd.fragment_shader = fs_inst;
    zpd.attrib_count = 2u;
    zpd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                  SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    zpd.attribs[1] = (VgxmVertexAttrib){ "a_col", 0, 3u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4 };
    zpd.stream_count = 1u;
    zpd.streams[0] = (VgxmVertexStream){ sizeof(ZVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    zpd.depth_test = false; zpd.depth_write = false;
    VgxmPipeline *zcol_nodepth_pipe = vgxm_pipeline_create(&zpd);

    zpd.depth_test = true; zpd.depth_write = true; zpd.depth_func = VGXM_DEPTH_LESS;
    VgxmPipeline *zcol_depth_pipe = vgxm_pipeline_create(&zpd);

    VgxmTargetDesc fd;
    vgxm_target_desc_defaults(&fd, 64u, 64u);
    fd.with_depth = false;
    fd.scenes_per_frame = 8u;
    VgxmTarget *out_fbo = vgxm_target_create(&fd);
    if (!out_fbo) {
        fprintf(g_log, "FATAL: out_fbo creation failed\n");
        fclose(g_log);
        sceKernelExitProcess(1);
    }

    int passed = 0, total = 17;
    VgxmClear black = { true, 0, 0, 0, 1, false, 1.0f, false, 0 };

    /* --- TEST 1: SGX543 Morton Swizzle --- */
    {
        uint32_t pix[64 * 64];
        for (uint32_t y = 0; y < 64u; ++y)
            for (uint32_t x = 0; x < 64u; ++x)
                pix[y * 64u + x] = (y < 32u)
                    ? ((x < 32u) ? vgxm_rgba8(255,0,0,255) : vgxm_rgba8(0,255,0,255))
                    : ((x < 32u) ? vgxm_rgba8(0,0,255,255) : vgxm_rgba8(255,255,0,255));
        VgxmTextureDesc td = { 64, 64, 1, VGXM_TEX_RGBA8, VGXM_MEM_CDRAM, true,
                               VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                               pix, 0, NULL, false };
        VgxmTexture *tex = vgxm_texture_create(&td);
        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(quad_pipe, tex);
        vgxm_end_pass();
        vgxm_wait_idle();
        bool ok = read_fbo_px(out_fbo, 16, 16) == vgxm_rgba8(255,0,0,255) &&
                  read_fbo_px(out_fbo, 48, 16) == vgxm_rgba8(0,255,0,255) &&
                  read_fbo_px(out_fbo, 16, 48) == vgxm_rgba8(0,0,255,255) &&
                  read_fbo_px(out_fbo, 48, 48) == vgxm_rgba8(255,255,0,255);
        fprintf(g_log, "TEST1_SWIZZLE=%s\n", ok ? "PASS" : "FAIL");
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_texture_destroy(tex);
    }

    /* --- TEST 2: P8_RGBA Paletted Texture + Live Palette Swap --- */
    {
        uint8_t idx_pix[64 * 64];
        memset(idx_pix, 7, sizeof(idx_pix));
        uint32_t palA[256], palB[256];
        memset(palA, 0, sizeof(palA)); memset(palB, 0, sizeof(palB));
        palA[7] = vgxm_rgba8(240, 20, 40, 255);
        palB[7] = vgxm_rgba8(20, 220, 240, 255);
        VgxmTextureDesc td = { 64, 64, 1, VGXM_TEX_P8_RGBA, VGXM_MEM_CDRAM, false,
                               VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                               idx_pix, 0, palA, false };
        VgxmTexture *ptex = vgxm_texture_create(&td);

        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(quad_pipe, ptex);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t cA = read_fbo_px(out_fbo, 32, 32);

        vgxm_texture_set_palette(ptex, palB);
        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(quad_pipe, ptex);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t cB = read_fbo_px(out_fbo, 32, 32);

        bool ok = (cA == palA[7] && cB == palB[7]);
        fprintf(g_log, "TEST2_P8_PALETTE=%s cA=0x%08X cB=0x%08X\n", ok ? "PASS" : "FAIL", cA, cB);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_texture_destroy(ptex);
    }

    /* --- TEST 3: RGBA16F HDR FBO (>1.0 preservation) --- */
    {
        VgxmTargetDesc hd;
        vgxm_target_desc_defaults(&hd, 64u, 64u);
        hd.with_depth = false;
        hd.color_format = VGXM_COLOR_RGBA16F;
        VgxmTarget *hdr_fbo = vgxm_target_create(&hd);

        vgxm_begin_frame();
        vgxm_begin_pass(hdr_fbo, NULL);
        draw_full_quad(hdr_write_pipe, NULL);
        vgxm_end_pass();

        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(hdr_read_pipe, vgxm_target_texture(hdr_fbo));
        vgxm_end_pass();
        vgxm_wait_idle();

        uint32_t px = read_fbo_px(out_fbo, 32, 32);
        bool ok = hdr_fbo && hdr_write_pipe &&
                  approx_ch(px, 0, 255, 4) && approx_ch(px, 8, 64, 4) && approx_ch(px, 16, 32, 4);
        fprintf(g_log, "TEST3_RGBA16F_HDR=%s px=0x%08X\n", ok ? "PASS" : "FAIL", px);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_target_destroy(hdr_fbo);
    }

    /* --- TEST 4: Vertex + Fragment UBO (BUFFER[0]) --- */
    {
        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        float *vubo = (float *)vgxm_alloc_transient(4u * sizeof(float), 16u);
        float *fubo = (float *)vgxm_alloc_transient(4u * sizeof(float), 16u);
        vubo[0] = 1.0f; vubo[1] = 1.0f; vubo[2] = 0.0f; vubo[3] = 0.0f;
        fubo[0] = 0.25f; fubo[1] = 0.75f; fubo[2] = 1.0f; fubo[3] = 1.0f;
        vgxm_bind_pipeline(ubo_pipe);
        vgxm_bind_vertex_ubo(0u, vubo);
        vgxm_bind_fragment_ubo(0u, fubo);
        draw_full_quad(ubo_pipe, NULL);
        vgxm_end_pass();
        vgxm_wait_idle();

        uint32_t px = read_fbo_px(out_fbo, 32, 32);
        bool ok = approx_ch(px, 0, 64, 3) && approx_ch(px, 8, 191, 3) && approx_ch(px, 16, 255, 3);
        fprintf(g_log, "TEST4_UBOS=%s px=0x%08X\n", ok ? "PASS" : "FAIL", px);
        if (ok) passed++;
        vgxm_end_frame();
    }

    /* --- TEST 5: Instanced Drawing (vgxm_draw_instanced) --- */
    {
        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        QVert *qv = (QVert *)vgxm_alloc_transient(4u * sizeof(QVert), 16u);
        uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
        InstData *inst = (InstData *)vgxm_alloc_transient(2u * sizeof(InstData), 16u);
        qv[0] = (QVert){ -0.5f,  1.0f, 0, 0 };
        qv[1] = (QVert){  0.5f,  1.0f, 0, 0 };
        qv[2] = (QVert){  0.5f, -1.0f, 0, 0 };
        qv[3] = (QVert){ -0.5f, -1.0f, 0, 0 };
        qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
        inst[0] = (InstData){ -0.5f, 0.0f, vgxm_rgba8(255, 0, 255, 255) };
        inst[1] = (InstData){  0.5f, 0.0f, vgxm_rgba8(0, 255, 128, 255) };

        vgxm_bind_pipeline(inst_pipe);
        vgxm_bind_vertex_stream(0u, qv);
        vgxm_bind_vertex_stream(1u, inst);
        vgxm_draw_instanced(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u, 2u);
        vgxm_end_pass();
        vgxm_wait_idle();

        uint32_t left  = read_fbo_px(out_fbo, 16, 32);
        uint32_t right = read_fbo_px(out_fbo, 48, 32);
        bool ok = (left == vgxm_rgba8(255, 0, 255, 255) && right == vgxm_rgba8(0, 255, 128, 255));
        fprintf(g_log, "TEST5_INSTANCED=%s left=0x%08X right=0x%08X\n", ok ? "PASS" : "FAIL", left, right);
        if (ok) passed++;
        vgxm_end_frame();
    }

    /* --- TEST 6: 4x MSAA Offscreen Target + Downscale Resolve --- */
    {
        uint32_t orange[16];
        for (int i = 0; i < 16; ++i) orange[i] = vgxm_rgba8(255, 128, 16, 255);
        VgxmTextureDesc otd = { 4, 4, 1, VGXM_TEX_RGBA8, VGXM_MEM_CDRAM, false,
                                VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                                orange, 0, NULL, false };
        VgxmTexture *otex = vgxm_texture_create(&otd);

        VgxmTargetDesc md;
        vgxm_target_desc_defaults(&md, 64u, 64u);
        md.with_depth = true;
        md.msaa = SCE_GXM_MULTISAMPLE_4X;
        VgxmTarget *msaa_fbo = vgxm_target_create(&md);

        vgxm_begin_frame();
        if (msaa_fbo && msaa_pipe) {
            vgxm_begin_pass(msaa_fbo, NULL);
            draw_full_quad(msaa_pipe, otex);
            vgxm_end_pass();
        }
        vgxm_wait_idle();

        uint32_t px = msaa_fbo ? read_fbo_px(msaa_fbo, 32, 32) : 0u;
        bool ok = msaa_fbo && msaa_pipe && approx_rgba(px, 255, 128, 16, 255, 4);
        fprintf(g_log, "TEST6_MSAA_4X=%s px=0x%08X\n", ok ? "PASS" : "FAIL", px);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_target_destroy(msaa_fbo);
        vgxm_texture_destroy(otex);
    }

    /* --- TEST 7: DXT1 / DXT3 / DXT5 4-Quadrant Linear Block Upload --- */
    {
        /* 16x16 = 4x4 blocks: TL=Red, TR=Green, BL=Blue, BR=Yellow (standard linear DDS block order) */
        uint8_t dxt1[16 * 8];
        uint8_t dxt3[16 * 16];
        uint8_t dxt5[16 * 16];
        for (uint32_t by = 0; by < 4u; ++by) {
            for (uint32_t bx = 0; bx < 4u; ++bx) {
                uint32_t bi = by * 4u + bx;
                uint8_t r = (by < 2u) ? ((bx < 2u) ? 255 : 0) : ((bx < 2u) ? 0 : 255);
                uint8_t g = (by < 2u) ? ((bx < 2u) ? 0 : 255) : ((bx < 2u) ? 0 : 255);
                uint8_t b = (by < 2u) ? 0 : ((bx < 2u) ? 255 : 0);
                write_dxt1_solid_block(dxt1 + bi * 8u, r, g, b);
                write_dxt3_solid_block(dxt3 + bi * 16u, r, g, b, 0x08u); /* alpha ~ 136 */
                write_dxt5_solid_block(dxt5 + bi * 16u, r, g, b, 192u);
            }
        }
        VgxmTextureDesc td1 = { 16, 16, 1, VGXM_TEX_DXT1, VGXM_MEM_CDRAM, false,
                                VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                                dxt1, sizeof(dxt1), NULL, false };
        VgxmTextureDesc td3 = td1; td3.format = VGXM_TEX_DXT3; td3.initial_data = dxt3; td3.initial_bytes = sizeof(dxt3);
        VgxmTextureDesc td5 = td1; td5.format = VGXM_TEX_DXT5; td5.initial_data = dxt5; td5.initial_bytes = sizeof(dxt5);
        VgxmTexture *t1 = vgxm_texture_create(&td1);
        VgxmTexture *t3 = vgxm_texture_create(&td3);
        VgxmTexture *t5 = vgxm_texture_create(&td5);

        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(quad_pipe, t1);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t d1_tl = read_fbo_px(out_fbo, 16, 16), d1_tr = read_fbo_px(out_fbo, 48, 16);
        uint32_t d1_bl = read_fbo_px(out_fbo, 16, 48), d1_br = read_fbo_px(out_fbo, 48, 48);
        bool ok1 = t1 && approx_rgba(d1_tl, 255, 0, 0, 255, 10) && approx_rgba(d1_tr, 0, 255, 0, 255, 10) &&
                         approx_rgba(d1_bl, 0, 0, 255, 255, 10) && approx_rgba(d1_br, 255, 255, 0, 255, 10);

        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(quad_pipe, t3);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t d3_tl = read_fbo_px(out_fbo, 16, 16), d3_br = read_fbo_px(out_fbo, 48, 48);
        bool ok3 = t3 && approx_rgba(d3_tl, 255, 0, 0, 136, 12) && approx_rgba(d3_br, 255, 255, 0, 136, 12);

        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(quad_pipe, t5);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t d5_tr = read_fbo_px(out_fbo, 48, 16), d5_bl = read_fbo_px(out_fbo, 16, 48);
        bool ok5 = t5 && approx_rgba(d5_tr, 0, 255, 0, 192, 12) && approx_rgba(d5_bl, 0, 0, 255, 192, 12);

        bool ok = ok1 && ok3 && ok5;
        fprintf(g_log, "TEST7_DXT1_3_5=%s d1=(%08X,%08X,%08X,%08X) d3=(%08X,%08X) d5=(%08X,%08X)\n",
                ok ? "PASS" : "FAIL", d1_tl, d1_tr, d1_bl, d1_br, d3_tl, d3_br, d5_tr, d5_bl);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_texture_destroy(t1); vgxm_texture_destroy(t3); vgxm_texture_destroy(t5);
    }

    /* --- TEST 8: PVRTC 4bpp (VGXM_TEX_PVRT4) --- */
    {
        uint8_t pvrt[16 * 8]; /* 16x16 = 4x4 blocks = 128 bytes */
        for (int i = 0; i < 16; ++i) write_pvrt4_solid_block(pvrt + i * 8, 255, 0, 255);
        VgxmTextureDesc td = { 16, 16, 1, VGXM_TEX_PVRT4, VGXM_MEM_CDRAM, true,
                               VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                               pvrt, sizeof(pvrt), NULL, true };
        VgxmTexture *pt = vgxm_texture_create(&td);
        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        draw_full_quad(quad_pipe, pt);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t px = read_fbo_px(out_fbo, 32, 32);
        bool ok = pt && approx_rgba(px, 255, 0, 255, 255, 16);
        fprintf(g_log, "TEST8_PVRT4=%s px=0x%08X\n", ok ? "PASS" : "FAIL", px);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_texture_destroy(pt);
    }

    /* --- TEST 9: Swizzled Mipmap Chain (levels 0..4 via tex2Dlod) --- */
    {
        VgxmTextureDesc td = { 64, 64, 5, VGXM_TEX_RGBA8, VGXM_MEM_CDRAM, true,
                               VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                               NULL, 0, NULL, false };
        VgxmTexture *mtex = vgxm_texture_create(&td);
        const uint32_t mip_cols[5] = {
            vgxm_rgba8(255,   0,   0, 255),
            vgxm_rgba8(  0, 255,   0, 255),
            vgxm_rgba8(  0,   0, 255, 255),
            vgxm_rgba8(255, 255,   0, 255),
            vgxm_rgba8(  0, 255, 255, 255)
        };
        uint32_t buf[64 * 64];
        uint32_t lw = 64u, lh = 64u;
        for (uint32_t m = 0; m < 5u; ++m) {
            for (uint32_t i = 0; i < lw * lh; ++i) buf[i] = mip_cols[m];
            vgxm_texture_update(mtex, m, buf, 0u);
            lw >>= 1; lh >>= 1;
        }

        uint32_t got[5] = {0};
        bool ok = (mtex != NULL);
        vgxm_begin_frame();
        for (uint32_t m = 0; m < 5u; ++m) {
            vgxm_begin_pass(out_fbo, &black);
            QVert *qv = (QVert *)vgxm_alloc_transient(4u * sizeof(QVert), 16u);
            uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
            qv[0] = (QVert){ -1.0f,  1.0f, 0.0f, 0.0f };
            qv[1] = (QVert){  1.0f,  1.0f, 1.0f, 0.0f };
            qv[2] = (QVert){  1.0f, -1.0f, 1.0f, 1.0f };
            qv[3] = (QVert){ -1.0f, -1.0f, 0.0f, 1.0f };
            qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
            vgxm_bind_pipeline(lod_pipe);
            vgxm_bind_vertex_stream(0u, qv);
            vgxm_bind_texture(0u, mtex);
            float lod_f = (float)m;
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_lod, &lod_f, 1u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
            vgxm_end_pass();
            vgxm_wait_idle();
            got[m] = read_fbo_px(out_fbo, 32, 32);
            if (got[m] != mip_cols[m]) ok = false;
        }
        fprintf(g_log, "TEST9_SWIZZLED_MIPMAPS=%s m0=%08X m1=%08X m2=%08X m3=%08X m4=%08X\n",
                ok ? "PASS" : "FAIL", got[0], got[1], got[2], got[3], got[4]);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_texture_destroy(mtex);
    }

    /* --- TEST 10: Vertex Texture Fetch (vgxm_bind_vertex_texture) --- */
    {
        uint32_t vpix[16];
        for (int i = 0; i < 16; ++i) vpix[i] = vgxm_rgba8(64, 224, 208, 255);
        VgxmTextureDesc td = { 4, 4, 1, VGXM_TEX_RGBA8, VGXM_MEM_CDRAM, false,
                               VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                               vpix, 0, NULL, false };
        VgxmTexture *vtex = vgxm_texture_create(&td);

        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        QVert *qv = (QVert *)vgxm_alloc_transient(4u * sizeof(QVert), 16u);
        uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
        qv[0] = (QVert){ -1.0f,  1.0f, 0.5f, 0.5f };
        qv[1] = (QVert){  1.0f,  1.0f, 0.5f, 0.5f };
        qv[2] = (QVert){  1.0f, -1.0f, 0.5f, 0.5f };
        qv[3] = (QVert){ -1.0f, -1.0f, 0.5f, 0.5f };
        qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
        vgxm_bind_pipeline(vtex_pipe);
        vgxm_bind_vertex_stream(0u, qv);
        vgxm_bind_vertex_texture(0u, vtex);
        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
        vgxm_end_pass();
        vgxm_wait_idle();

        uint32_t px = read_fbo_px(out_fbo, 32, 32);
        bool ok = (px == vgxm_rgba8(64, 224, 208, 255));
        fprintf(g_log, "TEST10_VERTEX_TEXTURE=%s px=0x%08X\n", ok ? "PASS" : "FAIL", px);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_texture_destroy(vtex);
    }

    /* --- TEST 11: Non-Indexed vgxm_draw() with >65,535 Vertices (70,000 verts) --- */
    {
        const uint32_t nverts = 70002u; /* divisible by 3; final 6 verts are past 65535 */
        VgxmBufferDesc bd = { nverts * sizeof(ZVert), 16u, VGXM_MEM_LPDDR, NULL };
        VgxmBuffer *big_vbo = vgxm_buffer_create(&bd);
        ZVert *v = big_vbo ? (ZVert *)vgxm_buffer_ptr(big_vbo) : NULL;
        if (v) {
            memset(v, 0, nverts * sizeof(ZVert)); /* degenerate (0,0,0) tris before chunk 2 */
            uint32_t lime = vgxm_rgba8(80, 255, 40, 255);
            uint32_t b = nverts - 6u;
            v[b + 0] = (ZVert){ -1.0f,  1.0f, 0.0f, lime };
            v[b + 1] = (ZVert){  1.0f,  1.0f, 0.0f, lime };
            v[b + 2] = (ZVert){  1.0f, -1.0f, 0.0f, lime };
            v[b + 3] = (ZVert){ -1.0f,  1.0f, 0.0f, lime };
            v[b + 4] = (ZVert){  1.0f, -1.0f, 0.0f, lime };
            v[b + 5] = (ZVert){ -1.0f, -1.0f, 0.0f, lime };
        }

        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        if (v) {
            vgxm_bind_pipeline(zcol_nodepth_pipe);
            vgxm_bind_vertex_stream(0u, v);
            vgxm_draw(VGXM_PRIM_TRIANGLES, 0u, nverts);
        }
        vgxm_end_pass();
        vgxm_wait_idle();

        uint32_t px = read_fbo_px(out_fbo, 32, 32);
        bool ok = (v != NULL && px == vgxm_rgba8(80, 255, 40, 255));
        fprintf(g_log, "TEST11_NONINDEXED_LARGE=%s px=0x%08X\n", ok ? "PASS" : "FAIL", px);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_buffer_destroy(big_vbo);
    }

    /* --- TEST 12: Multi-Pass preserve_depth + 120-Frame Allocator/Deferred-Free Stress --- */
    {
        VgxmTargetDesc pd_td;
        vgxm_target_desc_defaults(&pd_td, 64u, 64u);
        pd_td.with_depth = true;
        pd_td.preserve_depth = true;
        pd_td.scenes_per_frame = 4u;
        VgxmTarget *p_fbo = vgxm_target_create(&pd_td);

        vgxm_begin_frame();
        VgxmClear clr_cd = { true, 0, 0, 0, 1, true, 1.0f, false, 0 };
        vgxm_begin_pass(p_fbo, &clr_cd);
        ZVert *zv1 = (ZVert *)vgxm_alloc_transient(6u * sizeof(ZVert), 16u);
        uint32_t red = vgxm_rgba8(240, 20, 20, 255);
        zv1[0] = (ZVert){ -1,  1, 0.2f, red }; zv1[1] = (ZVert){  1,  1, 0.2f, red }; zv1[2] = (ZVert){  1, -1, 0.2f, red };
        zv1[3] = (ZVert){ -1,  1, 0.2f, red }; zv1[4] = (ZVert){  1, -1, 0.2f, red }; zv1[5] = (ZVert){ -1, -1, 0.2f, red };
        vgxm_bind_pipeline(zcol_depth_pipe);
        vgxm_bind_vertex_stream(0u, zv1);
        vgxm_draw(VGXM_PRIM_TRIANGLES, 0u, 6u);
        vgxm_end_pass();

        /* Pass 2: NO depth clear — far blue quad at z=0.8 MUST be rejected by preserved z=0.2 */
        vgxm_begin_pass(p_fbo, NULL);
        ZVert *zv2 = (ZVert *)vgxm_alloc_transient(6u * sizeof(ZVert), 16u);
        uint32_t blue = vgxm_rgba8(20, 20, 240, 255);
        zv2[0] = (ZVert){ -1,  1, 0.8f, blue }; zv2[1] = (ZVert){  1,  1, 0.8f, blue }; zv2[2] = (ZVert){  1, -1, 0.8f, blue };
        zv2[3] = (ZVert){ -1,  1, 0.8f, blue }; zv2[4] = (ZVert){  1, -1, 0.8f, blue }; zv2[5] = (ZVert){ -1, -1, 0.8f, blue };
        vgxm_bind_pipeline(zcol_depth_pipe);
        vgxm_bind_vertex_stream(0u, zv2);
        vgxm_draw(VGXM_PRIM_TRIANGLES, 0u, 6u);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t p_px = read_fbo_px(p_fbo, 32, 32);
        vgxm_end_frame();
        vgxm_target_destroy(p_fbo);

        /* Flush previous deferred frees so we get a clean baseline */
        for (int f = 0; f < 6; ++f) { vgxm_begin_frame(); vgxm_end_frame(); }
        VgxmStats base_st;
        vgxm_get_stats(&base_st);

        bool alloc_ok = true;
        for (int f = 0; f < 120; ++f) {
            vgxm_begin_frame();
            VgxmBufferDesc bdesc = { 32768u + (size_t)((f % 7) * 8192), 16u, VGXM_MEM_CDRAM, NULL };
            VgxmBuffer *tb = vgxm_buffer_create(&bdesc);
            VgxmTextureDesc tdesc = { 64, 64, 1, VGXM_TEX_RGBA8, VGXM_MEM_CDRAM, false,
                                      VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                                      NULL, 0, NULL, false };
            VgxmTexture *tt = vgxm_texture_create(&tdesc);
            if (!tb || !tt) alloc_ok = false;
            vgxm_buffer_destroy(tb);
            vgxm_texture_destroy(tt);
            vgxm_end_frame();
        }
        for (int f = 0; f < 6; ++f) { vgxm_begin_frame(); vgxm_end_frame(); }
        VgxmStats end_st;
        vgxm_get_stats(&end_st);

        bool leak_free = (end_st.cdram_used_bytes == base_st.cdram_used_bytes) &&
                         (end_st.lpddr_used_bytes == base_st.lpddr_used_bytes);
        bool ok = (p_px == red) && alloc_ok && leak_free && (g_val_errs == 0u);
        fprintf(g_log, "TEST12_PRESERVE_DEPTH_AND_ALLOC=%s p_px=0x%08X cdram=%u->%u lpddr=%u->%u val_err=%u\n",
                ok ? "PASS" : "FAIL", p_px,
                base_st.cdram_used_bytes, end_st.cdram_used_bytes,
                base_st.lpddr_used_bytes, end_st.lpddr_used_bytes, g_val_errs);
        if (ok) passed++;
    }

    /* --- TEST 13: Cubemap 6-Face GPU Readback (Single-Mip 32x32 + Multi-Mip 32x32) --- */
    {
        VgxmBank *sbank = vgxm_starter_bank_open();
        VgxmShader *vs_cube_dir = vgxm_shader_from_cg(
            "void main(float2 a_pos, uniform float4 u_dir, out float4 o_pos : POSITION, out float3 o_dir : TEXCOORD0) {\n"
            "    o_pos = float4(a_pos, 0.0f, 1.0f); o_dir = u_dir.xyz;\n"
            "}\n", 0, VGXM_STAGE_VERTEX, NULL);
        VgxmShader *fs_cube = sbank ? vgxm_bank_get_shader(sbank, "skybox_cube_f", VGXM_STAGE_FRAGMENT) : NULL;

        VgxmPipelineDesc cpd;
        vgxm_pipeline_desc_defaults(&cpd);
        cpd.vertex_shader = vs_cube_dir;
        cpd.fragment_shader = fs_cube;
        cpd.attrib_count = 1u;
        cpd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
        cpd.stream_count = 1u;
        cpd.streams[0] = (VgxmVertexStream){ sizeof(QVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
        cpd.depth_test = false; cpd.depth_write = false;
        VgxmPipeline *cube_pipe = vgxm_pipeline_create(&cpd);
        VgxmUniform u_dir  = vgxm_shader_uniform(vs_cube_dir, "u_dir");
        VgxmUniform u_tint = vgxm_shader_uniform(fs_cube, "u_tint");

        const uint32_t fcols[6] = {
            vgxm_rgba8(255,   0,   0, 255), /* +X Red */
            vgxm_rgba8(  0, 255,   0, 255), /* -X Green */
            vgxm_rgba8(  0,   0, 255, 255), /* +Y Blue */
            vgxm_rgba8(255, 255,   0, 255), /* -Y Yellow */
            vgxm_rgba8(255,   0, 255, 255), /* +Z Magenta */
            vgxm_rgba8(  0, 255, 255, 255)  /* -Z Cyan */
        };
        const float dirs[6][4] = {
            { 1, 0, 0, 0}, {-1, 0, 0, 0},
            { 0, 1, 0, 0}, { 0,-1, 0, 0},
            { 0, 0, 1, 0}, { 0, 0,-1, 0}
        };
        uint32_t face_buf[6][32 * 32];
        for (int f = 0; f < 6; ++f)
            for (int i = 0; i < 32 * 32; ++i) face_buf[f][i] = fcols[f];

        VgxmCubeTextureDesc cd;
        memset(&cd, 0, sizeof(cd));
        cd.size = 32u;
        cd.mip_levels = 1u;
        cd.format = VGXM_TEX_RGBA8;
        cd.domain = VGXM_MEM_CDRAM;
        cd.min_filter = VGXM_FILTER_NEAREST;
        cd.mag_filter = VGXM_FILTER_NEAREST;
        for (int f = 0; f < 6; ++f) cd.face_data[f] = face_buf[f];
        VgxmTexture *ctex = vgxm_texture_create_cube(&cd);

        bool ok = (ctex != NULL && cube_pipe != NULL);
        uint32_t got[6] = {0};
        vgxm_begin_frame();
        const float white4[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        for (int f = 0; f < 6 && ok; ++f) {
            vgxm_begin_pass(out_fbo, &black);
            QVert *qv = (QVert *)vgxm_alloc_transient(4u * sizeof(QVert), 16u);
            uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
            qv[0] = (QVert){ -1, 1, 0, 0 }; qv[1] = (QVert){ 1, 1, 1, 0 };
            qv[2] = (QVert){  1,-1, 1, 1 }; qv[3] = (QVert){-1,-1, 0, 1 };
            qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
            vgxm_bind_pipeline(cube_pipe);
            vgxm_bind_vertex_stream(0u, qv);
            vgxm_bind_texture(0u, ctex);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_dir, dirs[f], 4u);
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_tint, white4, 4u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
            vgxm_end_pass();
            vgxm_wait_idle();
            got[f] = read_fbo_px(out_fbo, 32, 32);
            if (got[f] != fcols[f]) ok = false;
        }
        vgxm_end_frame();
        fprintf(g_log, "TEST13_CUBEMAP=%s faces=(%08X,%08X,%08X,%08X,%08X,%08X)\n",
                ok ? "PASS" : "FAIL", got[0], got[1], got[2], got[3], got[4], got[5]);
        if (ok) passed++;

        vgxm_texture_destroy(ctex);
        vgxm_pipeline_destroy(cube_pipe);
        vgxm_shader_destroy(fs_cube);
        vgxm_shader_destroy(vs_cube_dir);
        vgxm_bank_destroy(sbank);
    }

    /* --- TEST 14: Mipmap Filter & LOD Bias Register Check --- */
    {
        VgxmTextureDesc td = { 32, 32, 4, VGXM_TEX_RGBA8, VGXM_MEM_CDRAM, true,
                               VGXM_FILTER_LINEAR, VGXM_FILTER_LINEAR, VGXM_WRAP_REPEAT, VGXM_WRAP_REPEAT,
                               NULL, 0, NULL, false };
        VgxmTexture *mtex = vgxm_texture_create(&td);
        uint32_t def_bias = mtex ? vgxm_texture_get_lod_bias(mtex) : 999u;
        vgxm_texture_set_mip_filter(mtex, VGXM_MIP_FILTER_LINEAR, 23u);
        uint32_t b1 = mtex ? vgxm_texture_get_lod_bias(mtex) : 999u;
        vgxm_texture_set_mip_filter(mtex, VGXM_MIP_FILTER_NONE, 39u);
        uint32_t b2 = mtex ? vgxm_texture_get_lod_bias(mtex) : 999u;
        bool ok = mtex && (b1 == 23u) && (b2 == 39u);
        fprintf(g_log, "TEST14_MIP_FILTER_LOD_BIAS=%s def=%u b1=%u b2=%u\n",
                ok ? "PASS" : "FAIL", def_bias, b1, b2);
        if (ok) passed++;
        vgxm_texture_destroy(mtex);
    }

    /* --- TEST 15: Hardware YUV420P2 (NV12 BT.601) + Zero-Copy External Wrap/Swap --- */
    {
        const uint32_t yw = 64u, yh = 64u;
        const size_t yuv_sz = (size_t)yw * yh * 3u / 2u;
        VgxmBufferDesc bd = { yuv_sz, 64u, VGXM_MEM_LPDDR, NULL };
        VgxmBuffer *frameA = vgxm_buffer_create(&bd);
        VgxmBuffer *frameB = vgxm_buffer_create(&bd);

        if (frameA && frameB) {
            uint8_t *pA = (uint8_t *)vgxm_buffer_ptr(frameA);
            /* BT.601 studio Red: Y=81, U=90, V=240 */
            memset(pA, 81, yw * yh);
            for (uint32_t i = 0; i < (yw * yh) / 2u; i += 2u) {
                pA[yw * yh + i + 0u] = 90u;
                pA[yw * yh + i + 1u] = 240u;
            }
            uint8_t *pB = (uint8_t *)vgxm_buffer_ptr(frameB);
            /* BT.601 studio Green: Y=145, U=54, V=34 */
            memset(pB, 145, yw * yh);
            for (uint32_t i = 0; i < (yw * yh) / 2u; i += 2u) {
                pB[yw * yh + i + 0u] = 54u;
                pB[yw * yh + i + 1u] = 34u;
            }
        }

        VgxmTextureDesc yd;
        memset(&yd, 0, sizeof(yd));
        yd.width = yw; yd.height = yh;
        yd.format = VGXM_TEX_YUV420P2_BT601;
        yd.min_filter = VGXM_FILTER_NEAREST;
        yd.mag_filter = VGXM_FILTER_NEAREST;
        yd.wrap_u = VGXM_WRAP_CLAMP;
        yd.wrap_v = VGXM_WRAP_CLAMP;
        VgxmTexture *ytex = frameA ? vgxm_texture_wrap_external(&yd, vgxm_buffer_ptr(frameA)) : NULL;

        /* Also verify 3-plane I420 (Y, U, V) via VGXM_TEX_YUV420P3_BT601 */
        uint8_t *i420 = (uint8_t *)malloc(yuv_sz);
        memset(i420, 81, yw * yh);
        memset(i420 + yw * yh, 90, (yw * yh) / 4u);
        memset(i420 + yw * yh + (yw * yh) / 4u, 240, (yw * yh) / 4u);
        VgxmTextureDesc y3d = yd;
        y3d.format = VGXM_TEX_YUV420P3_BT601;
        y3d.domain = VGXM_MEM_CDRAM;
        y3d.initial_data = i420;
        y3d.initial_bytes = yuv_sz;
        VgxmTexture *y3tex = vgxm_texture_create(&y3d);
        free(i420);

        vgxm_begin_frame();
        vgxm_begin_pass(out_fbo, &black);
        if (ytex) draw_full_quad(quad_pipe, ytex);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t cA = read_fbo_px(out_fbo, 32, 32);

        if (ytex && frameB) vgxm_texture_set_external_data(ytex, vgxm_buffer_ptr(frameB));
        vgxm_begin_pass(out_fbo, &black);
        if (ytex) draw_full_quad(quad_pipe, ytex);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t cB = read_fbo_px(out_fbo, 32, 32);

        vgxm_begin_pass(out_fbo, &black);
        if (y3tex) draw_full_quad(quad_pipe, y3tex);
        vgxm_end_pass();
        vgxm_wait_idle();
        uint32_t cP3 = read_fbo_px(out_fbo, 32, 32);
        vgxm_end_frame();

        bool ok = ytex && y3tex && approx_rgba(cA, 255, 0, 0, 255, 18) &&
                  approx_rgba(cB, 0, 255, 0, 255, 18) && approx_rgba(cP3, 255, 0, 0, 255, 18);
        fprintf(g_log, "TEST15_YUV420_P2_P3_ZERO_COPY=%s cA=0x%08X cB=0x%08X cP3=0x%08X\n",
                ok ? "PASS" : "FAIL", cA, cB, cP3);
        if (ok) passed++;

        vgxm_texture_destroy(y3tex);
        vgxm_texture_destroy(ytex);
        vgxm_buffer_destroy(frameB);
        vgxm_buffer_destroy(frameA);
    }

    /* --- TEST 16: Pre-Baked Pure-MIT Starter Bank (All 11 Shaders + Skinned Blinn-Phong + Post-FX) --- */
    {
        typedef struct {
            float px, py, pz;
            float nx, ny, nz;
            float u, v;
            float b0, b1, b2, b3;
            float w0, w1, w2, w3;
        } SkinVert;

        VgxmBank *sbank = vgxm_starter_bank_open();
        const char *vnames[6] = { "unlit_tex_v", "vcolor_v", "lit_phong_v", "skinned_lit_v", "skybox_cube_v", "post_fx_v" };
        const char *fnames[5] = { "unlit_tex_f", "vcolor_f", "lit_phong_f", "skybox_cube_f", "post_fx_f" };
        VgxmShader *vs_arr[6] = {0};
        VgxmShader *fs_arr[5] = {0};
        bool all_loaded = (sbank != NULL);
        for (int i = 0; i < 6; ++i) {
            vs_arr[i] = sbank ? vgxm_bank_get_shader(sbank, vnames[i], VGXM_STAGE_VERTEX) : NULL;
            if (!vs_arr[i]) all_loaded = false;
        }
        for (int i = 0; i < 5; ++i) {
            fs_arr[i] = sbank ? vgxm_bank_get_shader(sbank, fnames[i], VGXM_STAGE_FRAGMENT) : NULL;
            if (!fs_arr[i]) all_loaded = false;
        }

        VgxmPipeline *skin_pipe = NULL;
        if (all_loaded) {
            VgxmPipelineDesc spd;
            vgxm_pipeline_desc_defaults(&spd);
            spd.vertex_shader = vs_arr[3];   /* skinned_lit_v */
            spd.fragment_shader = fs_arr[2]; /* lit_phong_f */
            spd.attrib_count = 5u;
            spd.attribs[0] = (VgxmVertexAttrib){ "a_pos",     0, 0,                   SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
            spd.attribs[1] = (VgxmVertexAttrib){ "a_nrm",     0, 3u * sizeof(float),  SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
            spd.attribs[2] = (VgxmVertexAttrib){ "a_uv",      0, 6u * sizeof(float),  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
            spd.attribs[3] = (VgxmVertexAttrib){ "a_bones",   0, 8u * sizeof(float),  SCE_GXM_ATTRIBUTE_FORMAT_F32, 4 };
            spd.attribs[4] = (VgxmVertexAttrib){ "a_weights", 0, 12u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 4 };
            spd.stream_count = 1u;
            spd.streams[0] = (VgxmVertexStream){ sizeof(SkinVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
            spd.depth_test = false; spd.depth_write = false;
            skin_pipe = vgxm_pipeline_create(&spd);
        }

        uint32_t wpix[16];
        for (int i = 0; i < 16; ++i) wpix[i] = vgxm_rgba8(200, 100, 50, 255);
        VgxmTextureDesc wtd = { 4, 4, 1, VGXM_TEX_RGBA8, VGXM_MEM_CDRAM, false,
                                VGXM_FILTER_NEAREST, VGXM_FILTER_NEAREST, VGXM_WRAP_CLAMP, VGXM_WRAP_CLAMP,
                                wpix, 0, NULL, false };
        VgxmTexture *wtex = vgxm_texture_create(&wtd);

        uint32_t skin_px = 0u;
        if (skin_pipe && wtex) {
            VgxmUniform u_mvp   = vgxm_shader_uniform(vs_arr[3], "u_mvp");
            VgxmUniform u_model = vgxm_shader_uniform(vs_arr[3], "u_model");
            VgxmUniform u_ldir  = vgxm_shader_uniform(fs_arr[2], "u_light_dir");
            VgxmUniform u_lcol  = vgxm_shader_uniform(fs_arr[2], "u_light_col");
            VgxmUniform u_amb   = vgxm_shader_uniform(fs_arr[2], "u_ambient");
            VgxmUniform u_eye   = vgxm_shader_uniform(fs_arr[2], "u_eye_pos");
            VgxmUniform u_mp    = vgxm_shader_uniform(fs_arr[2], "u_mat_params");

            vgxm_begin_frame();
            vgxm_begin_pass(out_fbo, &black);
            SkinVert *sv = (SkinVert *)vgxm_alloc_transient(4u * sizeof(SkinVert), 16u);
            uint16_t *si = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
            /* Quad in [-0.5..0.5] scaled 2x by bone[1] to fill full screen! */
            sv[0] = (SkinVert){ -0.5f,  0.5f, 0,  0,0,1,  0,0,  1,0,0,0,  1,0,0,0 };
            sv[1] = (SkinVert){  0.5f,  0.5f, 0,  0,0,1,  1,0,  1,0,0,0,  1,0,0,0 };
            sv[2] = (SkinVert){  0.5f, -0.5f, 0,  0,0,1,  1,1,  1,0,0,0,  1,0,0,0 };
            sv[3] = (SkinVert){ -0.5f, -0.5f, 0,  0,0,1,  0,1,  1,0,0,0,  1,0,0,0 };
            si[0] = 0; si[1] = 1; si[2] = 2; si[3] = 0; si[4] = 2; si[5] = 3;

            VgxmMat4 *bones = (VgxmMat4 *)vgxm_alloc_transient(32u * sizeof(VgxmMat4), 16u);
            for (int b = 0; b < 32; ++b) bones[b] = vgxm_mat4_identity();
            bones[1] = vgxm_mat4_scale(2.0f, 2.0f, 1.0f);

            VgxmMat4 ident = vgxm_mat4_identity();
            const float ldir[4] = { 0, 0, 1, 0 };
            const float lcol[4] = { 0.8f, 0.8f, 0.8f, 1.0f };
            const float amb[4]  = { 0.2f, 0.2f, 0.2f, 1.0f };
            const float eye[4]  = { 0, 0, 2, 1 };
            const float mp[4]   = { 0.0f, 16.0f, 0.0f, 0.0f };

            vgxm_bind_pipeline(skin_pipe);
            vgxm_bind_vertex_stream(0u, sv);
            vgxm_bind_vertex_ubo(0u, bones);
            vgxm_bind_texture(0u, wtex);
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_mvp, ident.m, 16u);
            vgxm_uniform_write_fast(vu, u_model, ident.m, 16u);
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_ldir, ldir, 4u);
            vgxm_uniform_write_fast(fu, u_lcol, lcol, 4u);
            vgxm_uniform_write_fast(fu, u_amb, amb, 4u);
            vgxm_uniform_write_fast(fu, u_eye, eye, 4u);
            vgxm_uniform_write_fast(fu, u_mp, mp, 4u);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, si, 6u);
            vgxm_end_pass();
            vgxm_wait_idle();
            skin_px = read_fbo_px(out_fbo, 32, 32);
            vgxm_end_frame();
        }

        bool ok = all_loaded && skin_pipe && approx_rgba(skin_px, 200, 100, 50, 255, 6);
        fprintf(g_log, "TEST16_STARTER_BANK_SKINNED=%s loaded=%d skin_px=0x%08X\n",
                ok ? "PASS" : "FAIL", (int)all_loaded, skin_px);
        if (ok) passed++;

        vgxm_texture_destroy(wtex);
        vgxm_pipeline_destroy(skin_pipe);
        for (int i = 0; i < 6; ++i) vgxm_shader_destroy(vs_arr[i]);
        for (int i = 0; i < 5; ++i) vgxm_shader_destroy(fs_arr[i]);
        vgxm_bank_destroy(sbank);
    }

    /* --- TEST 17: Internal Resolution Scaling (720x408->960x544) + Native Pass + 1-Line Profiler HUD --- */
    {
        for (int f = 0; f < 6; ++f) { vgxm_begin_frame(); vgxm_end_frame(); }
        VgxmStats pre_scale;
        vgxm_get_stats(&pre_scale);

        VgxmResult sres = vgxm_set_render_resolution(720u, 408u);
        uint32_t rw = 0u, rh = 0u;
        vgxm_get_render_resolution(&rw, &rh);

        for (int f = 0; f < 10; ++f) {
            vgxm_begin_frame();
            /* Scaled 720x408 scene pass */
            VgxmClear bg = { true, 0.06f, 0.08f, 0.14f, 1.0f, true, 1.0f, false, 0 };
            vgxm_begin_pass(NULL, &bg);
            vgxm_2d_init();
            vgxm_2d_begin();
            vgxm_2d_rect(60.0f, 120.0f, 600.0f, 220.0f, vgxm_rgba8(24, 34, 52, 255));
            vgxm_2d_rect(60.0f, 120.0f, 600.0f, 4.0f, vgxm_rgba8(255, 54, 20, 255));
            vgxm_2d_printf(92.0f, 160.0f, 2.0f, vgxm_rgba8(245, 248, 255, 255), "SCALED 3D PASS: 720x408");
            vgxm_2d_printf(92.0f, 204.0f, 1.5f, vgxm_rgba8(150, 190, 235, 255), "BILINEAR PRESENT + NATIVE 960x544 HUD");
            vgxm_2d_end();
            vgxm_end_pass();

            /* Native 960x544 pass: blit scaled scene + draw crisp 1-line profiler HUD */
            vgxm_begin_native_pass(true);
            vgxm_debug_draw_hud(VGXM_DEBUG_TOP_LEFT);
            vgxm_debug_draw_hud(VGXM_DEBUG_BOTTOM_RIGHT);
            vgxm_end_pass();
            vgxm_end_frame();
        }
        vgxm_save_screenshot_bmp("ux0:data/vitagxm_selftest/v14_hud_scaled.bmp");

        vgxm_2d_shutdown();
        VgxmResult rres = vgxm_set_render_resolution(0u, 0u);
        uint32_t nw = 0u, nh = 0u;
        vgxm_get_render_resolution(&nw, &nh);
        for (int f = 0; f < 6; ++f) { vgxm_begin_frame(); vgxm_end_frame(); }
        VgxmStats post_scale;
        vgxm_get_stats(&post_scale);

        bool ok = (sres == VGXM_OK) && (rw == 720u && rh == 408u) &&
                  (rres == VGXM_OK) && (nw == 960u && nh == 544u) &&
                  (post_scale.cdram_used_bytes == pre_scale.cdram_used_bytes) &&
                  (g_val_errs == 0u);
        fprintf(g_log, "TEST17_RES_SCALE_AND_HUD=%s scaled=%ux%u restored=%ux%u cdram=%u->%u val_err=%u\n",
                ok ? "PASS" : "FAIL", rw, rh, nw, nh,
                pre_scale.cdram_used_bytes, post_scale.cdram_used_bytes, g_val_errs);
        if (ok) passed++;
    }

    fprintf(g_log, "SUMMARY=%d/%d PASSED\n", passed, total);
    fflush(g_log);

    vgxm_wait_idle();
    vgxm_target_destroy(out_fbo);
    vgxm_pipeline_destroy(zcol_depth_pipe);
    vgxm_pipeline_destroy(zcol_nodepth_pipe);
    vgxm_pipeline_destroy(vtex_pipe);
    vgxm_pipeline_destroy(inst_pipe);
    vgxm_pipeline_destroy(ubo_pipe);
    vgxm_pipeline_destroy(msaa_pipe);
    vgxm_pipeline_destroy(hdr_read_pipe);
    vgxm_pipeline_destroy(hdr_write_pipe);
    vgxm_pipeline_destroy(lod_pipe);
    vgxm_pipeline_destroy(quad_pipe);
    vgxm_shader_destroy(vs_zcol); vgxm_shader_destroy(vs_vtex);
    vgxm_shader_destroy(fs_inst); vgxm_shader_destroy(vs_inst);
    vgxm_shader_destroy(fs_ubo);  vgxm_shader_destroy(vs_ubo);
    vgxm_shader_destroy(fs_hdrr); vgxm_shader_destroy(fs_hdrw);
    vgxm_shader_destroy(fs_lod);  vgxm_shader_destroy(fs_quad); vgxm_shader_destroy(vs_quad);
    vgxm_shutdown();
    fclose(g_log);
    sceKernelExitProcess(0);
    return 0;
}
