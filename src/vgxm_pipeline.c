#include "vgxm_internal.h"

static SceGxmDepthFunc to_gxm_depth_func(VgxmDepthFunc fn) {
    switch (fn) {
    case VGXM_DEPTH_NEVER:    return SCE_GXM_DEPTH_FUNC_NEVER;
    case VGXM_DEPTH_LESS:     return SCE_GXM_DEPTH_FUNC_LESS;
    case VGXM_DEPTH_EQUAL:    return SCE_GXM_DEPTH_FUNC_EQUAL;
    case VGXM_DEPTH_LEQUAL:   return SCE_GXM_DEPTH_FUNC_LESS_EQUAL;
    case VGXM_DEPTH_GREATER:  return SCE_GXM_DEPTH_FUNC_GREATER;
    case VGXM_DEPTH_NOTEQUAL: return SCE_GXM_DEPTH_FUNC_NOT_EQUAL;
    case VGXM_DEPTH_GEQUAL:   return SCE_GXM_DEPTH_FUNC_GREATER_EQUAL;
    case VGXM_DEPTH_ALWAYS:
    default:                  return SCE_GXM_DEPTH_FUNC_ALWAYS;
    }
}

static SceGxmCullMode to_gxm_cull(VgxmCullMode c) {
    switch (c) {
    case VGXM_CULL_CW:  return SCE_GXM_CULL_CW;
    case VGXM_CULL_CCW: return SCE_GXM_CULL_CCW;
    case VGXM_CULL_NONE:
    default:            return SCE_GXM_CULL_NONE;
    }
}

static SceGxmPrimitiveType to_gxm_prim(VgxmPrimitive p) {
    switch (p) {
    case VGXM_PRIM_TRIANGLE_STRIP: return SCE_GXM_PRIMITIVE_TRIANGLE_STRIP;
    case VGXM_PRIM_TRIANGLE_FAN:   return SCE_GXM_PRIMITIVE_TRIANGLE_FAN;
    case VGXM_PRIM_LINES:          return SCE_GXM_PRIMITIVE_LINES;
    case VGXM_PRIM_POINTS:         return SCE_GXM_PRIMITIVE_POINTS;
    case VGXM_PRIM_TRIANGLES:
    default:                       return SCE_GXM_PRIMITIVE_TRIANGLES;
    }
}

static void fill_blend_info(const VgxmPipelineDesc *desc, SceGxmBlendInfo *out) {
    memset(out, 0, sizeof(*out));
    if (desc->blend == VGXM_BLEND_CUSTOM) {
        *out = desc->custom_blend;
        return;
    }

    out->colorMask = desc->color_write_disable ? SCE_GXM_COLOR_MASK_NONE : SCE_GXM_COLOR_MASK_ALL;
    out->colorFunc = SCE_GXM_BLEND_FUNC_NONE;
    out->alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
    out->colorSrc  = SCE_GXM_BLEND_FACTOR_ONE;
    out->colorDst  = SCE_GXM_BLEND_FACTOR_ZERO;
    out->alphaSrc  = SCE_GXM_BLEND_FACTOR_ONE;
    out->alphaDst  = SCE_GXM_BLEND_FACTOR_ZERO;

    switch (desc->blend) {
    case VGXM_BLEND_ALPHA:
        out->colorFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->colorSrc  = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
        out->colorDst  = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        out->alphaSrc  = SCE_GXM_BLEND_FACTOR_ONE;
        out->alphaDst  = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    case VGXM_BLEND_PREMUL_ALPHA:
        out->colorFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->colorSrc  = SCE_GXM_BLEND_FACTOR_ONE;
        out->colorDst  = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        out->alphaSrc  = SCE_GXM_BLEND_FACTOR_ONE;
        out->alphaDst  = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        break;
    case VGXM_BLEND_ADDITIVE:
        out->colorFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->colorSrc  = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
        out->colorDst  = SCE_GXM_BLEND_FACTOR_ONE;
        out->alphaSrc  = SCE_GXM_BLEND_FACTOR_ONE;
        out->alphaDst  = SCE_GXM_BLEND_FACTOR_ONE;
        break;
    case VGXM_BLEND_MULTIPLY:
        out->colorFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        out->colorSrc  = SCE_GXM_BLEND_FACTOR_DST_COLOR;
        out->colorDst  = SCE_GXM_BLEND_FACTOR_ZERO;
        out->alphaSrc  = SCE_GXM_BLEND_FACTOR_DST_ALPHA;
        out->alphaDst  = SCE_GXM_BLEND_FACTOR_ZERO;
        break;
    case VGXM_BLEND_NONE:
    default:
        break;
    }
}

