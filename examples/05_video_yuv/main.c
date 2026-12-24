/* SPDX-License-Identifier: MIT */
/*
 * VitaGXM Example 05: Hardware YUV420 (NV12) Video Playback & Zero-Copy External Frame Swap
 *
 * Demonstrates zero-copy SGX543 hardware YUV->RGB color space conversion (BT.601 / BT.709)
 * using VitaGXM's built-in pure-MIT starter shader bank (`post_fx_v` + `yuv_video_f`),
 * mirroring the exact integration pattern used with SceAvPlayer and ffmpeg decoders.
 */
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <vitagxm/vitagxm_debug.h>
#include <vitagxm/vitagxm_starter.h>

#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>

#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct { float x, y, u, v; } QuadVert;

static void fill_nv12_test_pattern(uint8_t *nv12, uint32_t w, uint32_t h, float phase) {
    uint8_t *y_plane  = nv12;
    uint8_t *uv_plane = nv12 + (size_t)w * h;

    /* SMPTE-style animated color bars in YUV BT.601 */
    static const uint8_t bars[6][3] = {
        { 235, 128, 128 }, /* White  */
        { 210,  16, 146 }, /* Yellow */
        { 170, 166,  16 }, /* Cyan   */
        { 145,  54,  34 }, /* Green  */
        { 106, 202, 222 }, /* Magenta*/
        {  81,  90, 240 }, /* Red    */
    };

    uint32_t shift = (uint32_t)(fmodf(phase * 60.0f, (float)w));
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            uint32_t sx = (x + shift) % w;
            uint32_t bar = (sx * 6u) / w;
            uint8_t luma = bars[bar][0];
            if (y > (h * 3u) / 4u) luma = (uint8_t)(16u + (x * 219u) / w);
            y_plane[y * w + x] = luma;
        }
    }
    for (uint32_t y = 0; y < h / 2u; ++y) {
        for (uint32_t x = 0; x < w / 2u; ++x) {
            uint32_t sx = (x * 2u + shift) % w;
            uint32_t bar = (sx * 6u) / w;
            uv_plane[y * w + x * 2u + 0u] = (y > (h * 3u) / 8u) ? 128u : bars[bar][1];
            uv_plane[y * w + x * 2u + 1u] = (y > (h * 3u) / 8u) ? 128u : bars[bar][2];
        }
    }
}

