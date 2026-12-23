#pragma once
// Единая точка подключения Windows и C++/WinRT для движка.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <unknwn.h>

#include <winrt/base.h>

#include <utility>

#include "../../core/base/error.h"
#include "../../core/geometry/geometry.h"

namespace sk {

inline RectI toRect(const RECT& r) { return RectI::fromEdges(r.left, r.top, r.right, r.bottom); }
inline RECT toRECT(const RectI& r) { return RECT{r.x, r.y, r.right(), r.bottom()}; }

inline Error hrError(ErrorCode code, HRESULT hr) { return Error{code, static_cast<std::int32_t>(hr)}; }
inline Error lastError(ErrorCode code) { return Error{code, static_cast<std::int32_t>(::GetLastError())}; }

// Владение дескрипторами. Traits: static invalid(), static close(h).
template <class Traits>
class Unique {
public:
    using Handle = typename Traits::Handle;
    Unique() = default;
    explicit Unique(Handle h) : h_(h) {}
    Unique(Unique&& other) noexcept : h_(std::exchange(other.h_, Traits::invalid())) {}
    Unique& operator=(Unique&& other) noexcept {
        if (this != &other) reset(std::exchange(other.h_, Traits::invalid()));
        return *this;
    }
    Unique(const Unique&) = delete;
    Unique& operator=(const Unique&) = delete;
    ~Unique() { reset(); }

    Handle get() const { return h_; }
    explicit operator bool() const { return h_ != Traits::invalid(); }
    void reset(Handle h = Traits::invalid()) {
        if (h_ != Traits::invalid()) Traits::close(h_);
        h_ = h;
    }
    Handle release() { return std::exchange(h_, Traits::invalid()); }

private:
    Handle h_ = Traits::invalid();
};

struct EventTraits {
    using Handle = HANDLE;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::CloseHandle(h); }
};
struct FileTraits {
    using Handle = HANDLE;
    static Handle invalid() { return INVALID_HANDLE_VALUE; }
    static void close(Handle h) { ::CloseHandle(h); }
};
using UniqueEvent = Unique<EventTraits>;
using UniqueFile = Unique<FileTraits>;

inline UniqueEvent makeEvent(bool manualReset = false) {
    return UniqueEvent(::CreateEventW(nullptr, manualReset, FALSE, nullptr));
}

// COM для рабочего потока. MTA: объекты движка не привязаны к потоку интерфейса.
class ComScope {
public:
    ComScope() : ok_(SUCCEEDED(::CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
    ~ComScope() { if (ok_) ::CoUninitialize(); }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
private:
    bool ok_;
};

}  // namespace sk
