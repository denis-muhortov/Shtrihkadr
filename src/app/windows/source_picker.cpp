#include "pch.h"

#include <algorithm>
#include <memory>

#include "SourcePickerWindow.xaml.h"

#include "../../engine/platform/monitors.h"
#include "../controls/ui_kit.h"
#include "../model/messages.h"
#include "../shell/floating_window.h"
#include "../shell/standard_window.h"
#include "panel_lifetime.h"
#include "source_list.h"
#include "source_region.h"
#include "views.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using winrt::Windows::System::VirtualKey;
using picker::Mode;
using picker::Tab;

constexpr SizeI kEstimate{400, 360};  // до первого измерения
constexpr int kListHeight = 360;

class Picker final : public SourcePickerView {
public:
    Picker();
    ~Picker() override;

    void show() override;
    void pickMonitor(std::function<void(std::optional<std::wstring>)> done) override;
    void pickWindow(std::function<void(HWND)> done) override;
    void closeTabs() override;
    void close() override;

private:
    void wire();
    void open(Mode mode, Tab tab);
    void selectTab(Tab tab);
    void load();
    void chose(const CaptureTarget& target);
    void dismiss(bool returnFocus);
    void hide();
    void cancelPending();
    void restoreForeground() const;
    void changed(AppChange change);
    void relayout();
    void focusContent();
    bool visible() const { return host_->visible(); }
    std::optional<CaptureTarget> selected() const;

    winrt::com_ptr<winrt::Shtrihkadr::implementation::SourcePickerWindow> page_;
    std::unique_ptr<FloatingWindow> host_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    std::unique_ptr<picker::SourceList> list_;
    Mode mode_ = Mode::Tabs;
    Tab tab_ = Tab::Screen;
    bool wantFocus_ = false;
    HWND previous_ = nullptr;  // кому вернуть ввод после разового выбора
    std::function<void(std::optional<std::wstring>)> monitorDone_;
    std::function<void(HWND)> windowDone_;
    int token_ = 0;
    Lifetime life_;
};

Picker::Picker() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::SourcePickerWindow>();
    FloatingWindow::Options options;
    host_ = std::make_unique<FloatingWindow>(*page_, options);
    page_->Card().Shadow(Media::ThemeShadow());
    page_->Card().Translation({0, 0, 16});
    theme_ = std::make_unique<ThemeLink>(page_->Root(), life_.wrap([this] {
        page_->paintTabs();
        if (visible()) load();  // кисти строк взяты из кода
    }));
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->setup();
    list_ = std::make_unique<picker::SourceList>(page_->List(), page_->Root());
    wire();
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

Picker::~Picker() {
    app().unsubscribe(token_);
    life_.end();
    host_->closeRequested = nullptr;
    host_->deactivated = nullptr;
    host_->dpiChanged = nullptr;
    host_->hide();
    list_->clear();
    cancelPending();
}

