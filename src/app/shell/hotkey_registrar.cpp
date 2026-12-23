#include "hotkey_registrar.h"

namespace sk {

void HotkeyRegistrar::apply(const HotkeyMap& map) {
    release();
    map_ = map;
    if (!suspended_) acquire();
}

void HotkeyRegistrar::suspend(bool suspended) {
    if (suspended_ == suspended) return;
    suspended_ = suspended;
    if (suspended_) release();
    else acquire();
}

void HotkeyRegistrar::acquire() {
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        const Hotkey& key = map_[i];
        busy_[i] = false;
        if (!key.enabled || key.empty()) continue;
        // MOD_NOREPEAT: удержание клавиши не повторяет команду.
        held_[i] = RegisterHotKey(host_, static_cast<int>(i) + 1, key.modifiers | MOD_NOREPEAT, key.key) != FALSE;
        busy_[i] = !held_[i];
    }
}

void HotkeyRegistrar::release() {
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        if (held_[i]) UnregisterHotKey(host_, static_cast<int>(i) + 1);
        held_[i] = false;
    }
}

}  // namespace sk
