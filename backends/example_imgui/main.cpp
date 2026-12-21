/* SPDX-License-Identifier: MIT */
/*
 * Pure-MIT Dear ImGui + VitaGXM Hardware Demo (VGXM00005)
 * Renders a live 3D textured cube into an offscreen VgxmTarget FBO, displays it inside
 * an ImGui::Image() viewport alongside live telemetry, interactive controls, and the
 * standard Dear ImGui demo window — zero vitaGL, zero runtime shader compilation.
 */
#include "imgui.h"
#include "imgui_impl_vitagxm.h"

#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_math.h>

#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>

struct CubeVert {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
};

static const CubeVert kCubeVerts[24] = {
    { -1, -1,  1,   0,  0,  1,  0, 1 }, {  1, -1,  1,   0,  0,  1,  1, 1 },
    {  1,  1,  1,   0,  0,  1,  1, 0 }, { -1,  1,  1,   0,  0,  1,  0, 0 },
    {  1, -1, -1,   0,  0, -1,  0, 1 }, { -1, -1, -1,   0,  0, -1,  1, 1 },
    { -1,  1, -1,   0,  0, -1,  1, 0 }, {  1,  1, -1,   0,  0, -1,  0, 0 },
    {  1, -1,  1,   1,  0,  0,  0, 1 }, {  1, -1, -1,   1,  0,  0,  1, 1 },
    {  1,  1, -1,   1,  0,  0,  1, 0 }, {  1,  1,  1,   1,  0,  0,  0, 0 },
    { -1, -1, -1,  -1,  0,  0,  0, 1 }, { -1, -1,  1,  -1,  0,  0,  1, 1 },
    { -1,  1,  1,  -1,  0,  0,  1, 0 }, { -1,  1, -1,  -1,  0,  0,  0, 0 },
    { -1,  1,  1,   0,  1,  0,  0, 1 }, {  1,  1,  1,   0,  1,  0,  1, 1 },
    {  1,  1, -1,   0,  1,  0,  1, 0 }, { -1,  1, -1,   0,  1,  0,  0, 0 },
    { -1, -1, -1,   0, -1,  0,  0, 1 }, {  1, -1, -1,   0, -1,  0,  1, 1 },
    {  1, -1,  1,   0, -1,  0,  1, 0 }, { -1, -1,  1,   0, -1,  0,  0, 0 },
};

static const uint16_t kCubeIndices[36] = {
     0,  1,  2,   0,  2,  3,   4,  5,  6,   4,  6,  7,
     8,  9, 10,   8, 10, 11,  12, 13, 14,  12, 14, 15,
    16, 17, 18,  16, 18, 19,  20, 21, 22,  20, 22, 23,
};

template <typename TexId = ImTextureID>
static inline TexId to_imgui_tex(const VgxmTexture *t) {
    if constexpr (std::is_pointer<TexId>::value) {
        return reinterpret_cast<TexId>(const_cast<VgxmTexture *>(t));
    } else {
        return static_cast<TexId>(reinterpret_cast<std::uintptr_t>(t));
    }
}

static VgxmTexture *create_checker_tex() {
    const uint32_t sz = 128u;
    uint32_t *pix = static_cast<uint32_t *>(std::malloc(sz * sz * sizeof(uint32_t)));
    if (!pix) return nullptr;
    for (uint32_t y = 0; y < sz; ++y) {
        for (uint32_t x = 0; x < sz; ++x) {
            bool dark = (((x >> 4) ^ (y >> 4)) & 1u) != 0u;
            uint32_t r = dark ? 48u  : 240u;
            uint32_t g = dark ? 160u : 246u;
            uint32_t b = dark ? 240u : 255u;
            pix[y * sz + x] = 0xFF000000u | (b << 16) | (g << 8) | r;
        }
    }
    VgxmTextureDesc td;
    std::memset(&td, 0, sizeof(td));
    td.width = sz; td.height = sz;
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.wrap_u = VGXM_WRAP_REPEAT;
    td.wrap_v = VGXM_WRAP_REPEAT;
    td.initial_data = pix;
    VgxmTexture *tex = vgxm_texture_create(&td);
    std::free(pix);
    return tex;
}

