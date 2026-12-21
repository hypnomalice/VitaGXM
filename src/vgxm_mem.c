/* SPDX-License-Identifier: MIT */
#include "vgxm_internal.h"

size_t vgxm_align_up(size_t value, size_t align) {
    if (align <= 1u) return value;
    return (value + align - 1u) & ~(align - 1u);
}

VgxmResult vgxm_block_alloc(VgxmGpuBlock *out, size_t size, VgxmBlockKind kind, uint32_t gxm_attribs) {
    if (!out || size == 0u) return VGXM_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    out->uid = -1;
    out->kind = kind;

    SceKernelMemBlockType mem_type = SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE;
    size_t align = 4096u;
    const char *label = "vgxm_lpddr";

    if (kind == VGXM_BLOCK_CDRAM) {
        mem_type = SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW;
        align = 256u * 1024u;
        label = "vgxm_cdram";
    } else if (kind == VGXM_BLOCK_VUSSE) {
        mem_type = SCE_KERNEL_MEMBLOCK_TYPE_USER_RW;
        label = "vgxm_vusse";
    } else if (kind == VGXM_BLOCK_FUSSE) {
        mem_type = SCE_KERNEL_MEMBLOCK_TYPE_USER_RW;
        label = "vgxm_fusse";
    }

    size_t aligned = vgxm_align_up(size, align);
    SceUID uid = sceKernelAllocMemBlock(label, mem_type, (SceSize)aligned, NULL);
    if (uid < 0) return VGXM_ERR_OUT_OF_MEMORY;

    void *ptr = NULL;
    if (sceKernelGetMemBlockBase(uid, &ptr) < 0 || !ptr) {
        sceKernelFreeMemBlock(uid);
        return VGXM_ERR_OUT_OF_MEMORY;
    }

    int rc = 0;
    if (kind == VGXM_BLOCK_VUSSE) {
        rc = sceGxmMapVertexUsseMemory(ptr, aligned, &out->usse_offset);
    } else if (kind == VGXM_BLOCK_FUSSE) {
        rc = sceGxmMapFragmentUsseMemory(ptr, aligned, &out->usse_offset);
    } else {
        rc = sceGxmMapMemory(ptr, aligned, gxm_attribs);
    }

    if (rc < 0) {
        sceKernelFreeMemBlock(uid);
        return VGXM_ERR_GXM;
    }

    out->uid = uid;
    out->ptr = ptr;
    out->size = aligned;
    return VGXM_OK;
}

void vgxm_block_free(VgxmGpuBlock *blk) {
    if (!blk || !blk->ptr) return;
    if (blk->kind == VGXM_BLOCK_VUSSE) {
        sceGxmUnmapVertexUsseMemory(blk->ptr);
    } else if (blk->kind == VGXM_BLOCK_FUSSE) {
        sceGxmUnmapFragmentUsseMemory(blk->ptr);
    } else {
        sceGxmUnmapMemory(blk->ptr);
    }
    if (blk->uid >= 0) {
        sceKernelFreeMemBlock(blk->uid);
    }
    memset(blk, 0, sizeof(*blk));
    blk->uid = -1;
}

VgxmResult vgxm_pool_init(VgxmPool *pool, size_t size, VgxmMemDomain domain) {
    if (!pool || size == 0u) return VGXM_ERR_INVALID_ARG;
    memset(pool, 0, sizeof(*pool));

    VgxmBlockKind kind = (domain == VGXM_MEM_CDRAM) ? VGXM_BLOCK_CDRAM : VGXM_BLOCK_LPDDR;
    VgxmResult res = vgxm_block_alloc(&pool->block, size, kind, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE);
    if (res != VGXM_OK) return res;

    VgxmPoolNode *node = (VgxmPoolNode *)calloc(1, sizeof(VgxmPoolNode));
    if (!node) {
        vgxm_block_free(&pool->block);
        return VGXM_ERR_OUT_OF_MEMORY;
    }
    node->offset = 0u;
    node->size = pool->block.size;
    node->used = false;
    pool->head = node;
    pool->used_bytes = 0u;
    return VGXM_OK;
}

void vgxm_pool_shutdown(VgxmPool *pool) {
    if (!pool) return;
    VgxmPoolNode *cur = pool->head;
    while (cur) {
        VgxmPoolNode *next = cur->next;
        free(cur);
        cur = next;
    }
    pool->head = NULL;
    pool->used_bytes = 0u;
    vgxm_block_free(&pool->block);
}

static VgxmPool *pool_for_domain(VgxmMemDomain domain) {
    return (domain == VGXM_MEM_CDRAM) ? &g_vgxm.cdram_pool : &g_vgxm.lpddr_pool;
}