void vgxm_pipeline_desc_defaults(VgxmPipelineDesc *desc) {
    if (!desc) return;
    memset(desc, 0, sizeof(*desc));
    desc->blend         = VGXM_BLEND_NONE;
    desc->depth_test    = true;
    desc->depth_write   = true;
    desc->depth_func    = VGXM_DEPTH_LEQUAL;
    desc->cull          = VGXM_CULL_NONE;
    desc->output_format = SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;
    desc->msaa          = SCE_GXM_MULTISAMPLE_NONE;
}

VgxmPipeline *vgxm_pipeline_create(const VgxmPipelineDesc *desc) {
    if (!g_vgxm.initialized || !desc || !desc->vertex_shader || !desc->fragment_shader) return NULL;
    if (desc->attrib_count > VGXM_MAX_ATTRIBS || desc->stream_count > VGXM_MAX_STREAMS) return NULL;

    SceGxmVertexAttribute gxm_attribs[VGXM_MAX_ATTRIBS];
    SceGxmVertexStream    gxm_streams[VGXM_MAX_STREAMS];
    uint32_t active_attribs = 0u;

    for (uint32_t i = 0; i < desc->attrib_count; ++i) {
        const VgxmVertexAttrib *a = &desc->attribs[i];
        const SceGxmProgramParameter *param = vgxm_shader_param(desc->vertex_shader, a->semantic);
        if (!param) continue; /* Allow unused attributes to be cleanly omitted */
        gxm_attribs[active_attribs].streamIndex    = a->stream_index;
        gxm_attribs[active_attribs].offset         = a->offset;
        gxm_attribs[active_attribs].format         = a->format;
        gxm_attribs[active_attribs].componentCount = a->component_count;
        gxm_attribs[active_attribs].regIndex       = (uint16_t)sceGxmProgramParameterGetResourceIndex(param);
        active_attribs++;
    }

    for (uint32_t i = 0; i < desc->stream_count; ++i) {
        gxm_streams[i].stride      = desc->streams[i].stride;
        gxm_streams[i].indexSource = desc->streams[i].index_source
                                         ? desc->streams[i].index_source
                                         : SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
    }

    VgxmPipeline *pipe = (VgxmPipeline *)calloc(1, sizeof(VgxmPipeline));
    if (!pipe) return NULL;

    if (sceGxmShaderPatcherCreateVertexProgram(
            g_vgxm.patcher,
            desc->vertex_shader->patcher_id,
            gxm_attribs,
            active_attribs,
            gxm_streams,
            desc->stream_count,
            &pipe->vprog) < 0) {
        free(pipe);
        return NULL;
    }

    SceGxmBlendInfo blend_info;
    fill_blend_info(desc, &blend_info);
    SceGxmOutputRegisterFormat out_fmt = desc->output_format
                                             ? desc->output_format
                                             : SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;

    if (sceGxmShaderPatcherCreateFragmentProgram(
            g_vgxm.patcher,
            desc->fragment_shader->patcher_id,
            out_fmt,
            desc->msaa,
            &blend_info,
            desc->vertex_shader->program,
            &pipe->fprog) < 0) {
        sceGxmShaderPatcherReleaseVertexProgram(g_vgxm.patcher, pipe->vprog);
        free(pipe);
        return NULL;
    }

    pipe->depth_test  = desc->depth_test;
    pipe->depth_write = desc->depth_write;
    pipe->depth_func  = desc->depth_func;
    pipe->cull        = desc->cull;
    return pipe;
}

