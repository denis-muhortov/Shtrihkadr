#include "pch.h"

#include <memory>

#include "../controls/ui_kit.h"
#include "../shell/floating_window.h"
#include "../shell/standard_window.h"
#include "PanelWindow.xaml.h"
#include "card_focus.h"
#include "panel_lifetime.h"
#include "panel_placement.h"
#include "views.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using winrt::Windows::System::VirtualKey;

constexpr SizeI kEstimate{432, 60};  // до первого измерения

class Panel final : public PanelView {
public:
    Panel();
    ~Panel() override;

    void show(bool activate) override;
    void hide() override { host_->hide(); }
    HWND handle() const override { return host_->hwnd(); }
    RectI rect() const override { return host_->visible() ? host_->card() : RectI{}; }

private:
    void wireGrip();
    void changed(AppChange change);
    void relayout(bool animate);
    SizeI measure() const;
    void announceMode();

    winrt::com_ptr<winrt::Shtrihkadr::implementation::PanelWindow> page_;
    std::unique_ptr<FloatingWindow> host_;
    std::unique_ptr<PanelPlacer> placer_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    winrt::Windows::UI::ViewManagement::UISettings windows_;
    winrt::event_token textScaled_{};
    PanelMode mode_ = PanelMode::Ready;
    bool compact_ = false;
    bool placed_ = false;
    int token_ = 0;
    Lifetime life_;
};

Panel::Panel() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::PanelWindow>();
    FloatingWindow::Options options;
    options.activateOnClick = false;
    options.topmost = app().state().pinned;
    host_ = std::make_unique<FloatingWindow>(*page_, options);
    placer_ = std::make_unique<PanelPlacer>(*host_);
    page_->Card().Shadow(Media::ThemeShadow());
    page_->Card().Translation({0, 0, 16});
    theme_ = std::make_unique<ThemeLink>(page_->Root(), life_.wrap([this] {
        page_->apply(AppChange::All);
    }));
    // Подписка раньше своей: размеры кнопок меняются до того, как панель измерит себя.
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->wire(host_->hwnd());
    wireGrip();
    // Высота шрифта и первое применение шаблонов известны только после загрузки дерева.
    page_->Card().Loaded(life_.wrap([this](auto&&, auto&&) { relayout(false); }));
    // Новый размер текста XAML применяет в своё время, бывает и позже события Windows. Ряд не растянут по окну, его
    // размер задаёт содержимое, поэтому окно следует за рядом. Отложенно: изнутри прохода раскладку не меняют.
    page_->Row().SizeChanged(life_.wrap([this](auto&&, auto&&) {
        app().post(life_.wrap([this] { relayout(false); }));
    }));
    page_->Root().KeyDown(life_.wrap([](auto&&, Input::KeyRoutedEventArgs const& args) {
        if (args.Key() == VirtualKey::F6) {
            args.Handled(true);
            focusCards();
        } else if (args.Key() == VirtualKey::Escape && app().state().mode == PanelMode::Countdown) {
            // Esc отменяет только отсчёт: запись и маски он не трогает.
            args.Handled(true);
            app().execute(Command::CancelCountdown);
        }
    }));
    host_->closeRequested = [] { app().execute(Command::HidePanel); };
    // Отложенно: сообщение о новом DPI приходит изнутри перемещения окна.
    host_->dpiChanged = life_.wrap([this] { app().post(life_.wrap([this] { relayout(false); })); });
    // Размер текста меняют в параметрах Windows на ходу. Событие приходит из чужого потока.
    textScaled_ = windows_.TextScaleFactorChanged(
        [relayout = life_.wrap([this] { relayout(false); })](auto&&, auto&&) { app().post(relayout); });
    mode_ = app().state().mode;
    compact_ = app().state().compact;
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

Panel::~Panel() {
    app().unsubscribe(token_);
    windows_.TextScaleFactorChanged(textScaled_);
    life_.end();
    host_->closeRequested = nullptr;
    host_->dpiChanged = nullptr;
    host_->hide();
}

