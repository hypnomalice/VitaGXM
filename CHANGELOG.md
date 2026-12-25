# Changelog

All notable changes to **VitaGXM** are documented in this file.

## [1.5.1] - 2026-12-25

### Fixed
- Removed exported `target_link_options(VitaGXM PUBLIC -Wl,--gc-sections)` from `CMakeLists.txt` so consuming applications choose their own linker flags (retains `-ffunction-sections -fdata-sections` on the static library objects).

## [1.5.0] - 2026-12-24 ("Native PowerVR Complete")

### Added
- **Multi-Threaded Deferred Command Lists (`SceGxmDeferredContext`):** `vgxm_deferred_create()`, `vgxm_deferred_begin()` / `vgxm_deferred_end()`, lock-free per-worker `vgxm_dctx_alloc_transient()`, full `vgxm_dctx_*` recording API, and `vgxm_execute_command_list()` for recording GPU draw batches on ARM Cores 1 & 2 in parallel.
- **Hardware 2D Blitter (`SceGxmTransfer`):** `vgxm_transfer_fill()`, `vgxm_transfer_copy()`, `vgxm_transfer_copy_colorkey()`, hardware 2×2 box `vgxm_transfer_downscale()`, `vgxm_transfer_generate_mipmaps()`, and `vgxm_transfer_finish()` — runs on SGX543's 2D transfer engine without consuming any 3D render-target scene slots.
- **4-Bit 16-Color Paletted Textures (`VGXM_TEX_P4_RGBA`):** Linear and SGX543 Morton-swizzled 4-bit CLUT textures with live `vgxm_texture_set_palette()` swaps (ideal for PS2, GameCube, and PSP ports).
- **Hardware sRGB / Gamma Decode & Encode:** `VgxmTextureDesc.srgb`, `VgxmCubeTextureDesc.srgb`, `vgxm_texture_set_srgb()`, and `VgxmTargetDesc.srgb` (hardware PBE linear→sRGB encoding with `HALF4` output).
- **Hardware Visibility / Occlusion Queries:** `vgxm_query_pool_create()`, `vgxm_query_pool_bind()`, `vgxm_query_pool_reset()`, `vgxm_query_begin()` / `vgxm_query_end()` (`VGXM_QUERY_OP_INCREMENT` & `VGXM_QUERY_OP_SET`), and 4-core summed `vgxm_query_get_result()`.
- **Programmable Blend Preset (`VGXM_BLEND_PROGRAMMABLE`):** Passes `blendInfo = NULL` to `sceGxmShaderPatcherCreateFragmentProgram` for zero-blend-overhead / native-color pipelines.
- **1-Command LAN Remote Shader Baker:** Added live TCP port `9099` daemon mode to `tools/vgxm_shader_baker/`, paired with zero-dependency PC CLI `tools/bake_remote.py` (with `--ping`, `--pack`, `--c-header`, `.sha256` caching, and `psp2cgc` auto-detection) and `vitagxm_compile_shaders()` in `cmake/VitaGXMShaders.cmake`.
- **Offline Pre-Swizzler & `.vgxt` Loader:** `tools/vgxm_texconv.py` converts images into pre-swizzled, mipmapped, palette-quantized `.vgxt` files loaded directly into CDRAM via `<vitagxm/vitagxm_texfile.h>`.
- **Expanded 22-Shader Pure-MIT Starter Bank (`12.6 KiB`):** Hardware-baked over LAN on retail PS Vita — adds `unlit_alphatest_f`, `lit_fog_vcolor_v/f` (PS2/GC workhorse), `depth_only_v/f`, `lit_shadow_v/f` (4-tap PCF), `lit_normalmap_v/f`, `yuv_video_f`, and `blend_composite_f`.
- **Upgraded 2D Batcher & Optional TrueType Helper:** `vgxm_2d_sprite_ex()` (rotated/pivoted sprites), `vgxm_2d_nineslice()`, `vgxm_2d_line()`, `vgxm_2d_rect_outline()`, `vgxm_2d_triangle()`, `vgxm_2d_circle()`, `vgxm_2d_circle_outline()`, `vgxm_2d_measure_text()`, plus opt-in `<vitagxm/vitagxm_ttf.h>` (`stb_truetype` atlas wrapper).
- **Header-Only C++17 RAII Wrapper (`<vitagxm/vitagxm.hpp>`):** Move-only zero-overhead RAII handles (`vgxm::Context`, `Texture`, `Target`, `Buffer`, `Pipeline`, `QueryPool`, `DeferredContext`, `FrameScope`, `PassScope`, `Batch2DScope`).
- **New Pure-MIT Opt-In Backends & Example 05:** Pure-C Nuklear GUI backend (`backends/nuklear_vitagxm.h`), SDL2-style batched 2D hardware renderer (`backends/sdl_render_vitagxm.{h,c}`), and `examples/05_video_yuv` (`VGXM00005`).
- **Ecosystem & Verification:** VitaSDK `vdpm` recipe (`packaging/vdpm/VITABUILD`), console porting blueprint (`docs/PORTING_CONSOLES.md`), expanded **24/24 PASS** retail PS Vita hardware self-test suite, and verified **Vita3K** compatibility across examples.

### Fixed
- Removed hardcoded `-mfloat-abi=hard` from `CMakeLists.txt` so VitaGXM automatically matches whatever float ABI the active VitaSDK toolchain uses (`hard` or `softfp`).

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
