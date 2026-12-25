#include "pch.h"

#include <memory>

#include "../controls/ui_kit.h"
#include "../shell/floating_window.h"
#include "../shell/standard_window.h"
#include "PanelWindow.xaml.h"
#include "card_focus.h"
#include "panel_lifetime.h"
#include "panel_menus.h"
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
    void hide() override;
    void leave() override;
    void closeMenus() override { menus_.close(); }
    HWND handle() const override { return host_->hwnd(); }
    RectI rect() const override { return host_->visible() ? host_->card() : RectI{}; }

private:
    void wireDrag(Controls::Button const& handle);
    void wireGrip();
    void changed(AppChange change);
    void relayout(bool animate);
    SizeI measure() const;
    void announceMode();

    winrt::com_ptr<winrt::Shtrihkadr::implementation::PanelWindow> page_;
    std::unique_ptr<FloatingWindow> host_;
    PanelMenus menus_;
    std::unique_ptr<PanelPlacer> placer_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    winrt::Windows::UI::ViewManagement::UISettings windows_;
    winrt::event_token textScaled_{};
    PanelMode mode_ = PanelMode::Ready;
    bool compact_ = false;
    bool placed_ = false;
    bool foldFocus_ = false;  // после сворачивания и раскрытия фокус ставится отложенно
    HWND before_ = nullptr;  // чужое окно, у которого панель взяла ввод
    int token_ = 0;
    Lifetime life_;
};

Panel::Panel() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::PanelWindow>();
    FloatingWindow::Options options;
    options.activateOnClick = false;
    options.topmost = app().state().pinned || app().state().compact;
    host_ = std::make_unique<FloatingWindow>(*page_, options);
    placer_ = std::make_unique<PanelPlacer>(*host_);
    page_->Card().Shadow(Media::ThemeShadow());
    page_->Card().Translation({0, 0, 16});
    theme_ = std::make_unique<ThemeLink>(page_->Root(), life_.wrap([this] {
        page_->apply(AppChange::All);
    }));
    // Подписка раньше своей: размеры кнопок меняются до того, как панель измерит себя.
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->wire(host_->hwnd(), menus_);
    wireGrip();
    // Высота шрифта и первое применение шаблонов известны только после загрузки дерева.
    page_->Card().Loaded(life_.wrap([this](auto&&, auto&&) { relayout(false); }));
    // Новый размер текста XAML применяет в своё время, бывает и позже события Windows. Ряд не растянут по окну, его
    // размер задаёт содержимое, поэтому окно следует за рядом. Отложенно: изнутри прохода раскладку не меняют.
    const auto resized = life_.wrap([this](auto&&, auto&&) { app().post(life_.wrap([this] { relayout(false); })); });
    page_->Row().SizeChanged(resized);
    page_->TabRow().SizeChanged(resized);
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
    host_->closeRequested = [] {
        app().execute(app().state().compact ? Command::HidePanel : Command::ToggleCompact);
    };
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

// Панель переносят за ручку, язычок — за него самого.
void Panel::wireDrag(Controls::Button const& grip) {
    const auto dock = life_.wrap([this](auto&&, Input::PointerRoutedEventArgs const&) {
        placer_->endDrag();
        app().post(life_.wrap([this] { placer_->rest(); }));  // щелчок приходит до или сразу после
        relayout(true);  // пока панель держали, новый размер не применялся, а язычок не прижимался к краю
    });
    const auto press = life_.wrap([this](winrt::Windows::Foundation::IInspectable const& sender,
                                         Input::PointerRoutedEventArgs const& args) {
        const auto handle = sender.as<UIElement>();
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
}

void Panel::wireGrip() {
    const auto grip = page_->Grip();
    wireDrag(grip);
    wireDrag(page_->TabButton());
    page_->TabButton().Click(life_.wrap([this](auto&&, auto&&) {
        if (!placer_->carried()) app().execute(Command::ToggleCompact);
    }));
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
    if (app().state().compact) {
        page_->arrangeTab(placer_->edge());
        ui::applyTouch(page_->Card());  // раньше измерения: язычок задаёт свои размеры заново
        placer_->tuck(measure(), animate);
        return;
    }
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
    if (const HWND front = GetForegroundWindow(); activate && front) {
        // Свои окна не в счёт: выбор источника или меню к моменту сворачивания уже скрыты.
        DWORD process = 0;
        GetWindowThreadProcessId(front, &process);
        if (process != GetCurrentProcessId()) before_ = front;
    }
    if (first) {
        page_->arrange(0, windows_.TextScaleFactor());
        const SizeI size = measure();
        placer_->placeInitial(size.w > 0 && size.h > 0 ? size : kEstimate);
        placed_ = true;
        relayout(false);  // свёрнутая в прошлый раз панель появляется сразу язычком
    }
    host_->show(activate);
    relayout(false);
    if (!activate) return;
    foldFocus_ = false;  // панель позвали клавишами или из трея: фокус на главном действии
    page_->focusMain();
}

void Panel::hide() {
    menus_.close();
    host_->hide();
}

void Panel::leave() {
    if (GetForegroundWindow() == host_->hwnd() && before_ && IsWindowVisible(before_)) SetForegroundWindow(before_);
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
    // От скрытого элемента экранный диктор ничего не услышал бы.
    ui::announce(state.compact ? page_->TabButton() : page_->Grip(), message, state.mode == PanelMode::Attention);
}

void Panel::changed(AppChange change) {
    const PanelMode before = mode_;
    const bool resized = page_->apply(change);
    announceMode();
    // Язычок всегда поверх окон: под развёрнутым окном его было бы не найти. Раньше раскладки: она уже двигает окно.
    const bool top = app().state().pinned || app().state().compact;
    if (has(change, AppChange::Panel) || host_->topmost() != top) host_->setTopmost(top);
    if (has(change, AppChange::Display)) placer_->displayChanged();
    if (resized) relayout(true);
    // Кнопка под фокусом могла скрыться вместе с прежним рядом.
    const bool front = GetForegroundWindow() == host_->hwnd();
    if (before != mode_ && front) page_->focusMain();
    const bool folded = std::exchange(compact_, app().state().compact);
    if (folded == compact_) return;
    foldFocus_ = true;
    if (compact_) ui::fadeIn(page_->TabRow());
    else ui::slideIn(page_->Row(), 0);
    // Отложенно: закрываясь, меню возвращает фокус кнопке, которой в новом виде уже нет. К этому времени ввод мог
    // вернуться другой программе, и забирать его обратно нельзя.
    app().post(life_.wrap([this] {
        if (std::exchange(foldFocus_, false) && GetForegroundWindow() == host_->hwnd()) page_->focusFold();
    }));
}

}  // namespace

std::unique_ptr<PanelView> PanelView::create() { return std::make_unique<Panel>(); }

}  // namespace sk