int main(void) {
    VgxmDesc desc;
    vgxm_desc_defaults(&desc);
    if (vgxm_init(&desc) != VGXM_OK) sceKernelExitProcess(1);
    vgxm_2d_init();

    VgxmBank *bank = vgxm_starter_bank_open();
    VgxmShader *vs = vgxm_bank_get_shader(bank, "post_fx_v", VGXM_STAGE_VERTEX);
    VgxmShader *fs = vgxm_bank_get_shader(bank, "yuv_video_f", VGXM_STAGE_FRAGMENT);
    vgxm_bank_destroy(bank);

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader   = vs;
    pd.fragment_shader = fs;
    pd.attrib_count    = 2u;
    pd.attribs[0] = (VgxmVertexAttrib){ "a_pos", 0, 0,                  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[1] = (VgxmVertexAttrib){ "a_uv",  0, 2u * sizeof(float), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.stream_count = 1u;
    pd.streams[0] = (VgxmVertexStream){ sizeof(QuadVert), SCE_GXM_INDEX_SOURCE_INDEX_16BIT };
    pd.depth_test  = false;
    pd.depth_write = false;
    VgxmPipeline *pipe = vgxm_pipeline_create(&pd);

    VgxmUniform u_tint   = vgxm_shader_uniform(fs, "u_tint");
    VgxmUniform u_params = vgxm_shader_uniform(fs, "u_video_params");

    /* Allocate two GPU-mapped LPDDR frame buffers simulating double-buffered SceAvPlayer output */
    const uint32_t vw = 480u, vh = 272u;
    const size_t nv12_bytes = (size_t)vw * vh * 3u / 2u;
    VgxmBufferDesc bd = { nv12_bytes, 64u, VGXM_MEM_LPDDR, NULL };
    VgxmBuffer *frame_bufs[2] = { vgxm_buffer_create(&bd), vgxm_buffer_create(&bd) };

    VgxmTextureDesc td;
    memset(&td, 0, sizeof(td));
    td.width = vw; td.height = vh;
    td.format = VGXM_TEX_YUV420P2_BT601;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    VgxmTexture *yuv_tex = vgxm_texture_wrap_external(&td, vgxm_buffer_ptr(frame_bufs[0]));

    static const QuadVert quad[4] = {
        { -0.85f,  0.80f, 0.0f, 0.0f },
        {  0.85f,  0.80f, 1.0f, 0.0f },
        {  0.85f, -0.80f, 1.0f, 1.0f },
        { -0.85f, -0.80f, 0.0f, 1.0f }
    };
    static const uint16_t idx[6] = { 0, 1, 2, 0, 2, 3 };
    VgxmBufferDesc vbd = { sizeof(quad), 16u, VGXM_MEM_CDRAM, quad };
    VgxmBufferDesc ibd = { sizeof(idx),  16u, VGXM_MEM_CDRAM, idx  };
    VgxmBuffer *vbo = vgxm_buffer_create(&vbd);
    VgxmBuffer *ibo = vgxm_buffer_create(&ibd);

    float phase = 0.0f;
    uint32_t slot = 0u;
    for (;;) {
        SceCtrlData ctrl;
        if (sceCtrlPeekBufferPositive(0, &ctrl, 1) > 0 && (ctrl.buttons & SCE_CTRL_START)) break;

        slot ^= 1u;
        uint8_t *dst = (uint8_t *)vgxm_buffer_ptr(frame_bufs[slot]);
        fill_nv12_test_pattern(dst, vw, vh, phase);
        vgxm_texture_set_external_data(yuv_tex, dst);
        phase += 1.0f / 60.0f;

        vgxm_begin_frame();
        VgxmClear clr = { true, 0.04f, 0.05f, 0.08f, 1.0f, false, 1.0f, false, 0 };
        vgxm_begin_pass(NULL, &clr);

        vgxm_bind_pipeline(pipe);
        vgxm_bind_vertex_stream(0u, vgxm_buffer_ptr(vbo));
        vgxm_bind_texture(0u, yuv_tex);
        void *fu = vgxm_reserve_fragment_uniforms();
        float tint[4]   = { 1.0f, 1.0f, 1.0f, 1.0f };
        float params[4] = { 1.0f, 0.0f, 0.0f, 0.0f };
        vgxm_uniform_write_fast(fu, u_tint, tint, 4u);
        vgxm_uniform_write_fast(fu, u_params, params, 4u);
        vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(ibo), 6u);

        vgxm_2d_begin();
        vgxm_2d_text(24.0f, 16.0f, 1.5f, vgxm_rgba8(140, 235, 255, 255),
                     "VITAGXM 05: ZERO-COPY HARDWARE YUV420 (NV12 BT.601)  [START = EXIT]");
        vgxm_2d_end();
        vgxm_debug_draw_hud(VGXM_DEBUG_BOTTOM_LEFT);

        vgxm_end_pass();
        vgxm_end_frame();
    }

    vgxm_wait_idle();
    vgxm_buffer_destroy(ibo);
    vgxm_buffer_destroy(vbo);
    vgxm_texture_destroy(yuv_tex);
    vgxm_buffer_destroy(frame_bufs[0]);
    vgxm_buffer_destroy(frame_bufs[1]);
    vgxm_pipeline_destroy(pipe);
    vgxm_shader_destroy(fs);
    vgxm_shader_destroy(vs);
    vgxm_2d_shutdown();
    vgxm_shutdown();
    sceKernelExitProcess(0);
    return 0;
}