static void pipeline_free_now(void *obj) {
    VgxmPipeline *pipe = (VgxmPipeline *)obj;
    if (!pipe) return;
    if (pipe->fprog && g_vgxm.patcher) sceGxmShaderPatcherReleaseFragmentProgram(g_vgxm.patcher, pipe->fprog);
    if (pipe->vprog && g_vgxm.patcher) sceGxmShaderPatcherReleaseVertexProgram(g_vgxm.patcher, pipe->vprog);
    free(pipe);
}

void vgxm_pipeline_destroy(VgxmPipeline *pipe) {
    if (!pipe) return;
    vgxm_defer(pipeline_free_now, pipe);
}

void vgxm_bind_pipeline(const VgxmPipeline *pipe) {
    if (!g_vgxm.in_pass || !pipe) return;
    g_vgxm.bound_pipe = pipe;

    sceGxmSetVertexProgram(g_vgxm.ctx, pipe->vprog);
    sceGxmSetFragmentProgram(g_vgxm.ctx, pipe->fprog);
    sceGxmSetCullMode(g_vgxm.ctx, to_gxm_cull(pipe->cull));

    SceGxmDepthFunc df = pipe->depth_test ? to_gxm_depth_func(pipe->depth_func) : SCE_GXM_DEPTH_FUNC_ALWAYS;
    SceGxmDepthWriteMode dw = pipe->depth_write ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
    sceGxmSetFrontDepthFunc(g_vgxm.ctx, df);
    sceGxmSetBackDepthFunc(g_vgxm.ctx, df);
    sceGxmSetFrontDepthWriteEnable(g_vgxm.ctx, dw);
    sceGxmSetBackDepthWriteEnable(g_vgxm.ctx, dw);
}

void vgxm_set_viewport(float x, float y, float w, float h, float zmin, float zmax) {
    if (!g_vgxm.in_pass) return;
    const float x_scale = w * 0.5f;
    const float x_off   = x + w * 0.5f;
    const float y_scale = -h * 0.5f;
    const float y_off   = y + h * 0.5f;
    const float z_scale = zmax - zmin;
    const float z_off   = zmin;
    sceGxmSetViewport(g_vgxm.ctx, x_off, x_scale, y_off, y_scale, z_off, z_scale);
}

void vgxm_set_scissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    if (!g_vgxm.in_pass) return;
    if (w == 0u || h == 0u) return;
    uint32_t x_max = x + w - 1u;
    uint32_t y_max = y + h - 1u;
    if (x_max >= g_vgxm.pass_w) x_max = g_vgxm.pass_w - 1u;
    if (y_max >= g_vgxm.pass_h) y_max = g_vgxm.pass_h - 1u;
    if (x > x_max) x = x_max;
    if (y > y_max) y = y_max;
    sceGxmSetRegionClip(g_vgxm.ctx, SCE_GXM_REGION_CLIP_OUTSIDE, x, y, x_max, y_max);
}

void vgxm_bind_vertex_stream(uint32_t stream_index, const void *ptr) {
    if (!g_vgxm.in_pass || stream_index >= VGXM_MAX_STREAMS || !ptr) return;
    sceGxmSetVertexStream(g_vgxm.ctx, stream_index, ptr);
}

void vgxm_bind_texture(uint32_t unit, const VgxmTexture *tex) {
    if (!g_vgxm.in_pass || unit >= VGXM_MAX_TEX_UNITS || !tex) return;
    sceGxmSetFragmentTexture(g_vgxm.ctx, unit, &tex->gxm_tex);
}

void *vgxm_reserve_vertex_uniforms(void) {
    if (!g_vgxm.in_pass || !g_vgxm.bound_pipe) return NULL;
    void *buf = NULL;
    if (sceGxmReserveVertexDefaultUniformBuffer(g_vgxm.ctx, &buf) < 0) return NULL;
    return buf;
}

void *vgxm_reserve_fragment_uniforms(void) {
    if (!g_vgxm.in_pass || !g_vgxm.bound_pipe) return NULL;
    void *buf = NULL;
    if (sceGxmReserveFragmentDefaultUniformBuffer(g_vgxm.ctx, &buf) < 0) return NULL;
    return buf;
}

