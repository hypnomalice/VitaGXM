<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/logo_dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/logo_light.png">
    <img alt="VitaGXM — Native SceGxm" src="docs/logo_dark.png" width="460">
  </picture>
</p>

<p align="center">
  <a href="https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml"><img src="https://github.com/hypnomalice/VitaGXM/actions/workflows/build.yml/badge.svg" alt="VitaSDK CI"></a>
</p>

**A clean-room, MIT-licensed, native `SceGxm` 3D graphics library for the PlayStation Vita** — built directly on [VitaSDK](https://github.com/vitasdk)'s `psp2/gxm.h` with **zero OpenGL / `vitaGL` dependencies**, designed to drop seamlessly into C and C++ Vita ports (console decomps, static recomps, custom 3D engines, and native homebrew).

> [!IMPORTANT]
> **Credits & Clean-Room Ethics Statement**
>
> **Founder & Inspiration:** This project exists because of [Rinnegatamante](https://x.com/Rinnegatamante), whose pioneering PS Vita graphics work (`vitaGL`, `vitaShaRK`, and countless Vita homebrew libraries) founded and inspired modern PS Vita porting.
>
> **Built On:** [VitaSDK](https://github.com/vitasdk) (`vitasdk/vita-headers`, `vitasdk/vita-toolchain`) and its open-source PS Vita headers and stub libraries. See [THIRD_PARTY.md](THIRD_PARTY.md) for full attribution and license details.
>
> **100% Clean-Room Stance:** **VitaGXM contains ZERO code taken from `vitaGL` or `VitaRender`.** It is not an OpenGL wrapper or a license-laundered clone — it is an original, non-OpenGL native `SceGxm` C11 library written from scratch against VitaSDK's documented `SceGxm` headers. Stealing or laundering other developers' years of work through pure slop is an awful thing to do and hurts the entire homebrew community.

---

## Scope, Caveats & When to Use VitaGXM

- **Not an OpenGL / `vitaGL` replacement:** VitaGXM is **not** meant to replace OpenGL or `vitaGL`, and existing OpenGL/GLES ports will not compile against it unchanged. It is an explicit, native `SceGxm` library (similar to `Citro3D` on the 3DS) intended specifically for **new ports, console decomps/recomps, emulators, custom engines, and native homebrew where targeting `SceGxm` directly is a better fit than emulating OpenGL**.
- **Offline vs. starter vs. on-device shader baking:** No open-source desktop `.cg -> .gxp` compiler exists for PowerVR SGX543 USSE bytecode yet. In **Pure-MIT mode** (`VITAGXM_ENABLE_RUNTIME_CG=OFF`, default), you can start building 3D apps **immediately on PC** using the embedded pre-baked starter shader bank (`<vitagxm/vitagxm_starter.h>` — unlit, vertex-color, Blinn-Phong lit, 32-bone skinned, cubemap skybox, and HDR post-FX), or write your own Vita `.cg` shaders, bake them **once** on your dev Vita with [tools/vgxm_shader_baker/](tools/vgxm_shader_baker/) into `.gxp` binaries, and pack them into a `.gxb` bank via `vitagxm_pack_shaders()`. End users always get a 100% MIT binary with instant startup, zero stutter, and **no `libshacccg.suprx` required**. If your port synthesizes shaders dynamically at runtime (e.g., GameCube TEV), opt into `VITAGXM_ENABLE_RUNTIME_CG=ON` + `vgxm_shader_from_cg_cached()` (see [THIRD_PARTY.md](THIRD_PARTY.md) for the `GPL-3.0` notice on that optional mode).
- **Native `SceGxm` hardware rules:** `SceGxm` limits each render target to `<= 8` scenes per frame (validated & clamped by VitaGXM), and calling `vgxm_reserve_*_uniforms()` allocates a fresh uninitialized uniform block (write all active uniforms for that stage after reserving, or skip reserving if unchanged).

👉 **New to VitaGXM? Start with the full step-by-step [Developer Workflow Guide (docs/WORKFLOW.md)](docs/WORKFLOW.md).**

---

## Real PS Vita Hardware Showcase (`960x544` Native Captures)

Captured directly on retail PS Vita hardware via `vgxm_save_screenshot_bmp()` (100% pure-MIT builds, zero `vitaGL`, zero runtime `libshacccg.suprx`):

**Built-In Opt-In Splash Intro (`vgxm_play_intro(NULL)` — 100% pure-MIT, skippable, zero permanent VRAM):**

![VitaGXM Minimalist Splash Intro](docs/screenshots/00_intro_splash.png)

| 01 — Textured Cube + Offscreen FBO PiP | 02 — Feature Stress (322 Draws + Swizzle Check) |
|---|---|
| ![Textured Cube + Offscreen FBO](docs/screenshots/01_textured_cube.png) | ![Feature Stress](docs/screenshots/02_feature_stress.png) |
| **03 — Two-Pass `DF32M` Shadow Mapping** | **04 — Pure-MIT 2D Batcher (808 Quads / 4 Draws)** |
| ![Two-Pass Shadow Mapping](docs/screenshots/03_shadow_mapping.png) | ![2D Sprite Batcher](docs/screenshots/04_2d_sprites.png) |

| **05 — Official Pure-MIT Dear ImGui `v1.91.6` Backend** | **06 — Built-In `720x408->960x544` Scaling + 1-Line Profiler HUD** |
|---|---|
| ![VitaGXM Dear ImGui Pure-MIT Demo](docs/screenshots/05_dear_imgui.png) | ![Scaled Pass + Native Profiler HUD](docs/screenshots/06_scaled_profiler_hud.png) |

---

## Hardware Self-Test Suite (`24/24 PASS` on Retail Vita + Vita3K Verified)

[tests/hw_selftest/](tests/hw_selftest/) (`VGXMT0001`) verifies core `SceGxm` paths via automated GPU pixel readback on real PS Vita hardware (and core pure-MIT examples `VGXM00001`, `VGXM00003`, `VGXM00005` are also verified on **Vita3K**):
- `TEST1..TEST17`: Morton swizzle, `P8_RGBA`, `RGBA16F` HDR, UBOs, instancing, `4x MSAA`, `DXT1`/`DXT3`/`DXT5`, `PVRT4`, swizzled mipmaps, vertex texture fetch, `>65,535` non-indexed chunking, `preserve_depth` + 120-frame leak check (`0` leaked bytes), 6-face cubemaps, mip filter/LOD bias, hardware YUV420 NV12/I420 + zero-copy external wrap, 32-bone UBO skinning, and `720x408 -> 960x544` dynamic resolution scaling + profiler HUD (`17/17 PASS`)
- `TEST18_P4_PALETTED`: `VGXM_TEX_P4_RGBA` 4-bit 16-color paletted textures (linear + swizzled + live palette hot-swap) (`PASS`)
- `TEST19_HW_SRGB`: Hardware sRGB→linear texture decode (`188 -> 128`) + hardware PBE linear→sRGB `HALF4` render-target encode (`128 -> 188`) (`PASS`)
- `TEST20_GXM_TRANSFER`: `SceGxmTransfer` hardware 2D fill, copy, colorkey reject, 2×2 box downscale, and hardware mipmap generation (`PASS`)
- `TEST21_VISIBILITY_QUERIES`: 4-core SGX543 hardware visibility/occlusion queries (`INCREMENT` visible/occluded + boolean `SET`) (`PASS`)
- `TEST22_DEFERRED_MT_CMDLIST`: Multi-threaded `SceGxmDeferredContext` worker recording (`sceKernelCreateThread`) + `vgxm_execute_command_list()` replay (`PASS`)
- `TEST23_STARTER22_AND_VGXT`: Expanded 22-shader pure-MIT starter bank (`22/22` loaded) + pre-swizzled `.vgxt` loader (`PASS`)
- `TEST24_2D_SHAPES_AND_R2D`: Upgraded 2D circles/lines/measurement + `backends/sdl_render_vitagxm.c` offscreen render target (`0` validation errors) (`PASS`)

---

## Features (`v1.5.0` — Native PowerVR Complete)

- **100% pure MIT with zero external dependencies by default:** Links *only* stock VitaSDK stubs (`SceGxm_stub`, `SceDisplay_stub`, `SceKernelDmacMgr_stub`, `SceSysmodule_stub`, `SceCtrl_stub`, `SceLibKernel_stub`). Includes `CMake FetchContent`, `pkg-config` (`vitagxm.pc`), and a `vdpm` recipe (`packaging/vdpm/VITABUILD`).
- **22-shader pre-baked pure-MIT starter bank (`<vitagxm/vitagxm_starter.h>`):** `vgxm_starter_bank_open()` embeds 22 hardware-baked shaders (`12.6 KiB`: unlit, alpha-test, vertex-color, Blinn-Phong, PS2/GC fog+vcolor, 32-bone skinned, shadow depth + 4-tap PCF receiver, tangent-space normal-mapped, cubemap skybox, HDR post-FX, YUV420 video, and dual-texture blend compositor — strips to `0` bytes when unused).
- **Multi-threaded deferred command lists (`SceGxmDeferredContext`):** Record GPU draw calls on ARM Cores 1 & 2 via `vgxm_deferred_create()`, lock-free `vgxm_dctx_alloc_transient()`, and `vgxm_dctx_*`, then replay on Core 0 via `vgxm_execute_command_list()`.
- **Hardware 2D blitter (`SceGxmTransfer`):** `vgxm_transfer_fill()`, `vgxm_transfer_copy()`, `vgxm_transfer_copy_colorkey()`, `vgxm_transfer_downscale()`, and `vgxm_transfer_generate_mipmaps()` without consuming any 3D render-target scene slots.
- **Hardware occlusion queries & sRGB:** 4-core SGX543 visibility queries (`vgxm_query_pool_*`, `vgxm_query_begin/end`), hardware sRGB texture decode & `HALF4` PBE sRGB render-target encode, and `VGXM_BLEND_PROGRAMMABLE`.
- **1-command LAN remote shader baker & offline pre-swizzler:** Run `VitaGXM Shader Baker` (`VGXMB0002`, TCP port `9099`) on your dev Vita and compile/pack shaders straight from PC with `tools/bake_remote.py` (or `vitagxm_compile_shaders()` in CMake). Pre-swizzle & mipmap textures offline into `.vgxt` with `tools/vgxm_texconv.py` + `<vitagxm/vitagxm_texfile.h>`.
- **Built-in internal resolution scaling:** Set `VgxmDesc.render_width` / `render_height` (or call `vgxm_set_render_resolution()` at runtime) to render heavy 3D scenes at sub-native resolution (e.g. `720x408`) with automatic bilinear upscaling to `960x544`, plus `vgxm_begin_native_pass(true)` for crisp native-resolution HUD/UI overlays.
- **Fast native submission & O(1) GPU memory:** Pass-level driver state shadowing, UBOs, pre-resolved `VgxmUniform` writes, 24-bin CDRAM/LPDDR allocator with hardware DMAC (`>= 16 KiB`), and triple-buffered transient ring.
- **Complete texture, cubemap, YUV video & FBO support:** `RGBA8`, `RGB565`, `RGBA4444`, `RGBA5551`, `U8`, `L8A8`, `DXT1/3/5`, `PVRT2/4`, `P8_RGBA` (256-color), `P4_RGBA` (16-color), `RGBA16F`, `R16F`, hardware `YUV420P2`/`YVU420P2`/`YUV420P3` (BT.601/709 + zero-copy external wrap), 6-face cubemaps, `4x MSAA`, `DF32M` shadow maps, and `preserve_depth`.
- **Upgraded 2D batcher, C++17 RAII & opt-in UI backends:** `<vitagxm/vitagxm_2d.h>` (rotated/pivoted sprites, 9-slice, lines, circles, triangles, bitmap font), `<vitagxm/vitagxm_ttf.h>` (`stb_truetype` helper), `<vitagxm/vitagxm.hpp>` (move-only C++17 RAII handles), 1-line C11 profiler HUD (`<vitagxm/vitagxm_debug.h>`), plus pure-MIT **Dear ImGui**, **Pure-C Nuklear**, and **SDL2-style 2D Renderer** backends in [backends/](backends/).
- **NEON-accelerated math (`<vitagxm/vitagxm_math.h>`):** ARMv7 NEON 4x4 matrix multiply, vector transform, `[0, 1]` SceGxm projections, and 6-plane frustum culling.
- **Precompiled `.gxb` shader banks + On-Device Shader Baker + optional cached runtime Cg:** Pack offline `.gxp` shaders via `vitagxm_pack_shaders()`, bake `.cg -> .gxp` once on a dev Vita with [tools/vgxm_shader_baker/](tools/vgxm_shader_baker/), or opt into `VITAGXM_ENABLE_RUNTIME_CG=ON` with 1-line hash-keyed disk caching (`vgxm_shader_from_cg_cached`).
- **Opt-in minimalist splash intro (`vgxm_play_intro`):** 1-line built-in pure-MIT WipEout-inspired OLED splash, skippable by default, releases 100% of its temporary GPU memory before returning (strips to `0` bytes via `--gc-sections` when unused).
- **Safe tear-free screenshots & validation layer:** Built-in `vgxm_save_screenshot_bmp()` plus `-DVITAGXM_VALIDATION=ON` error callbacks.

---

## Documentation & Companions
- **[End-to-End Developer Workflow & Caveats (docs/WORKFLOW.md)](docs/WORKFLOW.md)** *(start here!)*
- **[Porting Classic Consoles: PS2 / GC / PSP / DC / N64 (docs/PORTING_CONSOLES.md)](docs/PORTING_CONSOLES.md)**
- **[API Reference (docs/API.md)](docs/API.md)**
- **[Migration Guide: `vitaGL` / `libvita2d` / raw `SceGxm` (docs/MIGRATION.md)](docs/MIGRATION.md)**
- **[Opt-In Backends: Dear ImGui, Nuklear & SDL2 2D (backends/README.md)](backends/README.md)**
- **[On-Device & LAN Remote Shader Baker (tools/vgxm_shader_baker/README.md)](tools/vgxm_shader_baker/README.md)**
- **[VitaSDK `vdpm` Package Recipe (packaging/vdpm/VITABUILD)](packaging/vdpm/VITABUILD)**
- **[Changelog (CHANGELOG.md)](CHANGELOG.md)**
- **[Third-Party Credits & Licensing (THIRD_PARTY.md)](THIRD_PARTY.md)**

---

## Seamless Integration (CMake)

### Option 1: `FetchContent` (Recommended)
```cmake
include(FetchContent)
FetchContent_Declare(
    VitaGXM
    GIT_REPOSITORY https://github.com/hypnomalice/VitaGXM.git
    GIT_TAG        v1.5.1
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
find_package(VitaGXM 1.5 REQUIRED)
target_link_libraries(my_vita_port PRIVATE VitaGXM::VitaGXM)
```

---

## Pure-MIT Examples

All 5 examples build cleanly with stock VitaSDK alone (`VITAGXM_ENABLE_RUNTIME_CG=OFF`). Press `SELECT` in any demo to capture a `960x544` BMP to `ux0:data/vitagxm_shots/`, or `START` to exit:
1. **[examples/01_textured_cube](examples/01_textured_cube)** (`VGXM00001`): Swizzled textured 3D cube rendered into an offscreen `320x184` FBO and `960x544` swapchain with a live PiP quad and 2D HUD.
2. **[examples/02_feature_stress](examples/02_feature_stress)** (`VGXM00002`): Hardware self-test & stress benchmark verifying SGX543 Morton swizzling via GPU readback, `vgxm_texture_update_rect()` streaming, depth-only shadow FBO, stencil, wireframe, depth bias, per-channel color masks, mid-pass scissored clears, and 320+ draws/frame at locked 60 FPS.
3. **[examples/03_shadow_mapping](examples/03_shadow_mapping)** (`VGXM00003`): Two-pass real-time shadow-mapped 3D scene (`512x512` `DF32M` shadow map + mipmapped swizzled floor & orbiting cubes).
4. **[examples/04_2d_sprites](examples/04_2d_sprites)** (`VGXM00004`): Pure-MIT 2D scrolling tilemap + 250 animated sprites (800+ batched quads/frame) using `<vitagxm/vitagxm_2d.h>` with zero custom shaders.
5. **[examples/05_video_yuv](examples/05_video_yuv)** (`VGXM00005`): Zero-copy double-buffered hardware `YUV420P2` (NV12 BT.601) video playback using the embedded starter bank (`post_fx_v` + `yuv_video_f`) and live profiler HUD.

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
This optionally links [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) (`LGPL-3.0`) and [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt) (`GPL-3.0`) for `vgxm_shader_from_cg()` and `vgxm_shader_from_cg_cached()`. See [THIRD_PARTY.md](THIRD_PARTY.md) for the `GPL-3.0` binary distribution notice when enabling this optional mode; keeping `VITAGXM_ENABLE_RUNTIME_CG=OFF` keeps **VitaGXM** 100% MIT.

---

## License

**VitaGXM** is licensed under the [MIT License](LICENSE). See [THIRD_PARTY.md](THIRD_PARTY.md) for platform and optional dependency credits.