VgxmResult vgxm_pool_alloc(VgxmMemDomain domain, size_t size, size_t align, VgxmAlloc *out) {
    if (!out || size == 0u) return VGXM_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (align < 16u) align = 16u;

    VgxmPool *pool = pool_for_domain(domain);
    if (!pool->block.ptr) return VGXM_ERR_NOT_INIT;

    size_t req = vgxm_align_up(size, 16u);
    for (VgxmPoolNode *cur = pool->head; cur; cur = cur->next) {
        if (cur->used) continue;

        size_t aligned_off = vgxm_align_up(cur->offset, align);
        size_t pad = aligned_off - cur->offset;
        if (pad > cur->size || cur->size - pad < req) continue;

        /* Split leading alignment gap if non-zero */
        if (pad > 0u) {
            VgxmPoolNode *tail = (VgxmPoolNode *)calloc(1, sizeof(VgxmPoolNode));
            if (!tail) return VGXM_ERR_OUT_OF_MEMORY;
            tail->offset = aligned_off;
            tail->size = cur->size - pad;
            tail->used = false;
            tail->next = cur->next;
            cur->size = pad;
            cur->next = tail;
            cur = tail;
        }

        /* Split trailing remainder if large enough */
        if (cur->size > req) {
            VgxmPoolNode *rem = (VgxmPoolNode *)calloc(1, sizeof(VgxmPoolNode));
            if (!rem) return VGXM_ERR_OUT_OF_MEMORY;
            rem->offset = cur->offset + req;
            rem->size = cur->size - req;
            rem->used = false;
            rem->next = cur->next;
            cur->size = req;
            cur->next = rem;
        }

        cur->used = true;
        pool->used_bytes += cur->size;

        out->domain = domain;
        out->offset = cur->offset;
        out->size = cur->size;
        out->ptr = (uint8_t *)pool->block.ptr + cur->offset;
        return VGXM_OK;
    }

    /* Automatic CDRAM -> LPDDR spillover if CDRAM is full */
    if (domain == VGXM_MEM_CDRAM) {
        return vgxm_pool_alloc(VGXM_MEM_LPDDR, size, align, out);
    }
    return VGXM_ERR_OUT_OF_MEMORY;
}

void vgxm_pool_free(VgxmAlloc *alloc) {
    if (!alloc || !alloc->ptr || alloc->size == 0u) return;
    VgxmPool *pool = pool_for_domain(alloc->domain);
    VgxmPoolNode *prev = NULL;
    for (VgxmPoolNode *cur = pool->head; cur; prev = cur, cur = cur->next) {
        if (cur->offset == alloc->offset && cur->used) {
            cur->used = false;
            if (pool->used_bytes >= cur->size) pool->used_bytes -= cur->size;
            else pool->used_bytes = 0u;

            /* Coalesce with next free block */
            if (cur->next && !cur->next->used) {
                VgxmPoolNode *n = cur->next;
                cur->size += n->size;
                cur->next = n->next;
                free(n);
            }
            /* Coalesce with previous free block */
            if (prev && !prev->used) {
                prev->size += cur->size;
                prev->next = cur->next;
                free(cur);
            }
            break;
        }
    }
    memset(alloc, 0, sizeof(*alloc));
}

void vgxm_defer(VgxmDeferredFn fn, void *obj) {
    if (!fn || !obj) return;
    if (!g_vgxm.initialized) {
        fn(obj);
        return;
    }
    VgxmDeferredItem *item = (VgxmDeferredItem *)malloc(sizeof(VgxmDeferredItem));
    if (!item) {
        sceGxmFinish(g_vgxm.ctx);
        fn(obj);
        return;
    }
    item->fn = fn;
    item->obj = obj;
    item->next = g_vgxm.defer_ring[g_vgxm.defer_slot];
    g_vgxm.defer_ring[g_vgxm.defer_slot] = item;
}

void vgxm_defer_flush_slot(uint32_t slot) {
    slot %= VGXM_DEFER_SLOTS;
    VgxmDeferredItem *cur = g_vgxm.defer_ring[slot];
    g_vgxm.defer_ring[slot] = NULL;
    while (cur) {
        VgxmDeferredItem *next = cur->next;
        cur->fn(cur->obj);
        free(cur);
        cur = next;
    }
}

void vgxm_defer_flush_all(void) {
    for (uint32_t i = 0; i < VGXM_DEFER_SLOTS; ++i) {
        vgxm_defer_flush_slot(i);
    }
}
