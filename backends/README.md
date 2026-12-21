# Official Pure-MIT Dear ImGui Backend for VitaGXM

`imgui_impl_vitagxm.h` / `imgui_impl_vitagxm.cpp` let you render [Dear ImGui](https://github.com/ocornut/imgui) directly on top of **VitaGXM** with **zero `vitaGL` dependency** and **zero runtime shader compilation**.

## Quick Integration

1. Add `backends/imgui_impl_vitagxm.cpp` to your CMake target alongside your Dear ImGui sources (`imgui.cpp`, `imgui_draw.cpp`, `imgui_tables.cpp`, `imgui_widgets.cpp`).
2. Add `-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS` (Dear ImGui `v1.91+` calls POSIX `fork/execvp/waitpid` otherwise, which VitaSDK does not provide).
3. Link `VitaGXM::VitaGXM`.
4. Call the backend hooks around your frame:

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

## Live Hardware Demo (`backends/example_imgui/`)

A complete pure-MIT PS Vita demo rendering an offscreen 3D `VgxmTarget` FBO inside `ImGui::Image()` alongside `ImGui::ShowDemoWindow()` is included in [example_imgui/](example_imgui/):

```sh
cmake -S backends/example_imgui -B build-imgui \
  -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake \
  -DIMGUI_DIR=/path/to/imgui
cmake --build build-imgui -j
```

## Notes
- Works out of the box with both older Dear ImGui (`ImTextureID = void*`) and Dear ImGui `v1.91+` (`ImTextureID = ImU64`, verified on retail PS Vita hardware with `v1.91.6`).
- Uses VitaGXM's embedded pure-MIT `batch2d` `.gxp` bytecode via `vgxm_builtin_2d_shaders()`, so it works out of the box with `VITAGXM_ENABLE_RUNTIME_CG=OFF`.
- Per-command clipping uses hardware `vgxm_set_scissor()`, and geometry streams directly through `vgxm_alloc_transient()`.
