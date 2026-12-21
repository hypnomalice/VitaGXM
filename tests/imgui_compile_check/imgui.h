/* SPDX-License-Identifier: MIT */
/*
 * Minimal Dear ImGui API shim used ONLY by CI to compile-verify backends/imgui_impl_vitagxm.cpp
 * without vendoring Dear ImGui into the VitaGXM repository.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>

#ifndef IMGUI_IMPL_API
#define IMGUI_IMPL_API
#endif
#ifndef IM_ASSERT
#define IM_ASSERT(_EXPR) ((void)(_EXPR))
#endif
#ifndef IM_NEW
#define IM_NEW(_TYPE) new _TYPE
#endif
#ifndef IM_DELETE
#define IM_DELETE(_PTR) delete (_PTR)
#endif

typedef unsigned int ImU32;
typedef unsigned short ImDrawIdx;
#ifdef VGXM_TEST_IMGUI_U64_TEXID
typedef uint64_t ImTextureID;
#else
typedef void *ImTextureID;
#endif
typedef int ImGuiBackendFlags;

enum ImGuiBackendFlags_ {
    ImGuiBackendFlags_None = 0,
    ImGuiBackendFlags_RendererHasVtxOffset = 1 << 3
};

struct ImVec2 {
    float x, y;
    ImVec2() : x(0.0f), y(0.0f) {}
    ImVec2(float _x, float _y) : x(_x), y(_y) {}
};

struct ImVec4 {
    float x, y, z, w;
    ImVec4() : x(0.0f), y(0.0f), z(0.0f), w(0.0f) {}
    ImVec4(float _x, float _y, float _z, float _w) : x(_x), y(_y), z(_z), w(_w) {}
};

struct ImDrawVert {
    ImVec2 pos;
    ImVec2 uv;
    ImU32  col;
};

template <typename T>
struct ImVector {
    int Size;
    int Capacity;
    T  *Data;
    const T &operator[](int i) const { return Data[i]; }
};

struct ImDrawList;
struct ImDrawCmd;
typedef void (*ImDrawCallback)(const ImDrawList *parent_list, const ImDrawCmd *cmd);
#define ImDrawCallback_ResetRenderState (reinterpret_cast<ImDrawCallback>(-8))

struct ImDrawCmd {
    ImVec4         ClipRect;
    ImTextureID    TextureId;
    unsigned int   VtxOffset;
    unsigned int   IdxOffset;
    unsigned int   ElemCount;
    ImDrawCallback UserCallback;
    void          *UserCallbackData;
    ImTextureID    GetTexID() const { return TextureId; }
};

struct ImDrawList {
    ImVector<ImDrawCmd>  CmdBuffer;
    ImVector<ImDrawIdx>  IdxBuffer;
    ImVector<ImDrawVert> VtxBuffer;
};

struct ImDrawData {
    int          CmdListsCount;
    ImDrawList **CmdLists;
    ImVec2       DisplayPos;
    ImVec2       DisplaySize;
    ImVec2       FramebufferScale;
};

struct ImFontAtlas {
    void GetTexDataAsRGBA32(unsigned char **out_pixels, int *out_width, int *out_height, int *out_bpp = nullptr);
    void SetTexID(ImTextureID id);
};

struct ImGuiIO {
    ImFontAtlas      *Fonts;
    ImGuiBackendFlags BackendFlags;
    const char       *BackendRendererName;
    void             *BackendRendererUserData;
};

struct ImGuiContext;
namespace ImGui {
    ImGuiContext *GetCurrentContext();
    ImGuiIO      &GetIO();
}