void vgxm_uniform_set_floats(void *uniform_buf, const SceGxmProgramParameter *param,
                             const float *values, uint32_t float_count) {
    if (!uniform_buf || !param || !values || float_count == 0u) return;
    sceGxmSetUniformDataF(uniform_buf, param, 0u, float_count, values);
}

void vgxm_draw_indexed(VgxmPrimitive prim, VgxmIndexType index_type,
                       const void *indices, uint32_t index_count) {
    if (!g_vgxm.in_pass || !g_vgxm.bound_pipe || !indices || index_count == 0u) return;
    SceGxmIndexFormat fmt = (index_type == VGXM_INDEX_U32) ? SCE_GXM_INDEX_FORMAT_U32
                                                           : SCE_GXM_INDEX_FORMAT_U16;
    sceGxmDraw(g_vgxm.ctx, to_gxm_prim(prim), fmt, indices, index_count);
    g_vgxm.stats.draws++;
    g_vgxm.stats.vertices += index_count;
}

void vgxm_draw(VgxmPrimitive prim, uint32_t first_vertex, uint32_t vertex_count) {
    if (!g_vgxm.in_pass || !g_vgxm.bound_pipe || vertex_count == 0u) return;
    if (first_vertex + vertex_count > VGXM_SEQ_INDEX_COUNT) return;
    const uint16_t *idx = (const uint16_t *)g_vgxm.seq_indices.ptr + first_vertex;
    sceGxmDraw(g_vgxm.ctx, to_gxm_prim(prim), SCE_GXM_INDEX_FORMAT_U16, idx, vertex_count);
    g_vgxm.stats.draws++;
    g_vgxm.stats.vertices += vertex_count;
}

/* =========================================================================
 * Built-in Fullscreen Clear Pipelines
 * ========================================================================= */

static const char kClearVertCg[] =
    "void main(float2 a_pos, uniform float u_depth, out float4 o_pos : POSITION) {\n"
    "    o_pos = float4(a_pos.x, a_pos.y, u_depth, 1.0f);\n"
    "}\n";

static const char kClearFragCg[] =
    "float4 main(uniform float4 u_color) : COLOR {\n"
    "    return u_color;\n"
    "}\n";

static const SceGxmProgramParameter *g_clear_u_depth;

