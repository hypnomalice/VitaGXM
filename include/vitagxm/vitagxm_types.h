#ifndef VITAGXM_TYPES_H
#define VITAGXM_TYPES_H

#include <psp2/gxm.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VGXM_DISPLAY_WIDTH   960u
#define VGXM_DISPLAY_HEIGHT  544u
#define VGXM_DISPLAY_STRIDE  960u
#define VGXM_MAX_ATTRIBS     16u
#define VGXM_MAX_STREAMS     4u
#define VGXM_MAX_TEX_UNITS   16u

typedef struct VgxmTarget   VgxmTarget;
typedef struct VgxmBuffer   VgxmBuffer;
typedef struct VgxmTexture  VgxmTexture;
typedef struct VgxmShader   VgxmShader;
typedef struct VgxmBank     VgxmBank;
typedef struct VgxmPipeline VgxmPipeline;

typedef enum {
    VGXM_OK = 0,
    VGXM_ERR_INVALID_ARG = -1,
    VGXM_ERR_ALREADY_INIT = -2,
    VGXM_ERR_NOT_INIT = -3,
    VGXM_ERR_OUT_OF_MEMORY = -4,
    VGXM_ERR_GXM = -5,
    VGXM_ERR_IO = -6,
    VGXM_ERR_SHADER = -7,
    VGXM_ERR_UNSUPPORTED = -8
} VgxmResult;

typedef enum {
    VGXM_MEM_CDRAM = 0,  /* Fast GPU-local 128 MiB CDRAM (FBOs, static VBOs, hot textures) */
    VGXM_MEM_LPDDR = 1   /* Main cached user RAM mapped to GPU (streaming & large assets) */
} VgxmMemDomain;

typedef enum {
    VGXM_STAGE_VERTEX = 0,
    VGXM_STAGE_FRAGMENT = 1
} VgxmShaderStage;

typedef enum {
    VGXM_TEX_RGBA8 = 0,
    VGXM_TEX_RGB565,
    VGXM_TEX_RGBA4444,
    VGXM_TEX_RGBA5551,
    VGXM_TEX_U8,
    VGXM_TEX_L8A8,
    VGXM_TEX_DXT1,
    VGXM_TEX_DXT5,
    VGXM_TEX_P8_RGBA
} VgxmTextureFormat;

typedef enum {
    VGXM_FILTER_NEAREST = 0,
    VGXM_FILTER_LINEAR = 1
} VgxmFilter;

typedef enum {
    VGXM_WRAP_CLAMP = 0,
    VGXM_WRAP_REPEAT = 1,
    VGXM_WRAP_MIRROR = 2
} VgxmWrap;

typedef enum {
    VGXM_BLEND_NONE = 0,
    VGXM_BLEND_ALPHA,        /* src * srcA + dst * (1 - srcA) */
    VGXM_BLEND_PREMUL_ALPHA, /* src * 1    + dst * (1 - srcA) */
    VGXM_BLEND_ADDITIVE,     /* src * srcA + dst * 1          */
    VGXM_BLEND_MULTIPLY,     /* src * dst  + dst * 0          */
    VGXM_BLEND_CUSTOM        /* uses VgxmPipelineDesc.custom_blend */
} VgxmBlendPreset;

typedef enum {
    VGXM_CULL_NONE = 0,
    VGXM_CULL_CW   = 1,
    VGXM_CULL_CCW  = 2
} VgxmCullMode;

typedef enum {
    VGXM_DEPTH_NEVER    = 0,
    VGXM_DEPTH_LESS     = 1,
    VGXM_DEPTH_EQUAL    = 2,
    VGXM_DEPTH_LEQUAL   = 3,
    VGXM_DEPTH_GREATER  = 4,
    VGXM_DEPTH_NOTEQUAL = 5,
    VGXM_DEPTH_GEQUAL   = 6,
    VGXM_DEPTH_ALWAYS   = 7
} VgxmDepthFunc;

typedef enum {
    VGXM_PRIM_TRIANGLES      = 0,
    VGXM_PRIM_TRIANGLE_STRIP = 1,
    VGXM_PRIM_TRIANGLE_FAN   = 2,
    VGXM_PRIM_LINES          = 3,
    VGXM_PRIM_POINTS         = 4
} VgxmPrimitive;

typedef enum {
    VGXM_INDEX_U16 = 0,
    VGXM_INDEX_U32 = 1
} VgxmIndexType;

