// Положение указателя, клики и разрешённые сочетания относительно источника записи.
#include "pointer_tracker.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <new>
#include <system_error>

#include "../platform/journal.h"
#include "../platform/window_list.h"
#include "cursor_image.h"
#include "cursor_scheme.h"
#include "pointer_hooks.h"

namespace sk {
namespace {

constexpr Ticks kRingTime = 350 * kTicksPerMs;
constexpr Ticks kHintTime = 1500 * kTicksPerMs;
constexpr Ticks kHintFade = 300 * kTicksPerMs;
constexpr std::size_t kMaxClicks = 16;
constexpr std::size_t kMaxCursors = 32;
constexpr Ticks kSchemeTime = 300 * kTicksPerMs;  // как часто перечитывать размер указателя
constexpr int kPlainBase = 32;                    // «Размер указателя» 1 в параметрах Windows

struct Click {
    POINT point{};
    bool right = false;
    Ticks at = 0;
};

bool ownProcess(HWND window) {
    DWORD processId = 0;
    ::GetWindowThreadProcessId(window, &processId);
    return processId == ::GetCurrentProcessId();
}

// Точка адресована источнику: для окна — ему самому, иначе не служебному окну программы.
bool pointBelongs(const CaptureTarget& target, POINT point) {
    if (target.kind == TargetKind::Window) return pointHitsWindow(point, target.window);
    const HWND hit = ::WindowFromPoint(point);
    const HWND root = hit ? ::GetAncestor(hit, GA_ROOT) : nullptr;
    return !root || !ownProcess(root);
}

// Ввод идёт в источник. Служебные окна программы не в счёт.
bool keyboardBelongs(const CaptureTarget& target) {
    const HWND foreground = ::GetForegroundWindow();
    const HWND root = foreground ? ::GetAncestor(foreground, GA_ROOT) : nullptr;
    return root && !ownProcess(root) && windowFeedsTarget(target, root);
}

HookConfig wantedHooks(const PointerSettings& settings) {
    HookConfig config;
    config.mouse = settings.clicks;
    if (!settings.shortcuts) return config;
    for (const ShortcutHint& hint : knownShortcutHints()) {
        const auto& allowed = settings.allowedShortcuts;
        if (std::find(allowed.begin(), allowed.end(), hint.id) != allowed.end()) config.keys.push_back(hint);
    }
    return config;
}

class Tracker final : public PointerTracker {
public:
    ~Tracker() override { stop(); }

    void setTarget(const CaptureTarget& target) override {
        const std::lock_guard lock(mutex_);
        target_ = target;
        forget();
    }

    void setOptions(const PointerSettings& settings) override {
        const std::lock_guard control(control_);
        {
            const std::lock_guard lock(mutex_);
            settings_ = settings;
            if (!settings.clicks) clicks_.clear();
            if (!settings.shortcuts) hint_.clear();
        }
        applyHooks();
    }

    void setSuppressed(bool suppressed) override {
        const std::lock_guard lock(mutex_);
        suppressed_ = suppressed;
        if (suppressed) forget();
    }

    void start() override {
        const std::lock_guard control(control_);
        running_ = true;
        applyHooks();
    }

    void stop() override {
        const std::lock_guard control(control_);
        running_ = false;
        applyHooks();
        const std::lock_guard lock(mutex_);
        forget();
    }

    PointerState sample(const RectI& desktop, Ticks at) override {
        PointerState state;
        try {
            CaptureTarget target;
            {
                const std::lock_guard lock(mutex_);
                target = target_;
                collect(state, desktop, at);
            }
            // Проверка окна под указателем идёт без замка: она может обращаться к чужому потоку.
            CURSORINFO info{};
            info.cbSize = sizeof(info);
            if (!::GetCursorInfo(&info) || (info.flags & CURSOR_SHOWING) == 0) return state;
            const POINT screen = info.ptScreenPos;
            if (!desktop.contains(PointI{screen.x, screen.y}) || !pointBelongs(target, screen)) return state;
            state.inside = true;
            state.at = {static_cast<float>(screen.x - desktop.x), static_cast<float>(screen.y - desktop.y)};
            const std::lock_guard lock(mutex_);
            refreshScheme(at, ::MonitorFromPoint(info.ptScreenPos, MONITOR_DEFAULTTONEAREST));
            state.image = cursorImage(info.hCursor);
        } catch (const std::bad_alloc&) {
            journal("pointer.sample.memory");
            return {};
        }
        return state;
    }

private:
    void forget() {
        clicks_.clear();
        hint_.clear();
    }

    void collect(PointerState& state, const RectI& desktop, Ticks at) {
        std::erase_if(clicks_, [at](const Click& c) { return at - c.at >= kRingTime; });
        if (suppressed_) return;
        for (const Click& click : clicks_) {
            if (!desktop.contains(PointI{click.point.x, click.point.y})) continue;
            ClickRing ring;
            ring.at = {static_cast<float>(click.point.x - desktop.x), static_cast<float>(click.point.y - desktop.y)};
            ring.right = click.right;
            ring.progress = std::max(0.0f, static_cast<float>(at - click.at) / static_cast<float>(kRingTime));
            state.rings.push_back(ring);
        }
        const Ticks left = hintAt_ + kHintTime - at;
        if (!hint_.empty() && left > 0) {
            state.hint = hint_;
            state.hintOpacity = std::min(1.0f, static_cast<float>(left) / static_cast<float>(kHintFade));
        }
    }

