/* SPDX-License-Identifier: MIT */
/*
 * Dear ImGui Renderer Backend for VitaGXM (Pure MIT, zero vitaGL dependency)
 */
#include "imgui_impl_vitagxm.h"

#ifndef IMGUI_DISABLE

#include <vitagxm/vitagxm_2d.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

/* Works seamlessly whether ImTextureID is void* (ImGui <=1.90) or ImU64 (ImGui >=1.91). */
template <typename TexId = ImTextureID>
static inline TexId vgxm_to_imgui_texid(const VgxmTexture *tex) {
    if constexpr (std::is_pointer<TexId>::value) {
        return reinterpret_cast<TexId>(const_cast<VgxmTexture *>(tex));
    } else {
        return static_cast<TexId>(reinterpret_cast<std::uintptr_t>(tex));
    }
}

template <typename TexId = ImTextureID>
static inline const VgxmTexture *vgxm_from_imgui_texid(TexId id) {
    if constexpr (std::is_pointer<TexId>::value) {
        return reinterpret_cast<const VgxmTexture *>(id);
    } else {
        return reinterpret_cast<const VgxmTexture *>(static_cast<std::uintptr_t>(id));
    }
}

struct ImGui_ImplVitaGXM_Data {
    VgxmShader   *vs;
    VgxmShader   *fs;
    VgxmPipeline *pipe;
    VgxmUniform   u_inv_size;
    VgxmTexture  *font_tex;
    VgxmTexture  *white_tex;

    ImGui_ImplVitaGXM_Data() { std::memset(this, 0, sizeof(*this)); }
};

static ImGui_ImplVitaGXM_Data *ImGui_ImplVitaGXM_GetBackendData() {
    return ImGui::GetCurrentContext()
               ? static_cast<ImGui_ImplVitaGXM_Data *>(ImGui::GetIO().BackendRendererUserData)
               : nullptr;
}

static void ImGui_ImplVitaGXM_SetupRenderState(ImDrawData *draw_data,
                                               ImGui_ImplVitaGXM_Data *bd,
                                               int fb_width, int fb_height) {
    vgxm_bind_pipeline(bd->pipe);
    vgxm_set_viewport(0.0f, 0.0f, (float)fb_width, (float)fb_height, 0.0f, 1.0f);

    float inv_sz[2] = {
        (draw_data->DisplaySize.x > 0.0f) ? (1.0f / draw_data->DisplaySize.x) : (1.0f / 960.0f),
        (draw_data->DisplaySize.y > 0.0f) ? (1.0f / draw_data->DisplaySize.y) : (1.0f / 544.0f)
    };
    void *vu = vgxm_reserve_vertex_uniforms();
    vgxm_uniform_write_fast(vu, bd->u_inv_size, inv_sz, 2u);
}

bool ImGui_ImplVitaGXM_CreateFontsTexture(void) {
    ImGuiIO &io = ImGui::GetIO();
    ImGui_ImplVitaGXM_Data *bd = ImGui_ImplVitaGXM_GetBackendData();
    if (!bd) return false;

    ImGui_ImplVitaGXM_DestroyFontsTexture();

    unsigned char *pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    if (!pixels || width <= 0 || height <= 0) return false;

    VgxmTextureDesc td;
    std::memset(&td, 0, sizeof(td));
    td.width = static_cast<uint32_t>(width);
    td.height = static_cast<uint32_t>(height);
    td.format = VGXM_TEX_RGBA8;
    td.domain = VGXM_MEM_CDRAM;
    td.swizzled = true;
    td.min_filter = VGXM_FILTER_LINEAR;
    td.mag_filter = VGXM_FILTER_LINEAR;
    td.wrap_u = VGXM_WRAP_CLAMP;
    td.wrap_v = VGXM_WRAP_CLAMP;
    td.initial_data = pixels;

    bd->font_tex = vgxm_texture_create(&td);
    if (!bd->font_tex) return false;

    io.Fonts->SetTexID(vgxm_to_imgui_texid(bd->font_tex));
    return true;
}

void ImGui_ImplVitaGXM_DestroyFontsTexture(void) {
    ImGuiIO &io = ImGui::GetIO();
    ImGui_ImplVitaGXM_Data *bd = ImGui_ImplVitaGXM_GetBackendData();
    if (bd && bd->font_tex) {
        vgxm_texture_destroy(bd->font_tex);
        bd->font_tex = nullptr;
        io.Fonts->SetTexID(vgxm_to_imgui_texid(nullptr));
    }
}