typedef struct {
    uint32_t param_buffer_bytes;       /* Default: 16 MiB */
    uint32_t vdm_ring_bytes;           /* Default: 128 KiB */
    uint32_t vertex_ring_bytes;        /* Default: 2 MiB */
    uint32_t fragment_ring_bytes;      /* Default: 1 MiB */
    uint32_t fragment_usse_bytes;      /* Default: 256 KiB */
    uint32_t transient_bytes_per_slot; /* Default: 4 MiB x 3 frame slots in LPDDR */
    uint32_t cdram_pool_bytes;         /* Default: 48 MiB suballocated CDRAM heap */
    uint32_t lpddr_pool_bytes;         /* Default: 32 MiB suballocated GPU-mapped LPDDR heap */
    uint32_t patcher_buffer_bytes;     /* Default: 2 MiB */
    uint32_t patcher_vusse_bytes;      /* Default: 256 KiB */
    uint32_t patcher_fusse_bytes;      /* Default: 256 KiB */
    SceGxmMultisampleMode msaa;        /* Default: SCE_GXM_MULTISAMPLE_NONE */
    bool     vsync;                    /* Default: true */
    bool     enable_runtime_cg;        /* Default: false (requires VITAGXM_HAS_RUNTIME_CG) */
} VgxmDesc;

typedef struct {
    uint32_t width;
    uint32_t height;
    bool     with_depth;
    bool     swizzled;                 /* Default: false (linear color target) */
    VgxmMemDomain domain;              /* Default: VGXM_MEM_CDRAM */
    SceGxmMultisampleMode msaa;        /* Default: SCE_GXM_MULTISAMPLE_NONE */
} VgxmTargetDesc;

typedef struct {
    size_t        size;
    size_t        align;               /* Default: 16 */
    VgxmMemDomain domain;              /* Default: VGXM_MEM_CDRAM */
    const void   *initial_data;        /* Optional initial upload */
} VgxmBufferDesc;

typedef struct {
    uint32_t          width;
    uint32_t          height;
    uint32_t          mip_levels;      /* 0 or 1 = single level */
    VgxmTextureFormat format;
    VgxmMemDomain     domain;          /* Default: VGXM_MEM_CDRAM */
    bool              swizzled;        /* Linear by default; true for pre-swizzled data */
    VgxmFilter        min_filter;      /* Default: VGXM_FILTER_LINEAR */
    VgxmFilter        mag_filter;      /* Default: VGXM_FILTER_LINEAR */
    VgxmWrap          wrap_u;          /* Default: VGXM_WRAP_CLAMP */
    VgxmWrap          wrap_v;          /* Default: VGXM_WRAP_CLAMP */
    const void       *initial_data;    /* Optional level-0 pixels */
    size_t            initial_bytes;   /* 0 = auto for uncompressed formats */
    const uint32_t   *palette_rgba;    /* 256 RGBA8 entries for VGXM_TEX_P8_RGBA */
} VgxmTextureDesc;

typedef struct {
    const char             *semantic;        /* Vertex shader input parameter name */
    uint16_t                stream_index;
    uint16_t                offset;
    SceGxmAttributeFormat   format;          /* e.g. SCE_GXM_ATTRIBUTE_FORMAT_F32 */
    uint8_t                 component_count; /* 1..4 */
} VgxmVertexAttrib;

typedef struct {
    uint16_t           stride;
    SceGxmIndexSource  index_source;         /* Default: SCE_GXM_INDEX_SOURCE_INDEX_16BIT */
} VgxmVertexStream;

typedef struct {
    const VgxmShader          *vertex_shader;
    const VgxmShader          *fragment_shader;
    VgxmVertexAttrib           attribs[VGXM_MAX_ATTRIBS];
    uint32_t                   attrib_count;
    VgxmVertexStream           streams[VGXM_MAX_STREAMS];
    uint32_t                   stream_count;
    VgxmBlendPreset            blend;
    SceGxmBlendInfo            custom_blend;  /* Used only when blend == VGXM_BLEND_CUSTOM */
    bool                       color_write_disable;
    bool                       depth_test;
    bool                       depth_write;
    VgxmDepthFunc              depth_func;    /* Default: VGXM_DEPTH_LEQUAL */
    VgxmCullMode               cull;          /* Default: VGXM_CULL_NONE */
    SceGxmOutputRegisterFormat output_format; /* Default: SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4 */
    SceGxmMultisampleMode      msaa;          /* Default: SCE_GXM_MULTISAMPLE_NONE */
} VgxmPipelineDesc;

typedef struct {
    bool  clear_color;
    float r, g, b, a;
    bool  clear_depth;
    float depth;
} VgxmClear;

typedef struct {
    uint64_t frame_index;
    uint32_t draws;
    uint32_t vertices;
    uint32_t transient_peak_bytes;
    uint32_t cdram_used_bytes;
    uint32_t cdram_total_bytes;
    uint32_t lpddr_used_bytes;
    uint32_t lpddr_total_bytes;
    uint32_t display_errors;
    float    frame_cpu_ms;
    float    end_scene_ms;
    float    display_queue_ms;
} VgxmStats;

#ifdef __cplusplus
}
#endif

#endif /* VITAGXM_TYPES_H */
