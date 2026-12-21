/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM Automated On-Device Hardware Self-Test Suite (6 GPU Readback Checks)
 *   1. SGX543 Morton texture swizzle (4-quadrant pixel check)
 *   2. P8_RGBA paletted texture + live vgxm_texture_set_palette() swap
 *   3. VGXM_COLOR_RGBA16F HDR FBO (HALF4 output >1.0 preservation + tonemap readback)
 *   4. Explicit UBO binding (vgxm_bind_vertex_ubo + vgxm_bind_fragment_ubo BUFFER[0])
 *   5. Instanced drawing (vgxm_draw_instanced + per-instance vertex stream)
 *   6. 4x MSAA offscreen render target resolve
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>

#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, u, v; } QVert;
typedef struct { float ox, oy; uint32_t col; } InstData;

static const char kQuadV[] =
    "void main(float2 a_pos, float2 a_uv, out float4 o_pos : POSITION, out float2 o_uv : TEXCOORD0) {\n"
    "    o_pos = float4(a_pos, 0.0f, 1.0f); o_uv = a_uv;\n"
    "}\n";
static const char kQuadF[] =
    "float4 main(float2 v_uv : TEXCOORD0, uniform sampler2D u_tex : TEXUNIT0) : COLOR {\n"
    "    return tex2D(u_tex, v_uv);\n"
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

static FILE *g_log;
static void err_cb(VgxmResult code, const char *where, const char *msg) {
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

int main(void) {
    sceIoMkdir("ux0:data/vitagxm_selftest", 0777);
    g_log = fopen("ux0:data/vitagxm_selftest/log.txt", "w");
    vgxm_set_error_callback(err_cb);

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.enable_runtime_cg = true;
    desc.cdram_pool_bytes = 24u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 12u * 1024u * 1024u;
    if (vgxm_init(&desc) != VGXM_OK) {
        if (g_log) { fprintf(g_log, "vgxm_init FAILED\n"); fclose(g_log); }
        sceKernelExitProcess(1);
    }

    VgxmShader *vs_quad = vgxm_shader_from_cg(kQuadV, 0, VGXM_STAGE_VERTEX, NULL);
    VgxmShader *fs_quad = vgxm_shader_from_cg(kQuadF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *fs_hdrw = vgxm_shader_from_cg(kHdrWriteF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *fs_hdrr = vgxm_shader_from_cg(kHdrReadF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *vs_ubo  = vgxm_shader_from_cg(kUboV, 0, VGXM_STAGE_VERTEX, NULL);
    VgxmShader *fs_ubo  = vgxm_shader_from_cg(kUboF, 0, VGXM_STAGE_FRAGMENT, NULL);
    VgxmShader *vs_inst = vgxm_shader_from_cg(kInstV, 0, VGXM_STAGE_VERTEX, NULL);
    VgxmShader *fs_inst = vgxm_shader_from_cg(kInstF, 0, VGXM_STAGE_FRAGMENT, NULL);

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

    /* HDR writer pipeline (HALF4 output) */
    pd.fragment_shader = fs_hdrw;
    pd.output_format = SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4;
    VgxmPipeline *hdr_write_pipe = vgxm_pipeline_create(&pd);

    /* HDR reader pipeline (UCHAR4 output) */
    pd.fragment_shader = fs_hdrr;
    pd.output_format = SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;
    VgxmPipeline *hdr_read_pipe = vgxm_pipeline_create(&pd);

    /* 4x MSAA writer pipeline */
    pd.fragment_shader = fs_quad;
    pd.msaa = SCE_GXM_MULTISAMPLE_4X;
    VgxmPipeline *msaa_pipe = vgxm_pipeline_create(&pd);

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

    /* Instanced pipeline (stream 0 = per-vertex, stream 1 = per-instance) */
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

    VgxmTargetDesc fd;
    vgxm_target_desc_defaults(&fd, 64u, 64u);
    fd.with_depth = false;
    fd.scenes_per_frame = 8u;
    VgxmTarget *out_fbo = vgxm_target_create(&fd);

    int passed = 0, total = 6;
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

        /* Expect (2.0*0.5=1.0 -> 255, 0.5*0.5=0.25 -> 64, 0.25*0.5=0.125 -> 32) */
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
        /* Half-width quad [-0.5..+0.5] x [-1..+1] */
        qv[0] = (QVert){ -0.5f,  1.0f, 0, 0 };
        qv[1] = (QVert){  0.5f,  1.0f, 0, 0 };
        qv[2] = (QVert){  0.5f, -1.0f, 0, 0 };
        qv[3] = (QVert){ -0.5f, -1.0f, 0, 0 };
        qi[0] = 0; qi[1] = 1; qi[2] = 2; qi[3] = 0; qi[4] = 2; qi[5] = 3;
        inst[0] = (InstData){ -0.5f, 0.0f, vgxm_rgba8(255, 0, 255, 255) }; /* Left: Magenta */
        inst[1] = (InstData){  0.5f, 0.0f, vgxm_rgba8(0, 255, 128, 255) }; /* Right: Mint */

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
        bool ok = msaa_fbo && msaa_pipe && approx_ch(px, 0, 255, 3) && approx_ch(px, 8, 128, 3) && approx_ch(px, 16, 16, 3);
        fprintf(g_log, "TEST6_MSAA_4X=%s px=0x%08X\n", ok ? "PASS" : "FAIL", px);
        if (ok) passed++;
        vgxm_end_frame();
        vgxm_target_destroy(msaa_fbo);
        vgxm_texture_destroy(otex);
    }

    fprintf(g_log, "SUMMARY=%d/%d PASSED\n", passed, total);
    fflush(g_log);

    vgxm_wait_idle();
    vgxm_target_destroy(out_fbo);
    vgxm_pipeline_destroy(inst_pipe);
    vgxm_pipeline_destroy(ubo_pipe);
    vgxm_pipeline_destroy(msaa_pipe);
    vgxm_pipeline_destroy(hdr_read_pipe);
    vgxm_pipeline_destroy(hdr_write_pipe);
    vgxm_pipeline_destroy(quad_pipe);
    vgxm_shader_destroy(fs_inst); vgxm_shader_destroy(vs_inst);
    vgxm_shader_destroy(fs_ubo);  vgxm_shader_destroy(vs_ubo);
    vgxm_shader_destroy(fs_hdrr); vgxm_shader_destroy(fs_hdrw);
    vgxm_shader_destroy(fs_quad); vgxm_shader_destroy(vs_quad);
    vgxm_shutdown();
    fclose(g_log);
    sceKernelExitProcess(0);
    return 0;
}
