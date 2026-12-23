#pragma once
#include "graphics_device.h"

namespace sk {

// Эксклюзивный доступ к immediate context и Direct2D. Замок один и тот же, что берёт сам Direct2D,
// поэтому порядок «Direct2D, затем Direct3D» соблюдается и взаимной блокировки с ним нет.
class GpuLock {
public:
    explicit GpuLock(const GraphicsDevice& device) : lock_(device.d2dFactory.try_as<ID2D1Multithread>()) {
        if (lock_) lock_->Enter();
    }
    ~GpuLock() {
        if (lock_) lock_->Leave();
    }
    GpuLock(const GpuLock&) = delete;
    GpuLock& operator=(const GpuLock&) = delete;

private:
    winrt::com_ptr<ID2D1Multithread> lock_;
};

}  // namespace sk