void Panel::wireGrip() {
    const auto grip = page_->Grip();
    const auto dock = life_.wrap([this](auto&&, Input::PointerRoutedEventArgs const&) {
        placer_->endDrag();
        relayout(false);  // пока панель держали за ручку, новый размер не применялся
    });
    const auto press = life_.wrap([this](auto&&, Input::PointerRoutedEventArgs const& args) {
        const auto handle = page_->Grip();
        if (!args.GetCurrentPoint(handle).Properties().IsLeftButtonPressed()) return;
        placer_->beginDrag();
        handle.CapturePointer(args.Pointer());
    });
    const auto move = life_.wrap([this](auto&&, Input::PointerRoutedEventArgs const&) { placer_->drag(); });
    // Кнопка помечает нажатия обработанными, поэтому подписка через AddHandler.
    grip.AddHandler(UIElement::PointerPressedEvent(), winrt::box_value(Input::PointerEventHandler{press}), true);
    grip.AddHandler(UIElement::PointerMovedEvent(), winrt::box_value(Input::PointerEventHandler{move}), true);
    grip.AddHandler(UIElement::PointerReleasedEvent(), winrt::box_value(Input::PointerEventHandler{dock}), true);
    grip.AddHandler(UIElement::PointerCaptureLostEvent(), winrt::box_value(Input::PointerEventHandler{dock}), true);
    const auto collapse = [](auto&&, auto&&) { app().execute(Command::ToggleCompact); };
    grip.AddHandler(UIElement::DoubleTappedEvent(), winrt::box_value(Input::DoubleTappedEventHandler{collapse}), true);

    grip.KeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) {
        const int step = GetKeyState(VK_SHIFT) < 0 ? 32 : 8;
        switch (args.Key()) {
        case VirtualKey::Left: placer_->nudge(-step, 0); break;
        case VirtualKey::Right: placer_->nudge(step, 0); break;
        case VirtualKey::Up: placer_->nudge(0, -step); break;
        case VirtualKey::Down: placer_->nudge(0, step); break;
        default: return;
        }
        args.Handled(true);
    }));
    ui::describeElement(grip, L"Переместить панель. Стрелки двигают, двойной щелчок сворачивает");
}

SizeI Panel::measure() const { return host_->measure(page_->Card()); }

void Panel::relayout(bool animate) {
    if (!placed_) return;
    int overflow = 0;
    const double textScale = windows_.TextScaleFactor();
    page_->arrange(overflow, textScale);
    SizeI size = measure();
    const RectI current = host_->card();
    const auto areas = monitorAreas(enumerateMonitors());
    if (const MonitorArea* area = monitorAt(areas, {current.x + current.w / 2, current.y + current.h / 2})) {
        while (overflow < 2 && toPhysical(size.w, area->dpi) > area->work.w) {
            page_->arrange(++overflow, textScale);
            size = measure();
        }
    }
    placer_->resize(size, animate);
}

void Panel::show(bool activate) {
    const bool first = !placed_;
    if (first) {
        page_->arrange(0, windows_.TextScaleFactor());
        const SizeI size = measure();
        placer_->placeInitial(size.w > 0 && size.h > 0 ? size : kEstimate);
        placed_ = true;
    }
    host_->show(activate);
    relayout(false);
    if (activate) page_->focusMain();
}

void Panel::announceMode() {
    const AppState& state = app().state();
    if (state.mode == mode_) return;
    const PanelMode before = std::exchange(mode_, state.mode);
    std::wstring_view message;
    switch (state.mode) {
    case PanelMode::Recording:
        message = before == PanelMode::Paused || before == PanelMode::Attention ? L"Запись продолжается"
                                                                                : L"Запись началась";
        break;
    case PanelMode::Paused: message = L"Запись на паузе"; break;
    case PanelMode::Attention: message = state.attention; break;
    case PanelMode::Saving: message = L"Сохраняем запись"; break;
    case PanelMode::Ready:
    case PanelMode::Countdown: break;
    }
    ui::announce(page_->Grip(), message, state.mode == PanelMode::Attention);
}

void Panel::changed(AppChange change) {
    const PanelMode before = mode_;
    const bool resized = page_->apply(change);
    announceMode();
    if (has(change, AppChange::Panel)) host_->setTopmost(app().state().pinned);
    if (has(change, AppChange::Display)) placer_->displayChanged();
    if (resized) relayout(true);
    // Кнопка под фокусом могла скрыться вместе с прежним рядом.
    const bool front = GetForegroundWindow() == host_->hwnd();
    if (before != mode_ && front) {
        // В компактном виде «Запись» встаёт на место «Отменить»: повторный Enter начал бы отсчёт заново.
        if (mode_ == PanelMode::Ready && app().state().compact) page_->focusCompact();
        else page_->focusMain();
    }
    // Отложенно: закрываясь, меню возвращает фокус кнопке, которой в новом виде уже нет.
    const bool folded = std::exchange(compact_, app().state().compact);
    if (folded != compact_ && front)
        app().post(life_.wrap([this] { page_->focusCompact(); }));
}

}  // namespace

std::unique_ptr<PanelView> PanelView::create() { return std::make_unique<Panel>(); }

}  // namespace sk
