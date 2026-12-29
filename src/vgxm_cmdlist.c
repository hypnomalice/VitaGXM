/* SPDX-License-Identifier: MIT */
/* Lightweight reusable command-list wrapper over VgxmDeferredCtx / SceGxmCommandList
 * with host no-op stub fallback when compiled outside VitaSDK. */

#ifdef __vita__
#include "vgxm_internal.h"

VgxmResult vgxm_cmdlist_begin(VgxmDeferredCtx *dctx) {
    return vgxm_deferred_begin(dctx);
}

VgxmResult vgxm_cmdlist_end(VgxmDeferredCtx *dctx, VgxmCmdList *out_list) {
    return vgxm_deferred_end(dctx, out_list);
}

VgxmResult vgxm_cmdlist_execute(const VgxmCmdList *list) {
    return vgxm_execute_command_list(list);
}

void vgxm_cmdlist_reset(VgxmCmdList *list) {
    if (!list) return;
    memset(list, 0, sizeof(*list));
}

bool vgxm_cmdlist_is_valid(const VgxmCmdList *list) {
    return list != NULL && list->valid;
}

#else /* Host stub fallback */
#include <vitagxm/vitagxm.h>
#include <string.h>

VgxmResult vgxm_cmdlist_begin(VgxmDeferredCtx *dctx) {
    (void)dctx;
    return VGXM_OK;
}

VgxmResult vgxm_cmdlist_end(VgxmDeferredCtx *dctx, VgxmCmdList *out_list) {
    (void)dctx;
    if (!out_list) return VGXM_ERR_INVALID_ARG;
    memset(out_list, 0, sizeof(*out_list));
    out_list->valid = true;
    return VGXM_OK;
}

VgxmResult vgxm_cmdlist_execute(const VgxmCmdList *list) {
    if (!list || !list->valid) return VGXM_ERR_INVALID_ARG;
    return VGXM_OK;
}

void vgxm_cmdlist_reset(VgxmCmdList *list) {
    if (!list) return;
    memset(list, 0, sizeof(*list));
}

bool vgxm_cmdlist_is_valid(const VgxmCmdList *list) {
    return list != NULL && list->valid;
}
#endif
