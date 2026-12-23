#pragma once
#include <array>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "../../core/base/time.h"
#include "../../core/settings/hotkeys.h"
#include "../platform/win.h"

namespace sk {

// Что слушать. keys — только разрешённые сочетания.
struct HookConfig {
    bool mouse = false;
    std::vector<ShortcutHint> keys;

    bool idle() const { return !mouse && keys.empty(); }
    bool same(const HookConfig& other) const;
};

struct HookEvent {
    const std::wstring* shortcut = nullptr;  // nullptr — клик мыши
    POINT point{};
    bool right = false;
    Ticks at = 0;
};

// Низкоуровневые хуки в своём потоке с циклом сообщений. Обработчик вызывается в этом потоке,
// но уже после возврата из хука. Прочие нажатия не запоминаются нигде.
class HookThread {
public:
    using Handler = std::function<void(const HookEvent&)>;

    HookThread(HookConfig config, Handler handler);  // бросает std::system_error, если поток не создан
    ~HookThread();
    HookThread(const HookThread&) = delete;
    HookThread& operator=(const HookThread&) = delete;

    const HookConfig& config() const { return config_; }

private:
    void run();

    const HookConfig config_;
    const Handler handler_;
    UniqueEvent stop_;
    std::thread thread_;
};

}  // namespace sk