    // Размер, цвет и схему указателя меняют и посреди записи, а дескриптор системного курсора остаётся прежним.
    // Масштаб Windows берёт у того экрана, над которым указатель стоит.
    void refreshScheme(Ticks at, HMONITOR monitor) {
        if (schemeAt_ != 0 && at - schemeAt_ < kSchemeTime && monitor == monitor_) return;
        schemeAt_ = at;
        monitor_ = monitor;
        const CursorSettings fresh = cursorSettings();
        UINT dpi = USER_DEFAULT_SCREEN_DPI, same = dpi;
        if (FAILED(::GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpi, &same))) dpi = USER_DEFAULT_SCREEN_DPI;
        const int width = ::GetSystemMetricsForDpi(SM_CXCURSOR, dpi) * fresh.base / kPlainBase;
        if (fresh == scheme_ && width == systemWidth_) return;
        scheme_ = fresh;
        systemWidth_ = width;
        cursors_.clear();
    }

    std::shared_ptr<const CursorImage> cursorImage(HCURSOR cursor) {
        if (!cursor) return nullptr;
        const auto found = cursors_.find(cursor);
        if (found != cursors_.end()) return found->second;
        if (cursors_.size() >= kMaxCursors) cursors_.clear();
        auto image = loadCursorImage(cursor, systemWidth_);
        if (image) cursors_.emplace(cursor, image);
        return image;
    }

    // Вызывать под control_ и без mutex_: остановка потока ждёт его обработчик, а тот берёт mutex_.
    void applyHooks() {
        HookConfig config;
        if (running_) {
            const std::lock_guard lock(mutex_);
            config = wantedHooks(settings_);
        }
        if (hooks_ && hooks_->config().same(config)) return;
        hooks_.reset();
        if (config.idle()) return;
        try {
            hooks_ = std::make_unique<HookThread>(std::move(config), [this](const HookEvent& e) { onEvent(e); });
        } catch (const std::system_error& error) {
            journalError("pointer.hook.thread", Error{ErrorCode::CaptureFailed, error.code().value()});
        }
    }

    void onEvent(const HookEvent& event) {
        CaptureTarget target;
        {
            const std::lock_guard lock(mutex_);
            if (suppressed_) return;
            target = target_;
        }
        const bool relevant = event.shortcut ? keyboardBelongs(target) : pointBelongs(target, event.point);
        if (!relevant) return;
        const std::lock_guard lock(mutex_);
        if (suppressed_) return;
        if (event.shortcut) {
            hint_ = *event.shortcut;
            hintAt_ = event.at;
            return;
        }
        if (clicks_.size() >= kMaxClicks) clicks_.erase(clicks_.begin());
        clicks_.push_back({event.point, event.right, event.at});
    }

    std::mutex control_;  // запуск и остановка хуков
    std::mutex mutex_;    // всё, что читают sample и обработчик хуков
    CaptureTarget target_;
    PointerSettings settings_;
    bool suppressed_ = false;
    bool running_ = false;  // под control_
    std::vector<Click> clicks_;
    std::wstring hint_;
    Ticks hintAt_ = 0;
    std::map<HCURSOR, std::shared_ptr<const CursorImage>> cursors_;
    CursorSettings scheme_;
    int systemWidth_ = 0;  // с какой шириной Windows показывает свои указатели на monitor_
    HMONITOR monitor_ = nullptr;
    Ticks schemeAt_ = 0;
    std::unique_ptr<HookThread> hooks_;  // последним: поток останавливается до разрушения остальных полей
};

}  // namespace

bool windowFeedsTarget(const CaptureTarget& target, HWND window) {
    if (!window || target.kind == TargetKind::None) return false;
    if (target.kind == TargetKind::Window) return window == target.window;
    if (target.kind == TargetKind::Region) {
        // Одного монитора мало: окно за пределами области в ролик не попадает, и его команды тоже.
        const TargetState region = inspectTarget(target);
        return region.status == TargetStatus::Ready && !intersect(windowFrame(window), region.desktop).empty();
    }
    const HMONITOR monitor = ::MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    return monitor && ::GetMonitorInfoW(monitor, &info) &&
           ::lstrcmpiW(info.szDevice, target.monitorDevice.c_str()) == 0;
}

std::unique_ptr<PointerTracker> PointerTracker::create() {
    try {
        return std::make_unique<Tracker>();
    } catch (const std::bad_alloc&) {
        journal("pointer.create.memory");
        return nullptr;
    }
}

PointerStyle pointerStyle(const PointerSettings& settings, unsigned dpi, bool reducedMotion) {
    PointerStyle style;
    style.scale = static_cast<float>(dpi ? dpi : 96u) / 96.0f;
    style.cursor = settings.showCursor;
    style.halo = settings.halo;
    // haloSize — диаметр в логических пикселях.
    style.haloRadius = static_cast<float>(std::clamp(settings.haloSize, 24, 120)) / 2.0f * style.scale;
    style.haloColor = settings.haloColor;
    style.haloOpacity = static_cast<float>(std::clamp(settings.haloOpacity, 10, 90)) / 100.0f;
    style.clicks = settings.clicks;
    style.hints = settings.shortcuts;
    style.reducedMotion = reducedMotion;
    return style;
}

}  // namespace sk