void Picker::wire() {
    list_->chosen = [this](const CaptureTarget& target) { chose(target); };
    list_->updated = [this](std::wstring_view message) {
        page_->EmptyText().Text(winrt::hstring{message});
        page_->EmptyText().Visibility(message.empty() ? Visibility::Collapsed : Visibility::Visible);
        app().post(life_.wrap([this] {
            if (!visible()) return;
            relayout();
            focusContent();
        }));
    };

    const std::pair<Controls::RadioButton, Tab> tabs[] = {
        {page_->ScreenTab(), Tab::Screen}, {page_->WindowTab(), Tab::Window}, {page_->RegionTab(), Tab::Region}};
    for (const auto& [button, tab] : tabs) button.Click(life_.wrap([this, tab](auto&&, auto&&) { selectTab(tab); }));
    // До самих вкладок: RadioButton забирает стрелки себе и переводит только фокус, список под ним остаётся прежним.
    page_->Tabs().PreviewKeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) {
        const auto key = args.Key();
        const bool back = key == VirtualKey::Left || key == VirtualKey::Up;
        if (!back && key != VirtualKey::Right && key != VirtualKey::Down) return;
        args.Handled(true);
        const Controls::RadioButton buttons[] = {page_->ScreenTab(), page_->WindowTab(), page_->RegionTab()};
        int from = static_cast<int>(tab_);  // клавиша Tab ведёт фокус по вкладкам и без выбора
        for (int i = 0; i < 3; ++i)
            if (ui::holdsFocus(buttons[i])) from = i;
        const int next = std::clamp(from + (back ? -1 : 1), 0, 2);
        if (static_cast<Tab>(next) != tab_) selectTab(static_cast<Tab>(next));
        buttons[next].Focus(FocusState::Keyboard);
    }));

    page_->SearchBox().TextChanged(life_.wrap([this](auto&&, auto&&) {
        list_->filter(std::wstring{page_->SearchBox().Text()});
    }));
    // Поле ввода тоже забирает стрелки: из поиска «вниз» ведёт в список.
    page_->SearchBox().PreviewKeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) {
        if (args.Key() != VirtualKey::Down && args.Key() != VirtualKey::Enter) return;
        args.Handled(true);
        list_->focus();
    }));
    page_->RefreshButton().Click(life_.wrap([this](auto&&, auto&&) { load(); }));
    page_->IdentifyButton().Click([](auto&&, auto&&) { app().windows().identifyMonitors(); });
    // Окно прячется до выделения: иначе оно закрывало бы часть экрана.
    page_->PickRegionButton().Click(life_.wrap([this](auto&&, auto&&) {
        dismiss(true);
        picker::pickRegion();
    }));
    page_->LastRegionButton().Click([](auto&&, auto&&) { picker::useLastRegion(); });
    page_->MaskButton().Click(life_.wrap([this](auto&&, auto&&) {
        dismiss(true);  // ввод остаётся у программы: редактор сможет выйти на передний план
        app().execute(Command::EditMasks);
    }));
    page_->DoneButton().Click(life_.wrap([this](auto&&, auto&&) { dismiss(true); }));
    page_->CloseButton().Click(life_.wrap([this](auto&&, auto&&) { dismiss(true); }));

    page_->Root().KeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) {
        if (args.Key() != VirtualKey::Escape) return;
        args.Handled(true);
        dismiss(true);
    }));
    page_->Card().Loaded(life_.wrap([this](auto&&, auto&&) {
        if (!visible()) return;
        relayout();
        focusContent();
    }));
    host_->closeRequested = life_.wrap([this] { dismiss(true); });
    // Отложенно: сообщение о деактивации приходит посреди переключения окон.
    host_->deactivated = life_.wrap([this] {
        app().post(life_.wrap([this] {
            if (!visible()) return;
            const HWND front = GetForegroundWindow();
            if (front == host_->hwnd() || (front && GetWindow(front, GW_OWNER) == host_->hwnd())) return;
            dismiss(false);
        }));
    });
    host_->dpiChanged = life_.wrap([this] { app().post(life_.wrap([this] {
        if (visible()) relayout();
    })); });
}

std::optional<CaptureTarget> Picker::selected() const {
    const auto& source = app().state().source;
    if (mode_ != Mode::Tabs || !source) return std::nullopt;
    return source->target;
}

void Picker::show() {
    cancelPending();
    Tab tab = Tab::Screen;
    if (const auto& source = app().state().source) {
        if (source->target.kind == TargetKind::Window) tab = Tab::Window;
        if (source->target.kind == TargetKind::Region) tab = Tab::Region;
    }
    open(Mode::Tabs, tab);
}

void Picker::pickMonitor(std::function<void(std::optional<std::wstring>)> done) {
    cancelPending();
    monitorDone_ = std::move(done);
    open(Mode::Monitor, Tab::Screen);
}

void Picker::pickWindow(std::function<void(HWND)> done) {
    cancelPending();
    windowDone_ = std::move(done);
    open(Mode::Window, Tab::Window);
}

void Picker::open(Mode mode, Tab tab) {
    const HWND front = GetForegroundWindow();
    if (front != host_->hwnd()) previous_ = front;
    mode_ = mode;
    tab_ = tab;
    wantFocus_ = true;
    page_->arrange(mode_, tab_);
    page_->showSummary();
    load();
    relayout();
    host_->show(true);
    relayout();
    ui::slideIn(page_->Card(), host_->card().y >= app().windows().panelRect().y ? -6 : 6);
    app().setPopup(PanelPopup::Sources, mode_ == Mode::Tabs);  // разовый выбор мог заменить открытые вкладки
    focusContent();
}

void Picker::selectTab(Tab tab) {
    if (mode_ != Mode::Tabs) return;
    tab_ = tab;
    wantFocus_ = false;  // фокус остаётся на вкладке
    page_->arrange(mode_, tab_);
    load();
    relayout();
}

void Picker::load() {
    if (ui::holdsFocus(page_->List())) wantFocus_ = true;  // строка под фокусом сейчас исчезнет
    page_->SearchBox().Text(L"");
    list_->mark(selected());
    switch (tab_) {
    case Tab::Screen: list_->showMonitors(); break;
    case Tab::Window: list_->showWindows(mode_ == Mode::Window); break;
    case Tab::Region: {
        list_->clear();
        page_->EmptyText().Visibility(Visibility::Collapsed);
        const auto last = picker::lastRegion();
        page_->LastRegionButton().Visibility(last ? Visibility::Visible : Visibility::Collapsed);
        if (last) page_->LastRegionSize().Text(winrt::hstring{sizeText(last->region.size())});
        break;
    }
    }
}

