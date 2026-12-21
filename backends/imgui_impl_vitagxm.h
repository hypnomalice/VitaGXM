/* SPDX-License-Identifier: MIT */
/*
 * Dear ImGui Renderer Backend for VitaGXM (Pure MIT, zero vitaGL dependency)
 *
 * Features:
 *   - Uses VitaGXM's built-in precompiled 2D shaders (zero runtime Cg compilation)
 *   - Streams ImDrawList vertices/indices through VitaGXM's triple-buffered LPDDR ring
 *   - Hardware per-command scissor clipping (vgxm_set_scissor)
 *   - Supports custom textures via ImTextureID = (ImTextureID)(const VgxmTexture *)
 *   - Supports both 16-bit and 32-bit ImDrawIdx and VtxOffset/IdxOffset
 *
 * Usage:
 *   1. Initialize VitaGXM (vgxm_init) and Dear ImGui (ImGui::CreateContext).
 *   2. Call ImGui_ImplVitaGXM_Init().
 *   3. Each frame:
 *        ImGui_ImplVitaGXM_NewFrame();
 *        ImGui::NewFrame();
 *        // ... build ImGui UI ...
 *        ImGui::Render();
 *        // Inside an active vgxm_begin_pass(...) / vgxm_end_pass():
 *        ImGui_ImplVitaGXM_RenderDrawData(ImGui::GetDrawData());
 *   4. On shutdown: ImGui_ImplVitaGXM_Shutdown() before vgxm_shutdown().
 */
#pragma once

#include "imgui.h"
#include <vitagxm/vitagxm.h>

#ifndef IMGUI_DISABLE

IMGUI_IMPL_API bool ImGui_ImplVitaGXM_Init(void);
IMGUI_IMPL_API void ImGui_ImplVitaGXM_Shutdown(void);
IMGUI_IMPL_API void ImGui_ImplVitaGXM_NewFrame(void);
IMGUI_IMPL_API void ImGui_ImplVitaGXM_RenderDrawData(ImDrawData *draw_data);

/* Called automatically by Init/Shutdown, exposed for font atlas rebuilds. */
IMGUI_IMPL_API bool ImGui_ImplVitaGXM_CreateFontsTexture(void);
IMGUI_IMPL_API void ImGui_ImplVitaGXM_DestroyFontsTexture(void);

#endif /* IMGUI_DISABLE */
