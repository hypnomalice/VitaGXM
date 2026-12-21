/* VitaGXM Example 01: Textured 3D Cube + Offscreen FBO-to-Texture Preview
 *
 * Demonstrates:
 *  - Zero-vitaGL direct SceGxm initialization via VitaGXM
 *  - Resident CDRAM static VBO + IBO
 *  - Procedural RGBA8 texture upload + sampler control
 *  - Offscreen render target (320x184 FBO with depth) sampled as a live HUD texture
 *  - Per-frame transient ring allocation for dynamic 2D overlay quads
 *  - Locked 60 FPS telemetry logging to ux0:data/vitagxm_demo/log.txt
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_math.h>

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/power.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned int _newlib_heap_size_user = 64 * 1024 * 1024;

typedef struct {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
} CubeVert;

typedef struct {
    float x, y;
    float u, v;
} QuadVert;

static const char kCubeVertCg[] =
    "void main(\n"
    "    float3 a_pos,\n"
    "    float3 a_nrm,\n"
    "    float2 a_uv,\n"
    "    uniform float4x4 u_mvp,\n"
    "    uniform float4x4 u_model,\n"
    "    out float4 o_pos : POSITION,\n"
    "    out float3 o_nrm : TEXCOORD0,\n"
    "    out float2 o_uv  : TEXCOORD1)\n"
    "{\n"
    "    o_pos = mul(u_mvp, float4(a_pos, 1.0f));\n"
    "    o_nrm = normalize(mul((float3x3)u_model, a_nrm));\n"
    "    o_uv  = a_uv;\n"
    "}\n";

static const char kCubeFragCg[] =
    "float4 main(\n"
    "    float3 v_nrm : TEXCOORD0,\n"
    "    float2 v_uv  : TEXCOORD1,\n"
    "    uniform sampler2D u_tex : TEXUNIT0,\n"
    "    uniform float4 u_tint) : COLOR\n"
    "{\n"
    "    float3 ldir = normalize(float3(0.45f, 0.75f, 0.55f));\n"
    "    float ndl = max(dot(normalize(v_nrm), ldir), 0.0f);\n"
    "    float lit = 0.28f + 0.72f * ndl;\n"
    "    float4 texel = tex2D(u_tex, v_uv);\n"
    "    return float4(texel.rgb * u_tint.rgb * lit, texel.a * u_tint.a);\n"
    "}\n";

static const char kQuadVertCg[] =
    "void main(\n"
    "    float2 a_pos,\n"
    "    float2 a_uv,\n"
    "    out float4 o_pos : POSITION,\n"
    "    out float2 o_uv  : TEXCOORD0)\n"
    "{\n"
    "    o_pos = float4(a_pos.x, a_pos.y, 0.0f, 1.0f);\n"
    "    o_uv  = a_uv;\n"
    "}\n";

static const char kQuadFragCg[] =
    "float4 main(\n"
    "    float2 v_uv : TEXCOORD0,\n"
    "    uniform sampler2D u_tex : TEXUNIT0) : COLOR\n"
    "{\n"
    "    return tex2D(u_tex, v_uv);\n"
    "}\n";

static const CubeVert kCubeVerts[24] = {
    /* +Z front */
    {-1,-1, 1,  0, 0, 1, 0, 1}, { 1,-1, 1,  0, 0, 1, 1, 1}, { 1, 1, 1,  0, 0, 1, 1, 0}, {-1, 1, 1,  0, 0, 1, 0, 0},
    /* -Z back */
    { 1,-1,-1,  0, 0,-1, 0, 1}, {-1,-1,-1,  0, 0,-1, 1, 1}, {-1, 1,-1,  0, 0,-1, 1, 0}, { 1, 1,-1,  0, 0,-1, 0, 0},
    /* +X right */
    { 1,-1, 1,  1, 0, 0, 0, 1}, { 1,-1,-1,  1, 0, 0, 1, 1}, { 1, 1,-1,  1, 0, 0, 1, 0}, { 1, 1, 1,  1, 0, 0, 0, 0},
    /* -X left */
    {-1,-1,-1, -1, 0, 0, 0, 1}, {-1,-1, 1, -1, 0, 0, 1, 1}, {-1, 1, 1, -1, 0, 0, 1, 0}, {-1, 1,-1, -1, 0, 0, 0, 0},
    /* +Y top */
    {-1, 1, 1,  0, 1, 0, 0, 1}, { 1, 1, 1,  0, 1, 0, 1, 1}, { 1, 1,-1,  0, 1, 0, 1, 0}, {-1, 1,-1,  0, 1, 0, 0, 0},
    /* -Y bottom */
    {-1,-1,-1,  0,-1, 0, 0, 1}, { 1,-1,-1,  0,-1, 0, 1, 1}, { 1,-1, 1,  0,-1, 0, 1, 0}, {-1,-1, 1,  0,-1, 0, 0, 0},
};

