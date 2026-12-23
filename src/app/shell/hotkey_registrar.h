#pragma once
#include <windows.h>

#include <array>

#include "../../core/settings/hotkeys.h"

namespace sk {

// Глобальные сочетания. Занятое другой программой сочетание помечается, остальные работают.
class HotkeyRegistrar {
public:
    explicit HotkeyRegistrar(HWND host) : host_(host) {}
    ~HotkeyRegistrar() { release(); }
    HotkeyRegistrar(const HotkeyRegistrar&) = delete;
    HotkeyRegistrar& operator=(const HotkeyRegistrar&) = delete;

    void apply(const HotkeyMap& map);
    void suspend(bool suspended);  // на время ввода нового сочетания в настройках
    bool busy(HotkeyCommand command) const { return busy_[static_cast<std::size_t>(command)]; }

private:
    void acquire();
    void release();

    HWND host_;
    HotkeyMap map_{};
    std::array<bool, kHotkeyCount> held_{};
    std::array<bool, kHotkeyCount> busy_{};
    bool suspended_ = false;
};

}  // namespace sk
