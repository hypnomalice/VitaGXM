# Changelog

All notable changes to **VitaGXM** are documented in this file.

## [1.4.0] - 2026-12-21 ("Batteries Included")

### Added
- **Pre-Baked Pure-MIT Starter Shader Bank (`<vitagxm/vitagxm_starter.h>`):** Embedded `5.5 KiB` hardware-baked `.gxb` bank (`vgxm_starter_bank_open()`, plus standalone `shaders/starter/vitagxm_starter.gxb` and `.cg` sources) with 11 ready-to-use 3D shaders (`unlit_tex`, `vcolor`, `lit_phong`, 32-bone `skinned_lit`, `skybox_cube`, and HDR/vignette `post_fx`). Lets PC/Vita3K developers build full 3D VitaGXM apps on day one with zero shader baking and zero `libshacccg.suprx` — dead-code strips to `0` bytes when unused.
- **Built-In Internal Resolution Scaling:** `VgxmDesc.render_width` / `render_height` / `present_nearest`, dynamic `vgxm_set_render_resolution()`, `vgxm_get_render_resolution()`, and `vgxm_begin_native_pass(bool blit_scaled)` for sub-native 3D rendering (e.g. `720x408 -> 960x544`) with automatic bilinear upscaling and crisp native `960x544` HUD overlays.
- **Cubemaps & Hardware Mipmap/LOD Control:** `vgxm_texture_create_cube()`, `vgxm_texture_update_cube_face()`, `vgxm_texture_set_mip_filter()`, and `vgxm_texture_get_lod_bias()`.
- **Hardware YUV420 Video Textures & Zero-Copy `SceAvPlayer` Wrapping:** `VGXM_TEX_YUV420P2_BT601`, `VGXM_TEX_YUV420P2_BT709` (NV12), `VGXM_TEX_YVU420P2_BT601` (NV21), `VGXM_TEX_YUV420P3_BT601`, `VGXM_TEX_YUV420P3_BT709` (I420), `vgxm_set_yuv_profile()`, `vgxm_texture_wrap_external()`, and `vgxm_texture_set_external_data()`. Hardware-verified SGX543 YUV420 channel/plane ordering on retail Vita.
- **1-Line Pure-MIT C11 Profiler HUD (`<vitagxm/vitagxm_debug.h>`):** `vgxm_debug_draw_hud(corner)` draws live FPS, CPU frame time, active resolution, draw/vertex counts, CDRAM/LPDDR pool bars, transient ring peak, and validation warnings with zero C++/ImGui dependency.
- **Packaging & Ecosystem:** `pkg-config` (`vitagxm.pc`), top-level guard for seamless `CMake FetchContent`, GitHub Social Preview (`docs/social_preview.png`), and centered adaptive dark/light README header logo (`docs/logo_dark.png`, `docs/logo_light.png`).
- **Expanded Hardware Self-Test Suite:** Grown from 12 to **17 automated real-hardware GPU readback tests** (`17/17 PASS`, zero leaked bytes, zero validation errors).

## [1.3.0] - 2026-12-21
- Added minimalist WipEout / Designers Republic OLED splash intro (`vgxm_play_intro(NULL)`), pure MIT, skippable, zero permanent VRAM.
- Added full End-to-End Developer Workflow guide (`docs/WORKFLOW.md`) and clarified upfront scope/caveats.
- Added GitHub Actions VitaSDK CI verifying pure-MIT build, Dear ImGui backend (`void*` and `uint64_t` `ImTextureID`), and consumer `find_package` / `add_subdirectory` integration.

## [1.2.0] - 2026-12-21
- Added official pure-MIT Dear ImGui backend (`backends/imgui_impl_vitagxm.{h,cpp}`) and hardware-verified demo (`backends/example_imgui/`).
- Added on-device `.cg -> .gxp` Shader Baker (`tools/vgxm_shader_baker/`).
- Fixed automatic 4×4-block SGX543 Morton swizzling for linear `DXT1`/`DXT3`/`DXT5` uploads and `DF32M` shadow-map untouched-tile clearing.

## [1.1.0] - 2026-12-21
- Added built-in `vgxm_save_screenshot_bmp()`, `VGXM_TEX_DXT3` / `PVRT2` / `PVRT4` / `RGBA16F` / `R16F`, explicit UBO binding, instanced draws, vertex texture fetch, non-indexed `>65535` vertex chunking, and 12-test hardware self-test suite.

## [1.0.0] - 2026-12-21
- Initial clean-room pure-MIT release of VitaGXM with O(1) segregated-bin CDRAM/LPDDR allocator, state shadowing, Morton swizzling, `.gxb` shader banks, NEON math, 2D sprite/font batcher, and 4 hardware-verified examples.