static const uint16_t kCubeIndices[36] = {
     0, 1, 2,  0, 2, 3,   4, 5, 6,  4, 6, 7,
     8, 9,10,  8,10,11,  12,13,14, 12,14,15,
    16,17,18, 16,18,19,  20,21,22, 20,22,23
};

static VgxmTexture *create_checker_texture(void) {
    enum { W = 128, H = 128 };
    uint32_t *px = (uint32_t *)malloc((size_t)W * H * sizeof(uint32_t));
    if (!px) return NULL;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int tile = ((x / 16) ^ (y / 16)) & 1;
            int border = (x < 4 || x >= W - 4 || y < 4 || y >= H - 4);
            if (border) {
                px[y * W + x] = 0xFFFFFFFFu;
            } else if (tile) {
                px[y * W + x] = 0xFFE6A83Cu; /* ABGR: warm teal-blue */
            } else {
                px[y * W + x] = 0xFFF4E4D0u; /* ABGR: soft cream */
            }
        }
    }
    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = W;
    td.height = H;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.wrap_u = VGXM_WRAP_REPEAT;
    td.wrap_v = VGXM_WRAP_REPEAT;
    td.initial_data = px;
    VgxmTexture *tex = vgxm_texture_create(&td);
    free(px);
    return tex;
}

