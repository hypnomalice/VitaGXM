/* SPDX-License-Identifier: MIT */
#ifndef VITAGXM_STARTER_H
#define VITAGXM_STARTER_H

#include "vitagxm.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Built-in pure-MIT pre-baked starter shader names contained in the bank returned by
 * vgxm_starter_bank_open() (27 shaders total: FP16 half4/fixed4 + zero-discard _opaque
 * variants). Allows building full 3D/2D/video VitaGXM apps on PC without baking custom
 * .cg shaders first (zero libshacccg.suprx required).
 *
 * Included shader pairs (sources in shaders/starter/ .cg files):
 *   - "unlit_tex_v" / "unlit_tex_f"
 *       VS attribs: a_pos (F32x3), a_uv (F32x2) | VS uniforms: u_mvp (mat4)
 *       FS uniforms: u_tex (TEXUNIT0), u_tint (float4)
 *
 *   - "unlit_alphatest_f" (pairs with "unlit_tex_v")
 *       FS uniforms: u_tex (TEXUNIT0), u_tint (float4), u_alpha_ref (float4: {threshold, ...})
 *
 *   - "vcolor_v" / "vcolor_f"
 *       VS attribs: a_pos (F32x3), a_col (U8Nx4 or F32x4) | VS uniforms: u_mvp (mat4)
 *
 *   - "lit_phong_v" / "lit_phong_f"
 *       VS attribs: a_pos (F32x3), a_nrm (F32x3), a_uv (F32x2)
 *       VS uniforms: u_mvp (mat4), u_model (mat4)
 *       FS uniforms: u_tex (TEXUNIT0), u_light_dir, u_light_col, u_ambient, u_eye_pos,
 *                    u_mat_params (float4: {spec_strength, spec_power, alpha_cutout, 0})
 *
 *   - "lit_fog_vcolor_v" / "lit_fog_vcolor_f"
 *       PS2/GC-era workhorse: vertex color + directional light + linear distance fog + alpha cutout.
 *       VS attribs: a_pos (F32x3), a_nrm (F32x3), a_uv (F32x2), a_col (U8Nx4/F32x4)
 *       VS uniforms: u_mvp, u_model, u_eye_pos, u_fog_params ({start, 1/(end-start), 0, 0})
 *       FS uniforms: u_tex (TEXUNIT0), u_light_dir, u_light_col, u_ambient,
 *                    u_fog_color ({r,g,b, alpha_cutout}), u_tint
 *
 *   - "skinned_lit_v" (pairs with "lit_phong_f")
 *       VS attribs: a_pos, a_nrm, a_uv, a_bones (F32x4/U8x4), a_weights (F32x4/U8Nx4)
 *       VS uniforms: u_mvp, u_model, u_bones[32] (UBO BUFFER[0], 32 x mat4)
 *
 *   - "depth_only_v" / "depth_only_f"
 *       Shadow-map depth pass. VS attribs: a_pos (F32x3) | VS uniforms: u_mvp (mat4)
 *
 *   - "lit_shadow_v" / "lit_shadow_f"
 *       Lit surface receiving a DF32M shadow map (TEXUNIT1) with 4-tap PCF.
 *       VS attribs: a_pos, a_nrm, a_uv | VS uniforms: u_mvp, u_model, u_light_vp
 *       FS uniforms: u_tex (TEXUNIT0), u_shadow_map (TEXUNIT1), u_light_dir, u_light_col,
 *                    u_ambient, u_shadow_params ({bias, inv_w, inv_h, shadow_strength})
 *
 *   - "lit_normalmap_v" / "lit_normalmap_f"
 *       Tangent-space normal-mapped Blinn-Phong.
 *       VS attribs: a_pos (F32x3), a_nrm (F32x3), a_tan (F32x4, w=sign), a_uv (F32x2)
 *       FS uniforms: u_tex (TEXUNIT0), u_normal_tex (TEXUNIT1), u_light_dir, u_light_col,
 *                    u_ambient, u_eye_pos, u_mat_params ({spec_str, spec_pow, nrm_scale, cutout})
 *
 *   - "skybox_cube_v" / "skybox_cube_f"
 *       VS attribs: a_pos (F32x3) | VS uniforms: u_vp_rot (mat4)
 *       FS uniforms: u_cube (samplerCUBE TEXUNIT0), u_tint (float4)
 *
 *   - "post_fx_v" / "post_fx_f"
 *       VS attribs: a_pos (F32x2 NDC), a_uv (F32x2)
 *       FS uniforms: u_tex (TEXUNIT0), u_params ({exposure, inv_gamma, vignette, saturation})
 *
 *   - "yuv_video_f" (pairs with "post_fx_v" or "unlit_tex_v")
 *       Hardware CSC YUV420 (NV12/NV21/I420) video quad.
 *       FS uniforms: u_tex (TEXUNIT0), u_tint, u_video_params ({contrast, brightness, 0, 0})
 *
 *   - "blend_composite_f" (pairs with "post_fx_v" or "unlit_tex_v")
 *       Dual-texture blend compositor (0=screen, 1=overlay, 2=difference, 3=add).
 *       FS uniforms: u_tex (TEXUNIT0), u_dst_tex (TEXUNIT1), u_tint, u_blend_mode ({mode, opacity, 0, 0})
 */

/**
 * Load VitaGXM's embedded pure-MIT starter shader bank from memory (zero disk I/O, zero
 * runtime shader compiler). Destroy the returned bank with vgxm_bank_destroy() once you have
 * extracted the shaders you need via vgxm_bank_get_shader().
 *
 * Dead-code strips to 0 bytes in apps that do not call this function.
 */
VgxmBank *vgxm_starter_bank_open(void);

#ifdef __cplusplus
}
#endif

#endif /* VITAGXM_STARTER_H */
