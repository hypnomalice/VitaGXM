# VitaGXM Opt-In UI & 2D Renderer Backends

All backends in this directory are **100% opt-in, pure-MIT** companions that reuse VitaGXM's embedded pure-MIT 2D shaders (`vgxm_builtin_2d_shaders()`). None of them require external shader files, `vitaGL`, or `libshacccg.suprx`.

---

## 1. Dear ImGui (`imgui_impl_vitagxm.h` / `imgui_impl_vitagxm.cpp`)
Verified against Dear ImGui **v1.91.6** with zero `vitaGL` dependency. See [`example_imgui/`](example_imgui/) for a complete CMake project.

```cpp
ImGui_ImplVitaGXM_Init();
// Inside vgxm_begin_pass():
ImGui_ImplVitaGXM_NewFrame(dt, 960, 544);
ImGui::NewFrame();
// ... widgets ...
ImGui::Render();
ImGui_ImplVitaGXM_RenderDrawData(ImGui::GetDrawData());
```

## 2. Pure-C Nuklear GUI (`nuklear_vitagxm.h`)
Single-header immediate-mode GUI backend for **pure-C** tools, debug menus, and emulators (zero C++ required):

```c
#define NK_IMPLEMENTATION
#include "nuklear.h"
#define NK_VITAGXM_IMPLEMENTATION
#include "nuklear_vitagxm.h"

struct nk_context ctx;
nk_init_default(&ctx, NULL);
nk_vitagxm_init(&ctx);

struct nk_font_atlas *atlas;
nk_vitagxm_font_stash_begin(&atlas);
nk_font_atlas_add_default(atlas, 16.0f, NULL);
nk_vitagxm_font_stash_end();

// Inside vgxm_begin_pass():
nk_vitagxm_render(NK_ANTI_ALIASING_ON);
```

## 3. Pure-MIT SDL2-Style Batched 2D Renderer (`sdl_render_vitagxm.h` / `sdl_render_vitagxm.c`)
Hardware-batched 2D sprite, shape, blend-mode, clip-rect, and render-to-texture backend directly on `SceGxm`. Define `VGXM_WITH_SDL2` before including `sdl_render_vitagxm.h` to also enable `vgxm_r2d_create_texture_from_sdl_surface()` for `SDL_Surface` interop:

```c
VgxmR2D *r = vgxm_r2d_create();
VgxmR2DTexture *sprite = vgxm_r2d_create_texture(r, 64, 64, VGXM_TEX_RGBA8, false);
vgxm_r2d_update_texture(sprite, pixels, 64 * 4);

vgxm_r2d_set_draw_color(r, 12, 18, 28, 255);
vgxm_r2d_clear(r);
VgxmR2DRect dst = { 120.0f, 100.0f, 128.0f, 128.0f };
vgxm_r2d_copy_ex(r, sprite, NULL, &dst, 30.0f, NULL, VGXM_R2D_FLIP_NONE);
vgxm_r2d_present(r);
```