int main(void) {
    if (scePowerGetArmClockFrequency() < 444) scePowerSetArmClockFrequency(444);
    sceIoMkdir("ux0:data/vitagxm_demo", 0777);
    FILE *log = fopen("ux0:data/vitagxm_demo/log.txt", "w");

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.enable_runtime_cg = true;
    desc.cdram_pool_bytes = 32u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;

    VgxmResult res = vgxm_init(&desc);
    if (log) { fprintf(log, "vgxm_init=%d\n", (int)res); fflush(log); }
    if (res != VGXM_OK) {
        if (log) fclose(log);
        sceKernelExitProcess(1);
    }

    /* Compile demo shaders (cached as .gxp files under ux0:data/vitagxm_demo/ after first run) */
    VgxmShader *cube_vs = vgxm_shader_from_cg(kCubeVertCg, 0, VGXM_STAGE_VERTEX,   "ux0:data/vitagxm_demo/cube_v.gxp");
    VgxmShader *cube_fs = vgxm_shader_from_cg(kCubeFragCg, 0, VGXM_STAGE_FRAGMENT, "ux0:data/vitagxm_demo/cube_f.gxp");
    VgxmShader *quad_vs = vgxm_shader_from_cg(kQuadVertCg, 0, VGXM_STAGE_VERTEX,   "ux0:data/vitagxm_demo/quad_v.gxp");
    VgxmShader *quad_fs = vgxm_shader_from_cg(kQuadFragCg, 0, VGXM_STAGE_FRAGMENT, "ux0:data/vitagxm_demo/quad_f.gxp");

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = cube_vs;
    pd.fragment_shader = cube_fs;
    pd.attrib_count = 3u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,               SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_nrm", 0, 3*sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[2] = (VgxmVertexAttrib){ "a_uv",  0, 6*sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(CubeVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.depth_test = true;
    pd.depth_write = true;
    pd.cull = VGXM_CULL_CCW;
    VgxmPipeline *cube_pipe = vgxm_pipeline_create(&pd);

    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = quad_vs;
    pd.fragment_shader = quad_fs;
    pd.attrib_count = 2u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,               SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, 2*sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(QuadVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.depth_test = false;
    pd.depth_write = false;
    pd.cull = VGXM_CULL_NONE;
    VgxmPipeline *quad_pipe = vgxm_pipeline_create(&pd);

    const SceGxmProgramParameter *u_mvp   = vgxm_shader_param(cube_vs, "u_mvp");
    const SceGxmProgramParameter *u_model = vgxm_shader_param(cube_vs, "u_model");
    const SceGxmProgramParameter *u_tint  = vgxm_shader_param(cube_fs, "u_tint");

    /* Static CDRAM VBO + IBO */
    VgxmBufferDesc bd = { sizeof(kCubeVerts), 16u, VGXM_MEM_CDRAM, kCubeVerts };
    VgxmBuffer *vbo = vgxm_buffer_create(&bd);
    VgxmBufferDesc id = { sizeof(kCubeIndices), 16u, VGXM_MEM_CDRAM, kCubeIndices };
    VgxmBuffer *ibo = vgxm_buffer_create(&id);
    VgxmTexture *tex = create_checker_texture();

    /* Offscreen 320x184 FBO with depth */
    VgxmTargetDesc td = { 320u, 184u, true, false, VGXM_MEM_CDRAM, SCE_GXM_MULTISAMPLE_NONE };
    VgxmTarget *fbo = vgxm_target_create(&td);

    if (log) {
        fprintf(log, "resources: cube_pipe=%p quad_pipe=%p vbo=%p ibo=%p tex=%p fbo=%p\n",
                (void *)cube_pipe, (void *)quad_pipe, (void *)vbo, (void *)ibo, (void *)tex, (void *)fbo);
        fflush(log);
    }

    float angle = 0.0f;
    for (uint32_t frame = 0; ; ++frame) {
        SceCtrlData ctrl;
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 && (ctrl.buttons & SCE_CTRL_START)) {
            break;
        }

        angle += 0.025f;
        VgxmMat4 view = vgxm_mat4_lookat(0.0f, 1.3f, 4.2f,  0.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f);
        VgxmMat4 proj = vgxm_mat4_perspective(1.0472f, 960.0f / 544.0f, 0.1f, 50.0f);
        VgxmMat4 model = vgxm_mat4_mul(vgxm_mat4_rotate_y(angle), vgxm_mat4_rotate_x(angle * 0.6f));
        VgxmMat4 mvp = vgxm_mat4_mul(proj, vgxm_mat4_mul(view, model));

        vgxm_begin_frame();

        /* Pass 1: Render tinted cube into offscreen 320x184 FBO */
        VgxmClear fbo_clear = { true, 0.08f, 0.05f, 0.16f, 1.0f, true, 1.0f };
        vgxm_begin_pass(fbo, &fbo_clear);
        vgxm_bind_pipeline(cube_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        {
            VgxmMat4 fbo_model = vgxm_mat4_mul(vgxm_mat4_rotate_y(-angle * 1.4f), vgxm_mat4_rotate_z(angle * 0.5f));
            VgxmMat4 fbo_mvp = vgxm_mat4_mul(proj, vgxm_mat4_mul(view, fbo_model));
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_set_floats(vu, u_mvp, fbo_mvp.m, 16u);
            vgxm_uniform_set_floats(vu, u_model, fbo_model.m, 16u);
            float tint[4] = { 1.0f, 0.55f, 0.85f, 1.0f };
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_set_floats(fu, u_tint, tint, 4u);
        }
        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        vgxm_end_pass();

        /* Pass 2: Main 960x544 swapchain (3D cube + PiP quad showing the offscreen FBO) */
        VgxmClear main_clear = { true, 0.07f, 0.10f, 0.18f, 1.0f, true, 1.0f };
        vgxm_begin_pass(NULL, &main_clear);
        vgxm_bind_pipeline(cube_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        {
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_set_floats(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_set_floats(vu, u_model, model.m, 16u);
            float tint[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_set_floats(fu, u_tint, tint, 4u);
        }
        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);

        /* Dynamic transient quad displaying FBO texture in top-right corner */
        QuadVert *qv = (QuadVert *)vgxm_alloc_transient(4u * sizeof(QuadVert), 16u);
        uint16_t *qi = (uint16_t *)vgxm_alloc_transient(6u * sizeof(uint16_t), 16u);
        if (qv && qi) {
            qv[0] = (QuadVert){ 0.35f,  0.35f, 0.0f, 1.0f };
            qv[1] = (QuadVert){ 0.95f,  0.35f, 1.0f, 1.0f };
            qv[2] = (QuadVert){ 0.95f,  0.95f, 1.0f, 0.0f };
            qv[3] = (QuadVert){ 0.35f,  0.95f, 0.0f, 0.0f };
            qi[0] = 0; qi[1] = 1; qi[2] = 2;
            qi[3] = 0; qi[4] = 2; qi[5] = 3;
            vgxm_bind_pipeline(quad_pipe);
            vgxm_bind_vertex_stream(0u, qv);
            vgxm_bind_texture(0u, vgxm_target_texture(fbo));
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, qi, 6u);
        }
        vgxm_end_pass();

        vgxm_end_frame();

        if (log && frame > 0 && (frame % 60u) == 0u) {
            VgxmStats st;
            vgxm_get_stats(&st);
            fprintf(log, "frame=%llu cpu=%.2fms end=%.2fms disp=%.2fms draws=%u verts=%u cdram=%u/%u err=%u\n",
                    (unsigned long long)st.frame_index, st.frame_cpu_ms, st.end_scene_ms,
                    st.display_queue_ms, st.draws, st.vertices,
                    st.cdram_used_bytes, st.cdram_total_bytes, st.display_errors);
            fflush(log);
        }
    }

    vgxm_wait_idle();
    vgxm_target_destroy(fbo);
    vgxm_texture_destroy(tex);
    vgxm_buffer_destroy(ibo);
    vgxm_buffer_destroy(vbo);
    vgxm_pipeline_destroy(quad_pipe);
    vgxm_pipeline_destroy(cube_pipe);
    vgxm_shader_destroy(quad_fs);
    vgxm_shader_destroy(quad_vs);
    vgxm_shader_destroy(cube_fs);
    vgxm_shader_destroy(cube_vs);
    vgxm_shutdown();

    if (log) fclose(log);
    sceKernelExitProcess(0);
    return 0;
}