void Picker::focusContent() {
    if (!wantFocus_ || !visible()) return;
    bool done = false;
    switch (tab_) {
    case Tab::Screen: done = list_->focus(); break;
    case Tab::Window: done = page_->SearchBox().Focus(FocusState::Programmatic); break;
    case Tab::Region: done = page_->PickRegionButton().Focus(FocusState::Programmatic); break;
    }
    if (done) wantFocus_ = false;
}

void Picker::chose(const CaptureTarget& target) {
    if (mode_ == Mode::Tabs) {
        app().selectSource(target);
        // Источник мог закрыться, пока его выбирали: список обновляется.
        const auto& source = app().state().source;
        if (visible() && (!source || !(source->target == target))) load();
        return;
    }
    const auto monitorDone = std::exchange(monitorDone_, nullptr);
    const auto windowDone = std::exchange(windowDone_, nullptr);
    restoreForeground();
    hide();
    if (monitorDone) monitorDone(target.monitorDevice);
    if (windowDone) windowDone(target.window);
}

void Picker::restoreForeground() const {
    if (GetForegroundWindow() == host_->hwnd() && previous_ && IsWindow(previous_)) SetForegroundWindow(previous_);
}

void Picker::hide() {
    wantFocus_ = false;
    host_->hide();
    list_->clear();
    app().setPopup(PanelPopup::Sources, false);
}

void Picker::cancelPending() {
    const auto monitorDone = std::exchange(monitorDone_, nullptr);
    const auto windowDone = std::exchange(windowDone_, nullptr);
    if (monitorDone) monitorDone(std::nullopt);
    if (windowDone) windowDone(nullptr);
}

void Picker::dismiss(bool returnFocus) {
    // Ввод передаётся, пока окно ещё на переднем плане: потом Windows этого не разрешит.
    if (returnFocus) {
        if (mode_ == Mode::Tabs) picker::focusPanel();
        else restoreForeground();
    }
    hide();
    cancelPending();
}

void Picker::closeTabs() {
    if (!visible() || mode_ != Mode::Tabs) return;
    restoreForeground();
    hide();
}

void Picker::close() {
    hide();
    cancelPending();
}

void Picker::changed(AppChange change) {
    const AppState& state = app().state();
    if (has(change, AppChange::Source) && state.source) picker::rememberRegion(state.source->target);
    if (!visible()) return;
    if (mode_ == Mode::Tabs) {
        // Во время ролика источник фиксирован.
        if (has(change, AppChange::Mode) && (state.mode != PanelMode::Ready || state.preparing)) {
            dismiss(false);
            return;
        }
        if (has(change, AppChange::Source | AppChange::Masks)) {
            page_->showSummary();
            list_->mark(selected());
            relayout();
        }
    }
    if (has(change, AppChange::Display)) {
        if (tab_ == Tab::Screen) load();
        relayout();
    } else if (has(change, AppChange::Theme)) {
        relayout();  // в сенсорном режиме кнопки выше
    }
}

void Picker::relayout() {
    const auto monitors = monitorAreas(enumerateMonitors());
    const RectI panel = app().windows().panelRect();
    const MonitorArea* area = panel.empty() ? primaryMonitor(monitors)
                                            : monitorAt(monitors, {panel.x + panel.w / 2, panel.y + panel.h / 2});
    if (!area) return;
    const unsigned dpi = area->dpi;
    const int gap = toPhysical(8, dpi);
    const int space = panel.empty()
                          ? area->work.h - 2 * toPhysical(kPanelMargin, dpi)
                          : std::max(area->work.bottom() - panel.bottom(), panel.y - area->work.y) - gap;

    const auto scroller = page_->Scroller();
    scroller.MaxHeight(kListHeight);
    ui::applyTouch(page_->Card());  // строки списка могли появиться только что
    SizeI size = host_->measure(page_->Card());
    // На низком экране укорачивается список, а не подвал с выбранным источником.
    const int excess = size.h - static_cast<int>(toLogical(space, dpi));
    if (excess > 0) {
        scroller.MaxHeight(std::max(96.0, static_cast<double>(scroller.DesiredSize().Height) - excess));
        size = host_->measure(page_->Card());
    }
    if (size.w <= 0 || size.h <= 0) size = kEstimate;

    const SizeI physical{toPhysical(size.w, dpi), toPhysical(size.h, dpi)};
    const RectI rect = panel.empty() ? RectI{area->work.x + (area->work.w - physical.w) / 2,
                                             area->work.y + (area->work.h - physical.h) / 2, physical.w, physical.h}
                                     : placeCard(*area, panel, physical, panel.x, gap);
    host_->place(rect);
    // Перенос на монитор с другим масштабом меняет поле тени: ставим повторно уже с его DPI.
    host_->place(rect);
}

}  // namespace

std::unique_ptr<SourcePickerView> SourcePickerView::create() { return std::make_unique<Picker>(); }

}  // namespace sk
