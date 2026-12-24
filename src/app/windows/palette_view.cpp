#include "pch.h"
#include "PaletteWindow.xaml.h"

#include <memory>

#include "../../engine/platform/monitors.h"
#include "../controls/ui_kit.h"
#include "../overlay/ink_controller.h"
#include "../overlay/ink_focus.h"
#include "../shell/floating_window.h"
#include "../shell/standard_window.h"
#include "panel_lifetime.h"
#include "views.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using winrt::Windows::System::VirtualKey;

constexpr SizeI kEstimate{620, 50};  // до первого измерения
constexpr int kGap = 8;              // до панели, логические пиксели
constexpr int kFollowMs = 100;       // перетаскивание панели не присылает уведомлений

class Palette final : public PaletteView {
public:
    Palette();
    ~Palette() override;

    void setVisible(bool visible) override;

private:
    void changed(AppChange change);
    void relayout();
    void key(Input::KeyRoutedEventArgs const& args);

    winrt::com_ptr<winrt::Shtrihkadr::implementation::PaletteWindow> page_;
    std::unique_ptr<FloatingWindow> host_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer follow_{nullptr};
    RectI panel_;
    bool visible_ = false;
    int token_ = 0;
    Lifetime life_;
};

Palette::Palette() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::PaletteWindow>();
    FloatingWindow::Options options;
    options.activateOnClick = false;  // щелчок по инструменту не отбирает клавиатуру у холста
    host_ = std::make_unique<FloatingWindow>(*page_, options);
    page_->Card().Shadow(Media::ThemeShadow());
    page_->Card().Translation({0, 0, 16});
    page_->wire(host_->hwnd());
    theme_ = std::make_unique<ThemeLink>(page_->Root(), life_.wrap([this] { page_->apply(); }));
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->Card().Loaded(life_.wrap([this](auto&&, auto&&) { relayout(); }));
    page_->Row().SizeChanged(life_.wrap([this](auto&&, auto&&) {
        app().post(life_.wrap([this] { relayout(); }));
    }));
    page_->Root().KeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) { key(args); }));
    host_->closeRequested = [] { app().ink().setTool(InkTool::Cursor); };
    // Отложенно: сообщение о новом DPI приходит изнутри перемещения окна.
    host_->dpiChanged = life_.wrap([this] { app().post(life_.wrap([this] { relayout(); })); });
    follow_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    follow_.Interval(std::chrono::milliseconds(kFollowMs));
    follow_.Tick(life_.wrap([this](auto&&, auto&&) {
        if (app().windows().panelRect() != panel_) relayout();
    }));
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

Palette::~Palette() {
    app().unsubscribe(token_);
    life_.end();
    follow_.Stop();
    host_->closeRequested = nullptr;
    host_->dpiChanged = nullptr;
    host_->hide();
}

void Palette::setVisible(bool visible) {
    const bool appearing = visible && !visible_;
    visible_ = visible;
    if (!visible) {
        follow_.Stop();
        host_->hide();
        return;
    }
    page_->apply();
    relayout();
    host_->show(false);
    follow_.Start();
    if (appearing) ui::slideIn(page_->Card());
}

void Palette::changed(AppChange change) {
    if (change == AppChange::Tick) return;
    const bool content = has(change, AppChange::Drawing) || has(change, AppChange::Settings) ||
                         has(change, AppChange::Theme);
    if (content) page_->apply();
    const bool moved = has(change, AppChange::Panel) || has(change, AppChange::Display) ||
                       has(change, AppChange::Mode);
    if (visible_ && (content || moved)) relayout();
}

void Palette::relayout() {
    if (!visible_) return;
    panel_ = app().windows().panelRect();
    const auto areas = monitorAreas(enumerateMonitors());
    PointI at{panel_.x + panel_.w / 2, panel_.y + panel_.h / 2};
    if (panel_.empty()) {
        POINT cursor{};
        GetCursorPos(&cursor);
        at = {cursor.x, cursor.y};
    }
    const MonitorArea* area = monitorAt(areas, at);
    if (!area) return;

    int fold = 0;
    SizeI logical;
    for (; fold <= 2; ++fold) {
        page_->arrange(fold);
        logical = host_->measure(page_->Card());
        if (toPhysical(logical.w, area->dpi) <= area->work.w) break;
    }
    if (logical.w <= 0 || logical.h <= 0) logical = kEstimate;
    const SizeI size{toPhysical(logical.w, area->dpi), toPhysical(logical.h, area->dpi)};
    RectI card;
    if (panel_.empty()) {
        card = defaultPanelRect(*area, logical);
    } else {
        const int gap = toPhysical(kGap, area->dpi);
        const int x = panel_.x + (panel_.w - size.w) / 2;
        // Над панелью, как на эскизе; если не помещается — где больше места.
        if (panel_.y - gap - size.h >= area->work.y)
            card = keepVisible(areas, {x, panel_.y - gap - size.h, size.w, size.h});
        else
            card = placeCard(*area, panel_, size, x, gap);
    }
    if (card == host_->card()) return;
    host_->place(card);
}

void Palette::key(Input::KeyRoutedEventArgs const& args) {
    const bool control = GetKeyState(VK_CONTROL) < 0;
    switch (args.Key()) {
    case VirtualKey::Escape: app().ink().setTool(InkTool::Cursor); break;
    case VirtualKey::F6: focusOwnWindow(kInkCanvasTitle); break;
    case VirtualKey::Z:
        if (!control) return;
        app().ink().undo();
        break;
    case VirtualKey::Y:
        if (!control) return;
        app().ink().redo();
        break;
    default: return;
    }
    args.Handled(true);
}

}  // namespace

std::unique_ptr<PaletteView> PaletteView::create() { return std::make_unique<Palette>(); }

}  // namespace sk
