#include "source_frame.h"

#include <dwmapi.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <new>

#include "../../engine/capture/capture_target.h"
#include "../../engine/platform/window_list.h"
#include "../model/app_controller.h"
#include "plain_window.h"

namespace sk {
namespace {

constexpr UINT kCoalesce = 15;
constexpr UINT kBlendStep = 15;
constexpr ULONGLONG kBlend = 200;
constexpr int kLine = 2, kRecordingLine = 3, kCornerExtra = 2, kArm = 22;  // логические пиксели
constexpr int kContrastLine = 6;  // в контрастной теме цвет рамки один, запись отличает толщина

SourceHighlight* g_frame = nullptr;  // обработчики Windows без своих данных; только поток интерфейса

// Рамка лежит на чужом содержимом, а не на панели, поэтому красный и янтарный в обеих темах одни: коралловый и
// светло-жёлтый из тёмной темы на белой странице терялись бы. Красная она уже с отсчёта: видно, что будет записано.
COLORREF frameColor(const AppState& state) {
    if (state.highContrast) return ::GetSysColor(COLOR_HIGHLIGHT);
    switch (state.mode) {
    case PanelMode::Countdown:
    case PanelMode::Recording: return RGB(0xE0, 0x2F, 0x2F);
    case PanelMode::Paused:
    case PanelMode::Attention: return RGB(0x8B, 0x51, 0x00);
    case PanelMode::Ready:
    case PanelMode::Saving: break;
    }
    return state.darkTheme ? RGB(0x92, 0xE2, 0xC5) : RGB(0x15, 0x73, 0x62);
}

bool topmost(HWND window) { return (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

void order(HWND window, HWND after) {
    ::SetWindowPos(window, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

// Окно на другом виртуальном столе или спрятано системой.
bool cloaked(HWND window) {
    DWORD value = 0;
    return SUCCEEDED(::DwmGetWindowAttribute(window, DWMWA_CLOAKED, &value, sizeof(value))) && value != 0;
}

struct Screens {
    RECT monitor{}, work{};  // объединение мониторов, которые пересекает окно
};

BOOL CALLBACK addScreen(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    auto& screens = *reinterpret_cast<Screens*>(data);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (::GetMonitorInfoW(monitor, &info)) {
        ::UnionRect(&screens.monitor, &screens.monitor, &info.rcMonitor);
        ::UnionRect(&screens.work, &screens.work, &info.rcWork);
    }
    return TRUE;
}

}  // namespace

std::unique_ptr<SourceHighlight> SourceHighlight::create() {
    std::unique_ptr<SourceHighlight> frame(new SourceHighlight);
    SourceHighlight* self = frame.get();
    for (Strip& strip : frame->strips_) {
        strip.window = PlainWindow::create({}, [self](HDC dc, SizeI size) {
            const RECT all{0, 0, size.w, size.h};
            ::SetDCBrushColor(dc, self->color_);
            ::FillRect(dc, &all, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
        });
        if (!strip.window) return nullptr;
    }
    g_frame = self;
    // Подписка зовёт слушателя сразу; само обновление идёт из цикла сообщений, когда окна программы готовы.
    frame->token_ = app().subscribe([self](AppChange change) {
        if (has(change, AppChange::Source | AppChange::Mode | AppChange::Settings | AppChange::Panel |
                            AppChange::Theme | AppChange::Display))
            self->schedule();
    });
    return frame;
}

SourceHighlight::~SourceHighlight() {
    if (g_frame != this) return;  // окна создались не все: ни подписки, ни таймеров нет
    g_frame = nullptr;
    app().unsubscribe(token_);
    if (pending_) ::KillTimer(nullptr, pending_);
    unfollow();
    hideAll();
}

void SourceHighlight::suspend(bool on) {
    if (suspended_ == on) return;
    suspended_ = on;
    if (!on) return schedule();
    unfollow();
    hideAll();
}

void SourceHighlight::schedule() {
    if (!pending_) pending_ = ::SetTimer(nullptr, 0, kCoalesce, &SourceHighlight::onUpdate);
}

void CALLBACK SourceHighlight::onUpdate(HWND, UINT, UINT_PTR id, DWORD) {
    ::KillTimer(nullptr, id);
    if (!g_frame || g_frame->pending_ != id) return;
    g_frame->pending_ = 0;
    // Исключение не должно пройти через код Windows.
    try {
        g_frame->update();
    } catch (const winrt::hresult_error&) {
    } catch (const std::bad_alloc&) {
    }
}

void SourceHighlight::update() {
    const AppState& state = app().state();
    // До записи рамка нужна, пока пользователь смотрит на панель; в записи — всегда.
    const bool wanted = !suspended_ && app().settings().general.sourceFrame && state.source &&
                        state.mode != PanelMode::Saving &&
                        (state.mode != PanelMode::Ready || (state.panelVisible && !state.compact));
    if (!wanted) {
        unfollow();
        return hideAll();
    }
    const CaptureTarget& target = state.source->target;
    const HWND window = target.kind == TargetKind::Window ? target.window : nullptr;
    follow(window, target.processId);
    const TargetState found = inspectTarget(target);
    if (found.status != TargetStatus::Ready || (window && cloaked(window))) return hideAll();

    const RECT source = toRECT(found.desktop);
    const HMONITOR monitor = ::MonitorFromRect(&source, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!::GetMonitorInfoW(monitor, &info)) return hideAll();
    RectI bounds = toRect(info.rcMonitor);
    if (window) {
        Screens screens;
        ::EnumDisplayMonitors(nullptr, &source, addScreen, reinterpret_cast<LPARAM>(&screens));
        if (!::IsRectEmpty(&screens.monitor))
            bounds = windowFrameBounds(found.desktop, toRect(screens.monitor), toRect(screens.work));
    }
    UINT dpiX = 96, dpiY = 96;
    if (FAILED(::GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) || dpiX == 0) dpiX = 96;
    const int line = state.mode != PanelMode::Recording ? kLine : state.highContrast ? kContrastLine : kRecordingLine;
    const FrameMetrics metrics{toPhysical(line, dpiX), toPhysical(line + kCornerExtra, dpiX), toPhysical(kArm, dpiX)};
    const FrameStrips look = frameStrips(found.desktop, bounds, metrics, target.kind == TargetKind::Monitor);

    setColor(frameColor(state), state.reducedMotion);
    // Без исключения из захвата полоса поверх источника попала бы в ролик.
    const bool session = state.mode != PanelMode::Ready;
    for (std::size_t i = 0; i < strips_.size(); ++i) {
        Strip& strip = strips_[i];
        if (look[i].window.empty() || (session && look[i].overlaps && !strip.window->hidden())) {
            strip.window->hide();
            continue;
        }
        stack(strip, look[i].window, window);
        shape(strip, look[i]);
        if (!strip.window->visible()) {
            strip.window->show();
            strip.window->invalidate();
        }
    }
}

void SourceHighlight::hideAll() {
    for (Strip& strip : strips_) {
        if (strip.window) strip.window->hide();
    }
    if (blend_) ::KillTimer(nullptr, blend_);
    blend_ = 0;
    goal_ = CLR_INVALID;  // при следующем показе цвет ставится сразу
}

// Порядок окон. Экран и область: рамка поверх всех, но под панелью программы (её меню выше панели).
// Окно: рамка стоит сразу над ним, чтобы не висеть поверх окон, которые его закрывают. Если источник сам
// поверх всех, такой же становится и рамка. Если он верхний среди обычных окон (над ним только «поверх всех»
// или никого), рамка поднимается на верх обычных: вставка под окно из другой группы сделала бы её «поверх
// всех», а простой HWND_TOP фоновому процессу Windows может не дать — поэтому через HWND_TOPMOST и обратно.
void SourceHighlight::stack(Strip& strip, const RectI& bounds, HWND target) {
    const HWND hwnd = strip.window->hwnd();
    if (!target) {
        const HWND panel = app().windows().panelHandle();
        const bool under = panel && ::IsWindowVisible(panel) && topmost(panel);
        if (!topmost(hwnd)) order(hwnd, HWND_TOPMOST);
        strip.window->place(bounds, under ? panel : HWND_TOPMOST);
        return;
    }
    const bool top = topmost(target);
    if (topmost(hwnd) == top && directlyAbove(hwnd, target)) return strip.window->move(bounds);
    HWND above = ::GetWindow(target, GW_HWNDPREV);
    while (above && own(above)) above = ::GetWindow(above, GW_HWNDPREV);
    if (!above || (!top && topmost(above))) {
        order(hwnd, HWND_TOPMOST);
        if (!top) order(hwnd, HWND_NOTOPMOST);
        strip.window->move(bounds);
        return;
    }
    if (topmost(hwnd) != top) order(hwnd, top ? HWND_TOPMOST : HWND_NOTOPMOST);
    strip.window->place(bounds, above);
}

bool SourceHighlight::own(HWND window) const {
    return std::any_of(strips_.begin(), strips_.end(),
                       [window](const Strip& strip) { return strip.window->hwnd() == window; });
}

bool SourceHighlight::directlyAbove(HWND strip, HWND target) const {
    HWND below = ::GetWindow(strip, GW_HWNDNEXT);
    while (below && own(below)) below = ::GetWindow(below, GW_HWNDNEXT);
    return below == target;
}

void SourceHighlight::shape(Strip& strip, const FrameStrip& look) {
    const SizeI size = look.window.size();
    if (strip.size == size && strip.parts == look.parts) return;
    const HRGN region = ::CreateRectRgn(0, 0, 0, 0);
    if (!region) return;
    for (const RectI& part : look.parts) {
        if (part.empty()) continue;
        if (const HRGN piece = ::CreateRectRgn(part.x, part.y, part.right(), part.bottom())) {
            ::CombineRgn(region, region, piece, RGN_OR);
            ::DeleteObject(piece);
        }
    }
    // Принятым регионом владеет Windows.
    if (!::SetWindowRgn(strip.window->hwnd(), region, TRUE)) {
        ::DeleteObject(region);
        return;
    }
    strip.size = size;
    strip.parts = look.parts;
    strip.window->invalidate();
}

void SourceHighlight::setColor(COLORREF color, bool instant) {
    if (color == goal_) return;
    const bool first = goal_ == CLR_INVALID;
    goal_ = color;
    from_ = color_;
    blendStart_ = ::GetTickCount64();
    if (!instant && !first && !blend_) blend_ = ::SetTimer(nullptr, 0, kBlendStep, &SourceHighlight::onBlend);
    if (instant || first || !blend_) {
        if (blend_) ::KillTimer(nullptr, blend_);
        blend_ = 0;
        color_ = color;
        for (Strip& strip : strips_) strip.window->invalidate();
    }
}

void SourceHighlight::blendStep() {
    const ULONGLONG passed = std::min(::GetTickCount64() - blendStart_, kBlend);
    const auto mix = [passed](int a, int b) {
        return static_cast<BYTE>(a + (b - a) * static_cast<int>(passed) / static_cast<int>(kBlend));
    };
    color_ = RGB(mix(GetRValue(from_), GetRValue(goal_)), mix(GetGValue(from_), GetGValue(goal_)),
                 mix(GetBValue(from_), GetBValue(goal_)));
    for (Strip& strip : strips_) strip.window->invalidate();
    if (passed < kBlend) return;
    ::KillTimer(nullptr, blend_);
    blend_ = 0;
}

void CALLBACK SourceHighlight::onBlend(HWND, UINT, UINT_PTR id, DWORD) {
    if (g_frame && g_frame->blend_ == id) g_frame->blendStep();
    else ::KillTimer(nullptr, id);
}

// Окно-источник отслеживается по событиям Windows, без опроса.
void SourceHighlight::follow(HWND window, DWORD process) {
    if (window && !::IsWindow(window)) window = nullptr;
    if (window == followed_) return;
    unfollow();
    if (!window) return;
    followed_ = window;
    const auto add = [this](DWORD first, DWORD last, DWORD pid) {
        const HWINEVENTHOOK hook = ::SetWinEventHook(first, last, nullptr, &SourceHighlight::onWinEvent, pid, 0,
                                                     WINEVENT_OUTOFCONTEXT);
        if (hook) hooks_.push_back(hook);
    };
    add(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, 0);  // порядок окон меняет чужая активация
    add(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, process);
    add(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, process);  // между ними EVENT_OBJECT_SHOW
    add(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, process);
    add(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED, process);  // другой виртуальный стол
}

void SourceHighlight::unfollow() {
    for (const HWINEVENTHOOK hook : hooks_) ::UnhookWinEvent(hook);
    hooks_.clear();
    followed_ = nullptr;
}

void CALLBACK SourceHighlight::onWinEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD,
                                      DWORD) {
    if (!g_frame) return;
    if (event != EVENT_SYSTEM_FOREGROUND &&
        (window != g_frame->followed_ || object != OBJID_WINDOW || child != CHILDID_SELF))
        return;
    g_frame->schedule();
}

}  // namespace sk
