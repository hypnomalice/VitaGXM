/* SPDX-License-Identifier: MIT */
#ifndef VITAGXM_HPP
#define VITAGXM_HPP

/*
 * Header-only C++17 zero-overhead RAII wrapper for VitaGXM.
 * Move-only GPU resource handles automatically invoke deferred VitaGXM destruction on scope exit.
 */

#include "vitagxm.h"
#include "vitagxm_2d.h"
#include "vitagxm_starter.h"

#include <utility>

namespace vgxm {

template <typename T, void (*DestroyFn)(T *)>
class Handle {
public:
    Handle() noexcept = default;
    explicit Handle(T *ptr) noexcept : ptr_(ptr) {}
    ~Handle() noexcept { reset(); }

    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;

    Handle(Handle &&other) noexcept : ptr_(std::exchange(other.ptr_, nullptr)) {}
    Handle &operator=(Handle &&other) noexcept {
        if (this != &other) {
            reset();
            ptr_ = std::exchange(other.ptr_, nullptr);
        }
        return *this;
    }

    void reset(T *next = nullptr) noexcept {
        if (ptr_) DestroyFn(ptr_);
        ptr_ = next;
    }

    T *release() noexcept { return std::exchange(ptr_, nullptr); }
    T *get() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    T *ptr_ = nullptr;
};

using Buffer          = Handle<VgxmBuffer, vgxm_buffer_destroy>;
using Texture         = Handle<VgxmTexture, vgxm_texture_destroy>;
using Target          = Handle<VgxmTarget, vgxm_target_destroy>;
using Shader          = Handle<VgxmShader, vgxm_shader_destroy>;
using Bank            = Handle<VgxmBank, vgxm_bank_destroy>;
using Pipeline        = Handle<VgxmPipeline, vgxm_pipeline_destroy>;
using QueryPool       = Handle<VgxmQueryPool, vgxm_query_pool_destroy>;
using DeferredContext = Handle<VgxmDeferredContext, vgxm_deferred_destroy>;

class Context {
public:
    Context() noexcept = default;
    ~Context() noexcept { shutdown(); }

    Context(const Context &) = delete;
    Context &operator=(const Context &) = delete;

    Context(Context &&other) noexcept : active_(std::exchange(other.active_, false)) {}
    Context &operator=(Context &&other) noexcept {
        if (this != &other) {
            shutdown();
            active_ = std::exchange(other.active_, false);
        }
        return *this;
    }

    static VgxmDesc defaultDesc() noexcept {
        VgxmDesc d;
        vgxm_desc_defaults(&d);
        return d;
    }

    VgxmResult init(const VgxmDesc *desc = nullptr) noexcept {
        VgxmResult rc = vgxm_init(desc);
        if (rc == VGXM_OK) active_ = true;
        return rc;
    }

    void shutdown() noexcept {
        if (active_) {
            vgxm_shutdown();
            active_ = false;
        }
    }

    explicit operator bool() const noexcept { return active_; }

private:
    bool active_ = false;
};

class FrameScope {
public:
    FrameScope() noexcept : ok_(vgxm_begin_frame() == VGXM_OK) {}
    ~FrameScope() noexcept {
        if (ok_) vgxm_end_frame();
    }
    FrameScope(const FrameScope &) = delete;
    FrameScope &operator=(const FrameScope &) = delete;
    explicit operator bool() const noexcept { return ok_; }

private:
    bool ok_;
};

class PassScope {
public:
    explicit PassScope(VgxmTarget *target = nullptr, const VgxmClear *clear = nullptr) noexcept
        : ok_(vgxm_begin_pass(target, clear) == VGXM_OK) {}
    explicit PassScope(const Target &target, const VgxmClear *clear = nullptr) noexcept
        : ok_(vgxm_begin_pass(target.get(), clear) == VGXM_OK) {}
    ~PassScope() noexcept {
        if (ok_) vgxm_end_pass();
    }
    PassScope(const PassScope &) = delete;
    PassScope &operator=(const PassScope &) = delete;
    explicit operator bool() const noexcept { return ok_; }

private:
    bool ok_;
};

class Batch2DScope {
public:
    Batch2DScope() noexcept { vgxm_2d_begin(); }
    ~Batch2DScope() noexcept { vgxm_2d_end(); }
    Batch2DScope(const Batch2DScope &) = delete;
    Batch2DScope &operator=(const Batch2DScope &) = delete;
};

inline Buffer makeBuffer(const VgxmBufferDesc &desc) noexcept { return Buffer(vgxm_buffer_create(&desc)); }
inline Texture makeTexture(const VgxmTextureDesc &desc) noexcept { return Texture(vgxm_texture_create(&desc)); }
inline Texture makeCubeTexture(const VgxmCubeTextureDesc &desc) noexcept { return Texture(vgxm_texture_create_cube(&desc)); }
inline Target makeTarget(const VgxmTargetDesc &desc) noexcept { return Target(vgxm_target_create(&desc)); }
inline Bank openStarterBank() noexcept { return Bank(vgxm_starter_bank_open()); }
inline Bank loadBank(const char *path) noexcept { return Bank(vgxm_bank_load_file(path)); }
inline Shader getShader(const Bank &bank, const char *name, VgxmShaderStage stage) noexcept {
    return Shader(vgxm_bank_get_shader(bank.get(), name, stage));
}
inline Pipeline makePipeline(const VgxmPipelineDesc &desc) noexcept { return Pipeline(vgxm_pipeline_create(&desc)); }
inline QueryPool makeQueryPool(uint32_t count) noexcept { return QueryPool(vgxm_query_pool_create(count)); }
inline DeferredContext makeDeferredContext(const VgxmDeferredDesc *desc = nullptr) noexcept {
    return DeferredContext(vgxm_deferred_create(desc));
}

} // namespace vgxm

#endif /* VITAGXM_HPP */