int main() {
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);

    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    desc.cdram_pool_bytes = 32u * 1024u * 1024u;
    desc.lpddr_pool_bytes = 16u * 1024u * 1024u;
    if (vgxm_init(&desc) != VGXM_OK) sceKernelExitProcess(1);

    VgxmBank   *bank    = vgxm_bank_load_file("app0:shaders.gxb");
    VgxmShader *cube_vs = vgxm_bank_get_shader(bank, "cube_v", VGXM_STAGE_VERTEX);
    VgxmShader *cube_fs = vgxm_bank_get_shader(bank, "cube_f", VGXM_STAGE_FRAGMENT);
    vgxm_bank_destroy(bank);

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = cube_vs;
    pd.fragment_shader = cube_fs;
    pd.attrib_count = 3u;
    pd.attribs[0] = { "a_pos", 0, 0,                 SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[1] = { "a_nrm", 0, 3u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3 };
    pd.attribs[2] = { "a_uv",  0, 6u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0] = { sizeof(CubeVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.cull = VGXM_CULL_CW;
    VgxmPipeline *cube_pipe = vgxm_pipeline_create(&pd);

    VgxmUniform u_mvp   = vgxm_shader_uniform(cube_vs, "u_mvp");
    VgxmUniform u_model = vgxm_shader_uniform(cube_vs, "u_model");
    VgxmUniform u_tint  = vgxm_shader_uniform(cube_fs, "u_tint");

    VgxmBufferDesc vd = { sizeof(kCubeVerts), 16u, VGXM_MEM_CDRAM, kCubeVerts };
    VgxmBufferDesc id = { sizeof(kCubeIndices), 16u, VGXM_MEM_CDRAM, kCubeIndices };
    VgxmBuffer *vbo = vgxm_buffer_create(&vd);
    VgxmBuffer *ibo = vgxm_buffer_create(&id);
    VgxmTexture *tex = create_checker_tex();

    VgxmTargetDesc fbo_d;
    vgxm_target_desc_defaults(&fbo_d, 384u, 256u);
    VgxmTarget *fbo = vgxm_target_create(&fbo_d);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2(960.0f, 544.0f);
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    ImGui::StyleColorsDark();
    ImGui_ImplVitaGXM_Init();

    float angle = 0.0f;
    float spin_speed = 0.025f;
    float tint[4] = { 0.95f, 0.72f, 1.0f, 1.0f };
    bool show_demo = true;

    for (uint32_t frame = 0; ; ++frame) {
        SceCtrlData ctrl;
        std::memset(&ctrl, 0, sizeof(ctrl));
        sceCtrlPeekBufferPositive(0, &ctrl, 1);
        if (ctrl.buttons & SCE_CTRL_START) break;

        SceTouchData touch;
        std::memset(&touch, 0, sizeof(touch));
        sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1);
        if (touch.reportNum > 0) {
            io.AddMousePosEvent((float)touch.report[0].x * 0.5f, (float)touch.report[0].y * 0.5f);
            io.AddMouseButtonEvent(0, true);
        } else {
            io.AddMouseButtonEvent(0, false);
        }
        io.DeltaTime = 1.0f / 60.0f;

        angle += spin_speed;
        VgxmMat4 view  = vgxm_mat4_lookat(0.0f, 1.2f, 3.6f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f);
        VgxmMat4 proj  = vgxm_mat4_perspective(1.0f, 384.0f / 256.0f, 0.1f, 50.0f);
        VgxmMat4 model = vgxm_mat4_mul(vgxm_mat4_rotate_y(angle), vgxm_mat4_rotate_x(angle * 0.6f));
        VgxmMat4 mvp   = vgxm_mat4_mul(proj, vgxm_mat4_mul(view, model));

        vgxm_begin_frame();

        /* Pass 1: Render 3D cube into 384x256 offscreen FBO */
        VgxmClear fbo_clr = { true, 0.08f, 0.06f, 0.16f, 1.0f, true, 1.0f, false, 0 };
        vgxm_begin_pass(fbo, &fbo_clr);
        vgxm_bind_pipeline(cube_pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, tex);
        {
            void *vu = vgxm_reserve_vertex_uniforms();
            vgxm_uniform_write_fast(vu, u_mvp, mvp.m, 16u);
            vgxm_uniform_write_fast(vu, u_model, model.m, 16u);
            void *fu = vgxm_reserve_fragment_uniforms();
            vgxm_uniform_write_fast(fu, u_tint, tint, 4u);
        }
        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 36u);
        vgxm_end_pass();

        /* Pass 2: Dear ImGui UI on native 960x544 swapchain */
        ImGui_ImplVitaGXM_NewFrame();
        ImGui::NewFrame();

        VgxmStats st;
        vgxm_get_stats(&st);

        ImGui::SetNextWindowPos(ImVec2(18.0f, 18.0f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(416.0f, 496.0f), ImGuiCond_FirstUseEver);
        ImGui::Begin("VitaGXM + Dear ImGui (Pure MIT)");
        ImGui::Text("Zero vitaGL | Zero runtime Cg | 960x544");
        ImGui::Separator();
        ImGui::Text("Frame: %llu | Draws: %u | Skips: %u",
                    (unsigned long long)st.frame_index, st.draws, st.redundant_skips);
        ImGui::Text("CDRAM: %u KB | Err: %u", st.cdram_used_bytes / 1024u, st.display_errors);
        ImGui::SliderFloat("Cube Speed", &spin_speed, 0.0f, 0.10f);
        ImGui::ColorEdit3("Cube Tint", tint);
        ImGui::Checkbox("Show ImGui Demo Window", &show_demo);
        ImGui::Separator();
        ImGui::Text("Live Offscreen VgxmTarget FBO (ImGui::Image):");
        ImGui::Image(to_imgui_tex(vgxm_target_texture(fbo)), ImVec2(384.0f, 256.0f));
        ImGui::End();

        if (show_demo) {
            ImGui::ShowDemoWindow(&show_demo);
            ImGui::SetWindowPos("Dear ImGui Demo", ImVec2(454.0f, 18.0f), ImGuiCond_Once);
            ImGui::SetWindowSize("Dear ImGui Demo", ImVec2(488.0f, 496.0f), ImGuiCond_Once);
        }

        ImGui::Render();

        VgxmClear main_clr = { true, 0.05f, 0.08f, 0.14f, 1.0f, false, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &main_clr);
        ImGui_ImplVitaGXM_RenderDrawData(ImGui::GetDrawData());
        vgxm_end_pass();
        vgxm_end_frame();

#ifdef VGXM_AUTO_SCREENSHOT
        if (frame == 45u) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/05_dear_imgui.bmp");
            break;
        }
#endif
        if (ctrl.buttons & SCE_CTRL_SELECT) {
            sceIoMkdir("ux0:data/vitagxm_shots", 0777);
            vgxm_save_screenshot_bmp("ux0:data/vitagxm_shots/05_dear_imgui.bmp");
        }
    }

    vgxm_wait_idle();
    ImGui_ImplVitaGXM_Shutdown();
    ImGui::DestroyContext();
    vgxm_target_destroy(fbo);
    vgxm_texture_destroy(tex);
    vgxm_buffer_destroy(ibo);
    vgxm_buffer_destroy(vbo);
    vgxm_pipeline_destroy(cube_pipe);
    vgxm_shader_destroy(cube_fs);
    vgxm_shader_destroy(cube_vs);
    vgxm_shutdown();
    sceKernelExitProcess(0);
    return 0;
}