bool ImGui_ImplVitaGXM_Init(void) {
    ImGuiIO &io = ImGui::GetIO();
    IM_ASSERT(io.BackendRendererUserData == nullptr && "Already initialized a renderer backend!");

    ImGui_ImplVitaGXM_Data *bd = IM_NEW(ImGui_ImplVitaGXM_Data)();
    io.BackendRendererUserData = static_cast<void *>(bd);
    io.BackendRendererName = "imgui_impl_vitagxm";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;

    const void *vs_gxp = nullptr;
    const void *fs_gxp = nullptr;
    size_t vs_sz = 0, fs_sz = 0;
    vgxm_builtin_2d_shaders(&vs_gxp, &vs_sz, &fs_gxp, &fs_sz);

    bd->vs = vgxm_shader_from_gxp(vs_gxp, vs_sz, VGXM_STAGE_VERTEX);
    bd->fs = vgxm_shader_from_gxp(fs_gxp, fs_sz, VGXM_STAGE_FRAGMENT);
    if (!bd->vs || !bd->fs) {
        ImGui_ImplVitaGXM_Shutdown();
        return false;
    }

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = bd->vs;
    pd.fragment_shader = bd->fs;
    pd.attrib_count = 3u;
    pd.attribs[0] = { "a_pos", 0, static_cast<uint16_t>(offsetof(ImDrawVert, pos)), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[1] = { "a_uv",  0, static_cast<uint16_t>(offsetof(ImDrawVert, uv)),  SCE_GXM_ATTRIBUTE_FORMAT_F32, 2 };
    pd.attribs[2] = { "a_col", 0, static_cast<uint16_t>(offsetof(ImDrawVert, col)), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4 };
    pd.stream_count = 1u;
    pd.streams[0] = {
        static_cast<uint16_t>(sizeof(ImDrawVert)),
        (sizeof(ImDrawIdx) == 4) ? SCE_GXM_INDEX_SOURCE_INDEX_32BIT : SCE_GXM_INDEX_SOURCE_INDEX_16BIT
    };
    pd.blend = VGXM_BLEND_ALPHA;
    pd.depth_test = false;
    pd.depth_write = false;
    pd.cull = VGXM_CULL_NONE;

    bd->pipe = vgxm_pipeline_create(&pd);
    bd->u_inv_size = vgxm_shader_uniform(bd->vs, "u_inv_size");

    /* Fallback 4x4 white texture in case a command binds ImTextureID == 0 */
    uint32_t white[16];
    for (int i = 0; i < 16; ++i) white[i] = 0xFFFFFFFFu;
    VgxmTextureDesc wd;
    std::memset(&wd, 0, sizeof(wd));
    wd.width = 4u;
    wd.height = 4u;
    wd.format = VGXM_TEX_RGBA8;
    wd.domain = VGXM_MEM_CDRAM;
    wd.min_filter = VGXM_FILTER_NEAREST;
    wd.mag_filter = VGXM_FILTER_NEAREST;
    wd.initial_data = white;
    bd->white_tex = vgxm_texture_create(&wd);

    if (!bd->pipe || !bd->white_tex) {
        ImGui_ImplVitaGXM_Shutdown();
        return false;
    }

    return true;
}

void ImGui_ImplVitaGXM_Shutdown(void) {
    ImGui_ImplVitaGXM_Data *bd = ImGui_ImplVitaGXM_GetBackendData();
    IM_ASSERT(bd != nullptr && "No renderer backend to shutdown, or already shutdown?");
    ImGuiIO &io = ImGui::GetIO();

    ImGui_ImplVitaGXM_DestroyFontsTexture();
    if (bd->white_tex) vgxm_texture_destroy(bd->white_tex);
    if (bd->pipe)      vgxm_pipeline_destroy(bd->pipe);
    if (bd->fs)        vgxm_shader_destroy(bd->fs);
    if (bd->vs)        vgxm_shader_destroy(bd->vs);

    io.BackendRendererName = nullptr;
    io.BackendRendererUserData = nullptr;
    io.BackendFlags &= ~ImGuiBackendFlags_RendererHasVtxOffset;
    IM_DELETE(bd);
}

void ImGui_ImplVitaGXM_NewFrame(void) {
    ImGui_ImplVitaGXM_Data *bd = ImGui_ImplVitaGXM_GetBackendData();
    IM_ASSERT(bd != nullptr && "Did you call ImGui_ImplVitaGXM_Init()?");
    if (!bd->font_tex) {
        ImGui_ImplVitaGXM_CreateFontsTexture();
    }
}

void ImGui_ImplVitaGXM_RenderDrawData(ImDrawData *draw_data) {
    if (!draw_data || draw_data->CmdListsCount == 0) return;

    int fb_width  = static_cast<int>(draw_data->DisplaySize.x * draw_data->FramebufferScale.x);
    int fb_height = static_cast<int>(draw_data->DisplaySize.y * draw_data->FramebufferScale.y);
    if (fb_width <= 0 || fb_height <= 0) return;

    ImGui_ImplVitaGXM_Data *bd = ImGui_ImplVitaGXM_GetBackendData();
    if (!bd || !bd->pipe) return;

    ImGui_ImplVitaGXM_SetupRenderState(draw_data, bd, fb_width, fb_height);

    const ImVec2 clip_off   = draw_data->DisplayPos;
    const ImVec2 clip_scale = draw_data->FramebufferScale;
    const bool   has_offset = (clip_off.x != 0.0f || clip_off.y != 0.0f);
    const VgxmIndexType idx_type = (sizeof(ImDrawIdx) == 4) ? VGXM_INDEX_U32 : VGXM_INDEX_U16;

    for (int n = 0; n < draw_data->CmdListsCount; ++n) {
        const ImDrawList *cmd_list = draw_data->CmdLists[n];
        const size_t vb_bytes = static_cast<size_t>(cmd_list->VtxBuffer.Size) * sizeof(ImDrawVert);
        const size_t ib_bytes = static_cast<size_t>(cmd_list->IdxBuffer.Size) * sizeof(ImDrawIdx);
        if (vb_bytes == 0 || ib_bytes == 0) continue;

        ImDrawVert *vb = static_cast<ImDrawVert *>(vgxm_alloc_transient(vb_bytes, 16u));
        ImDrawIdx  *ib = static_cast<ImDrawIdx  *>(vgxm_alloc_transient(ib_bytes, 16u));
        if (!vb || !ib) break; /* Transient ring exhausted for this frame */

        if (has_offset) {
            const ImDrawVert *src = cmd_list->VtxBuffer.Data;
            for (int i = 0; i < cmd_list->VtxBuffer.Size; ++i) {
                vb[i] = src[i];
                vb[i].pos.x -= clip_off.x;
                vb[i].pos.y -= clip_off.y;
            }
        } else {
            std::memcpy(vb, cmd_list->VtxBuffer.Data, vb_bytes);
        }
        std::memcpy(ib, cmd_list->IdxBuffer.Data, ib_bytes);

        for (int cmd_i = 0; cmd_i < cmd_list->CmdBuffer.Size; ++cmd_i) {
            const ImDrawCmd *pcmd = &cmd_list->CmdBuffer[cmd_i];
            if (pcmd->UserCallback != nullptr) {
                if (pcmd->UserCallback == ImDrawCallback_ResetRenderState) {
                    ImGui_ImplVitaGXM_SetupRenderState(draw_data, bd, fb_width, fb_height);
                } else {
                    pcmd->UserCallback(cmd_list, pcmd);
                }
                continue;
            }

            ImVec2 clip_min((pcmd->ClipRect.x - clip_off.x) * clip_scale.x,
                            (pcmd->ClipRect.y - clip_off.y) * clip_scale.y);
            ImVec2 clip_max((pcmd->ClipRect.z - clip_off.x) * clip_scale.x,
                            (pcmd->ClipRect.w - clip_off.y) * clip_scale.y);
            if (clip_min.x < 0.0f) clip_min.x = 0.0f;
            if (clip_min.y < 0.0f) clip_min.y = 0.0f;
            if (clip_max.x > static_cast<float>(fb_width))  clip_max.x = static_cast<float>(fb_width);
            if (clip_max.y > static_cast<float>(fb_height)) clip_max.y = static_cast<float>(fb_height);
            if (clip_max.x <= clip_min.x || clip_max.y <= clip_min.y) continue;

            vgxm_set_scissor(
                static_cast<uint32_t>(clip_min.x),
                static_cast<uint32_t>(clip_min.y),
                static_cast<uint32_t>(clip_max.x - clip_min.x),
                static_cast<uint32_t>(clip_max.y - clip_min.y));

            const VgxmTexture *tex = vgxm_from_imgui_texid(pcmd->GetTexID());
            vgxm_bind_texture(0u, tex ? tex : bd->white_tex);
            vgxm_bind_vertex_stream(0u, vb + pcmd->VtxOffset);
            vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, idx_type,
                              ib + pcmd->IdxOffset, pcmd->ElemCount);
        }
    }

    /* Restore full framebuffer scissor after ImGui pass */
    vgxm_set_scissor(0u, 0u, static_cast<uint32_t>(fb_width), static_cast<uint32_t>(fb_height));
}

#endif /* IMGUI_DISABLE */
