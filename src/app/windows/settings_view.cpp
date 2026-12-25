#include "pch.h"

#include <array>
#include <memory>

#include "../../engine/platform/journal.h"
#include "../shell/standard_window.h"
#include "SettingsWindow.xaml.h"
#include "panel_lifetime.h"
#include "settings_sections.h"
#include "views.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using Factory = std::shared_ptr<prefs::Section> (*)(const prefs::SectionContext&);

// Имена разделов в журнале, порядок совпадает с SettingsSection.
constexpr const char* kNames[] = {"general", "storage", "recording", "audio", "shots", "look", "keys", "data"};

constexpr std::array<Factory, 8> kFactories{
    prefs::makeGeneralSection, prefs::makeStorageSection, prefs::makeRecordingSection,
    prefs::makeAudioSection,   prefs::makeShotsSection,   prefs::makeLookSection,
    prefs::makeKeysSection,    prefs::makeDataSection,
};

class SettingsWindowView final : public SettingsView {
public:
    SettingsWindowView();
    ~SettingsWindowView() override;
    void show(SettingsSection section) override;

private:
    void open(SettingsSection section);
    void build(std::size_t index);
    void changed(AppChange change);
    void sync();  // раздел «на экране», только пока окно открыто и его не закрывает список

    winrt::com_ptr<winrt::Shtrihkadr::implementation::SettingsWindow> page_;
    std::unique_ptr<StandardWindow> window_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    std::array<std::shared_ptr<prefs::Section>, kFactories.size()> sections_;
    std::array<Controls::StackPanel, kFactories.size()> hosts_{
        Controls::StackPanel{nullptr}, Controls::StackPanel{nullptr}, Controls::StackPanel{nullptr},
        Controls::StackPanel{nullptr}, Controls::StackPanel{nullptr}, Controls::StackPanel{nullptr},
        Controls::StackPanel{nullptr}, Controls::StackPanel{nullptr}};
    int current_ = -1;
    int live_ = -1;
    bool open_ = false;
    bool content_ = true;
    int token_ = 0;
    Lifetime life_;
};

SettingsWindowView::SettingsWindowView() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::SettingsWindow>();
    StandardWindow::Options options;
    options.size = {880, 640};
    options.minimum = {600, 460};
    window_ = std::make_unique<StandardWindow>(*page_, L"Штрихкадр · Настройки", options);
    theme_ = std::make_unique<ThemeLink>(page_->Root());
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->init(life_.wrap([this](SettingsSection section) { open(section); }),
                life_.wrap([this](bool shown) {
                    content_ = shown;
                    sync();
                }));
    // Кисти из кода берут тему элемента, а она известна только после загрузки дерева.
    const auto repaint = life_.wrap([this](auto&&, auto&&) { changed(AppChange::Theme); });
    page_->Root().Loaded(repaint);
    page_->Root().ActualThemeChanged(repaint);
    page_->Activated(life_.wrap([this](auto&&, WindowActivatedEventArgs const& args) {
        if (live_ < 0) return;
        const auto& section = sections_[static_cast<std::size_t>(live_)];
        if (args.WindowActivationState() == WindowActivationState::Deactivated) section->deactivated();
        else section->activated();
    }));
    window_->closing = [this] {
        open_ = false;
        sync();
        return true;
    };
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

SettingsWindowView::~SettingsWindowView() {
    app().unsubscribe(token_);
    open_ = false;
    sync();
    life_.end();
    window_->closing = nullptr;
}

void SettingsWindowView::show(SettingsSection section) {
    open(section);
    window_->show();
    open_ = true;
    sync();
}

void SettingsWindowView::open(SettingsSection section) {
    const auto index = static_cast<std::size_t>(section);
    if (index >= kFactories.size()) return;
    // Если окно закроет программу, по последней строке видно, где: settings.open — построение или первая раскладка,
    // settings.shown (Loaded приходит после неё) — отрисовка, settings.ready — позже. Две последние — раз на раздел.
    journal("settings.open", kNames[index]);
    const bool moved = current_ != static_cast<int>(index) && page_->Root().IsLoaded();
    if (!sections_[index]) build(index);
    current_ = static_cast<int>(index);
    for (std::size_t i = 0; i < hosts_.size(); ++i) {
        if (hosts_[i]) prefs::setVisible(hosts_[i], i == index);
    }
    // Движется сам раздел, а не содержимое прокрутки. Первый показ окна без движения: дерево ещё не загружено.
    if (moved) ui::slideIn(hosts_[index]);
    page_->select(section);
    sync();
}

void SettingsWindowView::build(std::size_t index) {
    hosts_[index] = prefs::column(0);
    hosts_[index].Loaded([name = kNames[index]](auto&&, auto&&) {
        journal("settings.shown", name);
        app().post([name] { journal("settings.ready", name); });  // после отрисовки этого хода
    });
    page_->SectionHost().Children().Append(hosts_[index]);
    prefs::SectionContext context;
    context.host = hosts_[index];
    context.window = window_->hwnd();
    context.root = page_->Root();
    // Переход из самого раздела: его кнопка скрывается, поэтому фокус уходит на пункт навигации.
    context.open = life_.wrap([this](SettingsSection next) {
        open(next);
        page_->focusNav(next);
    });
    sections_[index] = kFactories[index](context);
}

void SettingsWindowView::changed(AppChange change) {
    if (change == AppChange::Tick) return;
    if (has(change, AppChange::Theme)) page_->paintBrand();
    for (const auto& section : sections_) {
        if (section) section->changed(change);
    }
}

void SettingsWindowView::sync() {
    const int wanted = open_ && content_ ? current_ : -1;
    if (wanted == live_) return;
    if (live_ >= 0) sections_[static_cast<std::size_t>(live_)]->hidden();
    live_ = wanted;
    if (live_ >= 0) sections_[static_cast<std::size_t>(live_)]->shown();
}

}  // namespace

std::unique_ptr<SettingsView> SettingsView::create() { return std::make_unique<SettingsWindowView>(); }

}  // namespace sk
