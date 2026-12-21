# Official Pure-MIT Dear ImGui Backend for VitaGXM

`imgui_impl_vitagxm.h` / `imgui_impl_vitagxm.cpp` let you render [Dear ImGui](https://github.com/ocornut/imgui) directly on top of **VitaGXM** with **zero `vitaGL` dependency** and **zero runtime shader compilation**.

## Quick Integration

1. Add `backends/imgui_impl_vitagxm.cpp` to your CMake target alongside your Dear ImGui sources (`imgui.cpp`, `imgui_draw.cpp`, `imgui_tables.cpp`, `imgui_widgets.cpp`).
2. Link `VitaGXM::VitaGXM`.
3. Call the backend hooks around your frame:

```cpp
#include "imgui.h"
#include "imgui_impl_vitagxm.h"

// Startup (after vgxm_init):
IMGUI_CHECKVERSION();
ImGui::CreateContext();
ImGuiIO& io = ImGui::GetIO();
io.DisplaySize = ImVec2(960.0f, 544.0f);
ImGui_ImplVitaGXM_Init();

// Inside your render loop (inside an active vgxm_begin_pass / vgxm_end_pass):
ImGui_ImplVitaGXM_NewFrame();
ImGui::NewFrame();
ImGui::ShowDemoWindow();
ImGui::Render();
ImGui_ImplVitaGXM_RenderDrawData(ImGui::GetDrawData());

// Shutdown (before vgxm_shutdown):
ImGui_ImplVitaGXM_Shutdown();
ImGui::DestroyContext();
```

## Notes
- `ImTextureID` is a `const VgxmTexture *` pointer (pass `reinterpret_cast<ImTextureID>(my_vgxm_tex)` to `ImGui::Image()`).
- Uses VitaGXM's embedded pure-MIT `batch2d` `.gxp` bytecode via `vgxm_builtin_2d_shaders()`, so it works out of the box with `VITAGXM_ENABLE_RUNTIME_CG=OFF`.
- Per-command clipping uses hardware `vgxm_set_scissor()`, and geometry streams directly through `vgxm_alloc_transient()`.
