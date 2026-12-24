// Выделение области: по окну на каждый монитор, рамка только на одном из них.
#include "../../engine/platform/win.h"

#include "region_session.h"

#include <algorithm>
#include <utility>

#include "../model/app_controller.h"

namespace sk {

std::unique_ptr<RegionOverlay> RegionOverlay::create() { return std::make_unique<RegionSession>(); }

RegionSession::~RegionSession() {
    ++generation_;  // сообщения от разрушаемых окон больше не разбираются
    screens_.clear();
}

void RegionSession::add(MonitorInfo monitor, Image frozen) {
    RegionScreen screen;
    screen.monitor = std::move(monitor);
    screen.frozen = std::move(frozen);
    screen.selection = RegionSelection(screen.size());
    screens_.push_back(std::move(screen));
}

void RegionSession::pick(std::vector<FrozenMonitor> frozen, std::optional<Choice> last,
                         std::function<void(std::optional<Choice>)> done) {
    finish(std::nullopt);  // прежнее выделение, если было открыто, отменяется
    numbers_.hide();
    last_ = std::move(last);
    done_ = std::move(done);
    entry_.reset();
    hover_.reset();
    pressed_.reset();
    edgeHint_ = false;
    pointerScreen_ = -1;
    active_ = 0;
    if (frozen.empty()) {
        for (MonitorInfo& monitor : enumerateMonitors()) add(std::move(monitor), {});
    } else {
        for (FrozenMonitor& one : frozen) add(std::move(one.monitor), std::move(one.image));
    }

    POINT cursor{};
    ::GetCursorPos(&cursor);
    const int generation = generation_;
    for (int i = 0; i < static_cast<int>(screens_.size()); ++i) {
        RegionScreen& screen = screens_[static_cast<std::size_t>(i)];
        const RectI& bounds = screen.monitor.bounds;
        OverlayWindow::Options options;
        options.exStyle = WS_EX_TOPMOST;
        options.title = L"Выделение области";
        options.bounds = bounds;
        screen.window = OverlayWindow::create(
            options,
            [this, i, generation](UINT m, WPARAM w, LPARAM l) -> std::optional<LRESULT> {
                return generation == generation_ ? message(i, m, w, l) : std::nullopt;
            },
            [this, i, generation](const OverlayFrame& frame) {
                if (generation == generation_) paint(i, frame);
            });
        if (bounds.contains(PointI{cursor.x, cursor.y})) {
            active_ = pointerScreen_ = i;
            pointer_ = {static_cast<float>(cursor.x - bounds.x), static_cast<float>(cursor.y - bounds.y)};
        }
    }
    // Без устройства отрисовки окна остались бы невидимой преградой на весь экран.
    const bool complete = overlayDevice() && !screens_.empty() &&
                          std::all_of(screens_.begin(), screens_.end(),
                                      [](const RegionScreen& s) { return s.window != nullptr; });
    if (!complete) {
        finish(std::nullopt);
        return;
    }
    for (RegionScreen& screen : screens_) {
        ::SetWindowPos(screen.window->hwnd(), HWND_TOPMOST, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        screen.window->invalidate();
    }
    const HWND front = screens_[static_cast<std::size_t>(active_)].window->hwnd();
    ::SetForegroundWindow(front);
    ::SetFocus(front);
    refresh();
}

bool RegionSession::lastFits(const RegionScreen& screen) const {
    if (!last_ || last_->monitorDevice != screen.monitor.device || last_->region.empty()) return false;
    return RectI{0, 0, screen.size().w, screen.size().h}.contains(last_->region);
}

RegionBarModel RegionSession::model(const RegionScreen& screen) const {
    RegionBarModel model;
    model.rect = screen.selection.rect();
    model.work = screen.monitor.work.offset(-screen.monitor.bounds.x, -screen.monitor.bounds.y);
    model.screen = screen.size();
    model.scale = screen.scale();
    model.aspect = screen.selection.aspect();
    model.entry = entry_;
    model.hover = hover_;
    model.hasLast = std::any_of(screens_.begin(), screens_.end(),
                                [this](const RegionScreen& s) { return lastFits(s); });
    model.canConfirm = screen.selection.canConfirm();
    return model;
}

std::optional<RegionItem> RegionSession::itemAt(const RegionScreen& screen, PointF at) const {
    const auto device = overlayDevice();
    if (!device) return std::nullopt;
    try {
        return regionItemAt(layoutRegionBar(*device->dwrite, model(screen)), at);
    } catch (const winrt::hresult_error&) {
        return std::nullopt;
    }
}

void RegionSession::confirm() {
    const RegionScreen& screen = screens_[static_cast<std::size_t>(active_)];
    if (!screen.selection.canConfirm()) return;  // пустое выделение не подтверждается
    finish(Choice{screen.monitor.device, *screen.selection.rect()});
}

// Заголовок активного окна — то, что читает экранный диктор: размер, пропорции, фокус и подсказка.
void RegionSession::refresh() {
    for (int i = 0; i < static_cast<int>(screens_.size()); ++i) {
        RegionScreen& screen = screens_[static_cast<std::size_t>(i)];
        std::wstring title = L"Выделение области · Экран " + std::to_wstring(screen.monitor.number);
        if (i == active_) {
            if (const auto& r = screen.selection.rect())
                title += L" · " + std::to_wstring(r->w) + L" × " + std::to_wstring(r->h);
            if (screen.selection.aspect() != RegionAspect::Free) {
                const RegionAspect aspect = screen.selection.aspect();
                title += aspect == RegionAspect::Wide16x9      ? L" · 16∶9"
                         : aspect == RegionAspect::Classic4x3 ? L" · 4∶3"
                                                               : L" · 1∶1";
            }
            if (entry_.focus) title += L" · " + regionItemName(*entry_.focus);
            if (entry_.field() && !entry_.typed.empty()) title += L": " + entry_.typed;
            if (edgeHint_) title += std::wstring(L" · ") + kOneMonitorHint;
            else if (screens_.size() > 1 && !screen.selection.rect()) title += L" · Page Down — другой экран";
        }
        screen.window->setTitle(title);
        if (i == active_) screen.window->invalidate();  // остальные мониторы не меняются
    }
}

void RegionSession::paint(int index, const OverlayFrame& frame) {
    RegionScreen& screen = screens_[static_cast<std::size_t>(index)];
    if (!screen.frozen.empty() && screen.bitmapOwner.get() != &frame.context) {
        const auto properties = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
        screen.bitmap = nullptr;
        winrt::check_hresult(frame.context.CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(screen.frozen.size.w), static_cast<UINT32>(screen.frozen.size.h)),
            screen.frozen.bgra.data(), static_cast<UINT32>(screen.frozen.stride()), &properties,
            screen.bitmap.put()));
        screen.bitmapOwner.copy_from(&frame.context);
    }
    const AppState& state = app().state();
    RegionPicture picture;
    picture.frozen = screen.bitmap.get();
    picture.rect = screen.selection.rect();
    picture.scale = screen.scale();
    picture.colors = overlayColors(state.darkTheme, state.highContrast);
    RegionBarModel bar;
    if (index == active_) {
        bar = model(screen);
        picture.bar = &bar;
        picture.edgeHint = edgeHint_;
    }
    if (!picture.rect && pointerScreen_ == index && !hover_) picture.crosshair = pointer_;
    paintRegion(frame.context, *frame.device.dwrite, frame.size, picture);
}

void RegionSession::finish(std::optional<Choice> choice) {
    if (!done_) return;
    ++generation_;
    auto done = std::exchange(done_, nullptr);
    // Окна прячутся сразу, а разрушаются позже: вызов мог прийти из процедуры одного из них.
    auto closing = std::make_shared<std::vector<RegionScreen>>(std::move(screens_));
    screens_.clear();
    for (RegionScreen& screen : *closing)
        if (screen.window) ::ShowWindow(screen.window->hwnd(), SW_HIDE);
    app().post([closing, done = std::move(done), choice = std::move(choice)] {
        closing->clear();  // стоп-кадры освобождаются до продолжения
        done(choice);
    });
}

}  // namespace sk
