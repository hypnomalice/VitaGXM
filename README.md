# VitaGXM

[![VitaSDK CI](https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml/badge.svg)](https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml)

**A clean-room, MIT-licensed, native `SceGxm` 3D graphics library for the PlayStation Vita** — built directly on [VitaSDK](https://github.com/vitasdk)'s `psp2/gxm.h` with **zero OpenGL / `vitaGL` dependencies**, designed to drop seamlessly into C and C++ Vita ports (console decomps, static recomps, custom 3D engines, and native homebrew).

> [!IMPORTANT]
> **Credits & Clean-Room Ethics Statement**
>
> **Founder & Inspiration:** This project exists because of [Rinnegatamante](https://x.com/Rinnegatamante), whose pioneering PS Vita graphics work (`vitaGL`, `vitaShaRK`, and countless Vita homebrew libraries) founded and inspired modern PS Vita porting.
>
> **Built On:** [VitaSDK](https://github.com/vitasdk) (`vitasdk/vita-headers`, `vitasdk/vita-toolchain`) and its open-source PS Vita headers and stub libraries. See [THIRD_PARTY.md](THIRD_PARTY.md) for full attribution and license details.
>
> **100% Clean-Room & Anti-Slop Stance:** **VitaGXM contains ZERO code taken from `vitaGL` or `VitaRender`.** It is not an OpenGL wrapper or a license-laundered clone — it is an original, non-OpenGL native `SceGxm` C11 library written from scratch against VitaSDK's documented `SceGxm` headers. Stealing or laundering other developers' years of work through pure slop is an awful thing to do and hurts the entire homebrew community.

---

## Why VitaGXM?

PS Vita homebrew has long had `libvita2d` (2D sprites only) and raw `SceGxm` (verbose console-level setup), with no lightweight, modern, MIT-licensed **"Citro3D for Vita"** in between.

**VitaGXM** handles all of the error-prone `SceGxm` boilerplate while preserving direct console-hardware control:

- **100% pure MIT with zero external dependencies by default:** Links *only* stock VitaSDK stubs (`SceGxm_stub`, `SceDisplay_stub`, `SceKernelDmacMgr_stub`, `SceSysmodule_stub`, `SceLibKernel_stub`). Includes built-in precompiled pure-MIT clear and 2D shaders (source in [shaders/](shaders/)) so clears, HUDs, and examples work out of the box with stock VitaSDK alone.
- **Explicit CDRAM & LPDDR memory pools:** Free-list suballocators with alignment, block coalescing, automatic `CDRAM → LPDDR` spillover, and a frame-delayed deferred-destruction ring so GPU-in-flight resources never corrupt or crash.
- **Static VBO/IBO + triple-buffered transient ring:** Put static geometry in fast CDRAM (`vgxm_buffer_create`) and stream dynamic per-frame geometry via zero-`malloc` bump allocations (`vgxm_alloc_transient`).
- **Textures made fast:** Automatic CPU PowerVR SGX543 Morton swizzling on upload (`swizzled = true`), sub-rectangle dynamic uploads (`vgxm_texture_update_rect`) for font atlases & streaming video, DXT1/DXT5, paletted P8, and mipmaps.
- **Multi-resolution & depth-only offscreen FBOs (`VgxmTarget`):** Color+depth FBOs, depth-only sampleable shadow maps (`depth_only` + `depth_sampleable` using `DF32M`), multi-scene-per-frame EFB depth persistence (`preserve_depth` force-load/store), hardware zero-cost tile depth/stencil clear, and mid-pass scissored `vgxm_clear()`.
- **Upfront patched pipelines + cheap dynamic register state:** Blend presets + custom `SceGxmBlendInfo` + per-channel `VgxmColorMask`, full two-sided stencil buffer, depth bias / polygon offset, wireframe / point polygon modes, line width, instanced drawing (`vgxm_draw_instanced`), and vertex textures (`vgxm_bind_vertex_texture`).
- **Built-in 2D sprite & debug font batcher (`vitagxm_2d.h`):** Zero-dependency immediate-mode 2D quads, sprites, and a crisp 5×7 ASCII bitmap debug font (`vgxm_2d_printf`) for instant HUDs and profiling overlays.
- **Precompiled `.gxb` shader banks + optional runtime Cg:** Pack offline `.gxp` shaders with [tools/vgxm_pack_bank.py](tools/vgxm_pack_bank.py) via one CMake call (`vitagxm_pack_shaders()`), or opt into runtime Cg compilation (`VITAGXM_ENABLE_RUNTIME_CG=ON`) with automatic `.gxp` disk caching.
- **Raw `SceGxm` escape hatch:** `vgxm_raw_context()` and `vgxm_raw_patcher()` remain available whenever a port needs custom low-level `sceGxm*` calls.

---

## Seamless Integration (CMake)

### Option 1: `FetchContent` (Recommended)
```cmake
include(FetchContent)
FetchContent_Declare(
    VitaGXM
    GIT_REPOSITORY https://github.com/hypnomalice/VitaGXM.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(VitaGXM)

target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

### Option 2: `add_subdirectory()` (Git submodule)
```cmake
add_subdirectory(third_party/VitaGXM)
target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

### Option 3: Install into `$VITASDK` (`find_package`)
```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$VITASDK/arm-vita-eabi"
cmake --build build -j
cmake --install build
```
Then in any Vita project:
```cmake
find_package(VitaGXM REQUIRED)
target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

### Packing Precompiled `.gxp` Shaders
```cmake
vitagxm_pack_shaders(
    OUTPUT  "${CMAKE_BINARY_DIR}/shaders.gxb"
    SHADERS shader_v.gxp shader_f.gxp
)
```
Load at runtime with zero `libshacccg.suprx` requirement:
```c
VgxmBank   *bank = vgxm_bank_load_file("app0:shaders.gxb");
VgxmShader *vs   = vgxm_bank_get_shader(bank, "shader_v", VGXM_STAGE_VERTEX);
VgxmShader *fs   = vgxm_bank_get_shader(bank, "shader_f", VGXM_STAGE_FRAGMENT);
```

---

## Minimal 3D + 2D HUD Frame Quickstart

```c
#include <vitagxm/vitagxm.h>
#include <vitagxm/vitagxm_2d.h>
#include <vitagxm/vitagxm_math.h>

VgxmDesc desc;
vgxm_desc_defaults(&desc);
vgxm_init(&desc);
vgxm_2d_init();

while (running) {
    vgxm_begin_frame();

    VgxmClear clear = { .clear_color = true, .r = 0.08f, .g = 0.12f, .b = 0.22f, .a = 1.0f,
                        .clear_depth = true, .depth = 1.0f };
    vgxm_begin_pass(NULL, &clear); // NULL = native 960x544 swapchain (or pass a VgxmTarget*)

    vgxm_bind_pipeline(my_pipe);
    vgxm_bind_vertex_stream(0, vgxm_buffer_ptr(my_vbo));
    vgxm_bind_texture(0, my_tex);

    void *vu = vgxm_reserve_vertex_uniforms();
    vgxm_uniform_set_floats(vu, u_mvp, mvp.m, 16);

    vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, vgxm_buffer_ptr(my_ibo), index_count);

    // Optional built-in 2D HUD / debug overlay
    vgxm_2d_begin();
    vgxm_2d_rect(16, 16, 260, 36, vgxm_rgba8(0, 0, 0, 180));
    vgxm_2d_printf(24, 24, 2.0f, vgxm_rgba8(120, 230, 255, 255), "HELLO VITAGXM");
    vgxm_2d_end();

    vgxm_end_pass();
    vgxm_end_frame();
}

vgxm_2d_shutdown();
vgxm_shutdown();
```

---

## Pure-MIT Examples

Both examples build cleanly with stock VitaSDK alone (`VITAGXM_ENABLE_RUNTIME_CG=OFF`):
- [examples/01_textured_cube](examples/01_textured_cube) (`VGXM00001`): Swizzled textured 3D cube rendered into an offscreen `320×184` FBO and the native `960×544` swapchain with a live PiP FBO quad and 2D HUD.
- [examples/02_feature_stress](examples/02_feature_stress) (`VGXM00002`): Hardware self-test & stress benchmark verifying SGX543 Morton texture swizzling via GPU readback, `vgxm_texture_update_rect()` streaming, depth-only shadow-map FBOs, stencil masking, wireframe + depth bias, per-channel color masks, mid-pass scissored clears, and 300+ draws/frame at 60 FPS.

```sh
cmake -S . -B build-examples -DCMAKE_BUILD_TYPE=Release -DVITAGXM_BUILD_EXAMPLES=ON
cmake --build build-examples -j
```

---

## Optional Runtime Cg Compilation

If your port dynamically generates Cg shaders at runtime (e.g., GameCube TEV or PS2 GS), opt in via:
```sh
-DVITAGXM_ENABLE_RUNTIME_CG=ON -DVITAGXM_VITASHARK_PREFIX=/path/to/vitashark
```
This optionally links [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) (`LGPL-3.0`) and [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt) (`GPL-3.0`) so `vgxm_shader_from_cg()` can compile Cg source on-device and cache `.gxp` binaries to disk. See [THIRD_PARTY.md](THIRD_PARTY.md) for the GPL-3.0 binary distribution notice when enabling this optional mode; keeping `VITAGXM_ENABLE_RUNTIME_CG=OFF` keeps **VitaGXM** 100% MIT.

---

## License

**VitaGXM** is licensed under the [MIT License](LICENSE). See [THIRD_PARTY.md](THIRD_PARTY.md) for platform and optional dependency credits.