VgxmResult vgxm_set_clear_shaders(const VgxmShader *vert, const VgxmShader *frag) {
    if (!g_vgxm.initialized || !vert || !frag) return VGXM_ERR_INVALID_ARG;

    if (g_vgxm.clear_pipe_color) { vgxm_pipeline_destroy(g_vgxm.clear_pipe_color); g_vgxm.clear_pipe_color = NULL; }
    if (g_vgxm.clear_pipe_depth) { vgxm_pipeline_destroy(g_vgxm.clear_pipe_depth); g_vgxm.clear_pipe_depth = NULL; }
    if (g_vgxm.clear_pipe_both)  { vgxm_pipeline_destroy(g_vgxm.clear_pipe_both);  g_vgxm.clear_pipe_both  = NULL; }

    VgxmPipelineDesc pd;
    vgxm_pipeline_desc_defaults(&pd);
    pd.vertex_shader = vert;
    pd.fragment_shader = frag;
    pd.attrib_count = 1u;
    pd.attribs[0].semantic = "a_pos";
    pd.attribs[0].stream_index = 0u;
    pd.attribs[0].offset = 0u;
    pd.attribs[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
    pd.attribs[0].component_count = 2u;
    pd.stream_count = 1u;
    pd.streams[0].stride = 2u * sizeof(float);
    pd.streams[0].index_source = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
    pd.depth_func = VGXM_DEPTH_ALWAYS;
    pd.cull = VGXM_CULL_NONE;
    pd.msaa = g_vgxm.desc.msaa;

    /* Color only */
    pd.color_write_disable = false;
    pd.depth_test = false;
    pd.depth_write = false;
    g_vgxm.clear_pipe_color = vgxm_pipeline_create(&pd);

    /* Depth only */
    pd.color_write_disable = true;
    pd.depth_test = true;
    pd.depth_write = true;
    g_vgxm.clear_pipe_depth = vgxm_pipeline_create(&pd);

    /* Both color + depth */
    pd.color_write_disable = false;
    pd.depth_test = true;
    pd.depth_write = true;
    g_vgxm.clear_pipe_both = vgxm_pipeline_create(&pd);

    g_clear_u_depth = vgxm_shader_param(vert, "u_depth");
    g_vgxm.clear_u_color = vgxm_shader_param(frag, "u_color");

    return (g_vgxm.clear_pipe_color && g_vgxm.clear_pipe_depth && g_vgxm.clear_pipe_both)
               ? VGXM_OK : VGXM_ERR_SHADER;
}

VgxmResult vgxm_clear_init_runtime_cg(void) {
    g_vgxm.clear_vs_owned = vgxm_shader_from_cg(kClearVertCg, sizeof(kClearVertCg) - 1u,
                                                VGXM_STAGE_VERTEX, NULL);
    g_vgxm.clear_fs_owned = vgxm_shader_from_cg(kClearFragCg, sizeof(kClearFragCg) - 1u,
                                                VGXM_STAGE_FRAGMENT, NULL);
    if (!g_vgxm.clear_vs_owned || !g_vgxm.clear_fs_owned) return VGXM_ERR_SHADER;
    return vgxm_set_clear_shaders(g_vgxm.clear_vs_owned, g_vgxm.clear_fs_owned);
}

void vgxm_clear_shutdown(void) {
    if (g_vgxm.clear_pipe_color) { vgxm_pipeline_destroy(g_vgxm.clear_pipe_color); g_vgxm.clear_pipe_color = NULL; }
    if (g_vgxm.clear_pipe_depth) { vgxm_pipeline_destroy(g_vgxm.clear_pipe_depth); g_vgxm.clear_pipe_depth = NULL; }
    if (g_vgxm.clear_pipe_both)  { vgxm_pipeline_destroy(g_vgxm.clear_pipe_both);  g_vgxm.clear_pipe_both  = NULL; }
    if (g_vgxm.clear_vs_owned)   { vgxm_shader_destroy(g_vgxm.clear_vs_owned);     g_vgxm.clear_vs_owned   = NULL; }
    if (g_vgxm.clear_fs_owned)   { vgxm_shader_destroy(g_vgxm.clear_fs_owned);     g_vgxm.clear_fs_owned   = NULL; }
    g_clear_u_depth = NULL;
    g_vgxm.clear_u_color = NULL;
}

void vgxm_clear_draw(const VgxmClear *clear) {
    if (!clear || !g_vgxm.clear_quad_vbo.ptr || !g_vgxm.clear_quad_ibo.ptr) return;

    const VgxmPipeline *pipe = NULL;
    if (clear->clear_color && clear->clear_depth) pipe = g_vgxm.clear_pipe_both;
    else if (clear->clear_color)                  pipe = g_vgxm.clear_pipe_color;
    else if (clear->clear_depth)                  pipe = g_vgxm.clear_pipe_depth;
    if (!pipe) return;

    vgxm_bind_pipeline(pipe);
    vgxm_bind_vertex_stream(0u, g_vgxm.clear_quad_vbo.ptr);

    float depth_val = clear->clear_depth ? clear->depth : 1.0f;
    void *vu = vgxm_reserve_vertex_uniforms();
    vgxm_uniform_set_floats(vu, g_clear_u_depth, &depth_val, 1u);

    float rgba[4] = { clear->r, clear->g, clear->b, clear->a };
    void *fu = vgxm_reserve_fragment_uniforms();
    vgxm_uniform_set_floats(fu, g_vgxm.clear_u_color, rgba, 4u);

    vgxm_draw_indexed(VGXM_PRIM_TRIANGLES, VGXM_INDEX_U16, g_vgxm.clear_quad_ibo.ptr, 6u);
}
