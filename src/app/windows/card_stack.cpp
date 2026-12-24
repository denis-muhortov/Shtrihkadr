#include "pch.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "CardStackWindow.xaml.h"

#include "../../engine/platform/monitors.h"
#include "../controls/ui_kit.h"
#include "../shell/floating_window.h"
#include "../shell/standard_window.h"
#include "card_focus.h"
#include "card_view.h"
#include "panel_lifetime.h"
#include "views.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using winrt::Windows::System::VirtualKey;

constexpr std::size_t kMaxCards = 3;
constexpr int kTickMs = 200;
constexpr SizeI kEstimate{360, 120};  // до первой раскладки; точный размер придёт с SizeChanged

class Stack final : public CardStackView {
public:
    Stack();
    ~Stack() override;

    void show(CardContent content) override;
    void close(const std::string& tag) override;
    void closeResults() override;

private:
    struct Card {
        unsigned id = 0;  // замена по тегу даёт новый номер: запоздавший щелчок не заденет новую карточку
        CardContent content;
        card::CardElement element;
        int shownMs = 0;
    };

    card::CardElement build(const CardContent& content, unsigned id);
    std::vector<Card>::iterator find(unsigned id);
    void act(unsigned id, std::size_t action);
    void remove(unsigned id);
    void trim(unsigned keep);
    void refill();
    void emptied();
    void relayout();
    void relayoutLater();
    void tick();
    bool held(const Card& card) const;  // под указателем или с фокусом
    bool focused(const Card& card) const;
    void takeFocus(const Card& card, bool close = false);  // close — на крестик, если он есть
    void focusNewest();
    void toPanel() const;
    void speak(const Card& card);

    winrt::com_ptr<winrt::Shtrihkadr::implementation::CardStackWindow> page_;
    std::unique_ptr<FloatingWindow> host_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
    std::vector<Card> cards_;
    unsigned nextId_ = 1;
    RectI panel_;  // где стояла панель при последней расстановке
    int token_ = 0;
    Lifetime life_;
};

Stack::Stack() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::CardStackWindow>();
    page_->Title(kCardsWindowTitle);
    FloatingWindow::Options options;
    options.activateOnClick = false;
    host_ = std::make_unique<FloatingWindow>(*page_, options);
    theme_ = std::make_unique<ThemeLink>(page_->Root(), life_.wrap([this] { refill(); }));
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    timer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    timer_.Interval(std::chrono::milliseconds(kTickMs));
    timer_.Tick(life_.wrap([this](auto&&, auto&&) { tick(); }));

    // Высота известна после загрузки шаблонов и меняется вместе с картинкой и переносом кнопок.
    page_->Cards().SizeChanged(life_.wrap([this](auto&&, auto&&) { relayoutLater(); }));
    page_->Root().KeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) {
        if (args.Key() == VirtualKey::Escape) {
            const auto it = std::find_if(cards_.begin(), cards_.end(), [this](const Card& c) { return focused(c); });
            if (it == cards_.end()) return;
            args.Handled(true);
            if (it->content.holds) toPanel();
            else remove(it->id);
        } else if (args.Key() == VirtualKey::F6) {
            args.Handled(true);
            toPanel();
        }
    }));
    page_->Activated(life_.wrap([this](auto&&, WindowActivatedEventArgs const& args) {
        if (args.WindowActivationState() != WindowActivationState::CodeActivated) return;
        // Ввод запросили щелчком по тексту: перенос фокуса на кнопку сорвал бы выделение.
        if (GetKeyState(VK_LBUTTON) < 0 || GetKeyState(VK_RBUTTON) < 0) return;
        if (std::none_of(cards_.begin(), cards_.end(), [this](const Card& c) { return focused(c); })) focusNewest();
    }));
    host_->closeRequested = life_.wrap([this] {
        const auto it = std::find_if(cards_.rbegin(), cards_.rend(), [](const Card& c) { return !c.content.holds; });
        if (it != cards_.rend()) remove(it->id);
    });
    host_->dpiChanged = life_.wrap([this] { relayoutLater(); });
    token_ = app().subscribe([this](AppChange change) {
        if (has(change, AppChange::Panel | AppChange::Mode | AppChange::Display)) relayoutLater();
    });
}

Stack::~Stack() {
    app().unsubscribe(token_);
    life_.end();
    timer_.Stop();
    host_->closeRequested = nullptr;
    host_->dpiChanged = nullptr;
    host_->hide();
}

card::CardElement Stack::build(const CardContent& content, unsigned id) {
    card::CardEvents events;
    events.action = life_.wrap([this, id](std::size_t action) { act(id, action); });
    events.close = life_.wrap([this, id] { remove(id); });
    events.selecting = life_.wrap([this] { SetForegroundWindow(host_->hwnd()); });
    auto element = card::buildCard(content, page_->Root(), std::move(events));
    element.root.Shadow(Media::ThemeShadow());
    element.root.Translation({0, 0, 16});
    return element;
}

std::vector<Stack::Card>::iterator Stack::find(unsigned id) {
    return std::find_if(cards_.begin(), cards_.end(), [id](const Card& card) { return card.id == id; });
}

void Stack::show(CardContent content) {
    const unsigned id = nextId_++;
    auto element = build(content, id);
    const auto same = std::find_if(cards_.begin(), cards_.end(), [&content](const Card& card) {
        return !content.tag.empty() && card.content.tag == content.tag;
    });
    bool news = true;
    if (same != cards_.end()) {
        const auto index = static_cast<std::uint32_t>(same - cards_.begin());
        const bool hadFocus = focused(*same);
        news = same->content.title != content.title || same->content.text != content.text;
        page_->Cards().Children().SetAt(index, element.root);
        *same = Card{id, std::move(content), element, 0};
        if (hadFocus) takeFocus(*same);
        if (news) speak(*same);
    } else {
        page_->Cards().Children().Append(element.root);
        cards_.push_back(Card{id, std::move(content), element, 0});
        speak(cards_.back());
        trim(id);
        ui::slideIn(element.root);
        // Карточек может быть много, а экран низким: новая должна оказаться в видимой части прокрутки.
        element.root.Loaded([](winrt::Windows::Foundation::IInspectable const& sender, auto&&) {
            sender.as<UIElement>().StartBringIntoView();
        });
    }
    relayout();
    host_->show(false);
    relayout();
    timer_.Start();
    relayoutLater();
}

// Лишней становится самая старая справочная карточка: вопросы и ошибки ждут ответа. Карточки с holds
// и карточка под фокусом не вытесняются, поэтому их может накопиться больше трёх.
void Stack::trim(unsigned keep) {
    while (cards_.size() > kMaxCards) {
        const auto spare = [this, keep](const Card& card) {
            return card.id != keep && !card.content.holds && !focused(card);
        };
        auto victim = std::find_if(cards_.begin(), cards_.end(), [&spare](const Card& card) {
            return spare(card) && (card.content.kind == CardKind::Info || card.content.kind == CardKind::Success);
        });
        if (victim == cards_.end()) victim = std::find_if(cards_.begin(), cards_.end(), spare);
        if (victim == cards_.end()) return;
        page_->Cards().Children().RemoveAt(static_cast<std::uint32_t>(victim - cards_.begin()));
        cards_.erase(victim);
    }
}

void Stack::speak(const Card& card) {
    const std::wstring message = card::spokenTitle(card.content) + L". " + card.content.text;
    const bool important = card.content.kind == CardKind::Attention || card.content.kind == CardKind::Error;
    // Диктор слышит только элементы, уже вошедшие в дерево.
    const auto say = [message, important](Controls::TextBlock const& title) { ui::announce(title, message, important); };
    if (card.element.title.IsLoaded()) {
        say(card.element.title);
        return;
    }
    card.element.title.Loaded([say](winrt::Windows::Foundation::IInspectable const& sender, auto&&) {
        say(sender.as<Controls::TextBlock>());
    });
}

void Stack::act(unsigned id, std::size_t action) {
    const auto it = find(id);
    if (it == cards_.end() || action >= it->content.actions.size()) return;
    const CardAction chosen = it->content.actions[action];  // копия: карточка может исчезнуть
    if (!chosen.keepOpen) remove(id);
    if (chosen.run) chosen.run();
}

void Stack::remove(unsigned id) {
    const auto it = find(id);
    if (it == cards_.end()) return;
    const bool hadFocus = focused(*it);
    page_->Cards().Children().RemoveAt(static_cast<std::uint32_t>(it - cards_.begin()));
    cards_.erase(it);
    if (cards_.empty()) {
        emptied();
        return;
    }
    // На крестик, а не на действие: повторный Enter начал бы запись или ответил на чужой вопрос.
    if (hadFocus) takeFocus(cards_.back(), true);
    relayout();
}

void Stack::close(const std::string& tag) {
    for (auto it = cards_.begin(); it != cards_.end();) {
        if (it->content.tag != tag) {
            ++it;
            continue;
        }
        remove(it->id);
        it = cards_.begin();
    }
}

void Stack::closeResults() {
    for (;;) {
        const auto it = std::find_if(cards_.begin(), cards_.end(), [](const Card& card) {
            return card.content.kind == CardKind::Success && !card.content.holds;
        });
        if (it == cards_.end()) return;
        remove(it->id);
    }
}

void Stack::emptied() {
    timer_.Stop();
    if (GetForegroundWindow() == host_->hwnd()) toPanel();
    host_->hide();
}

void Stack::refill() {
    for (std::size_t i = 0; i < cards_.size(); ++i) {
        const bool hadFocus = focused(cards_[i]);
        cards_[i].element = build(cards_[i].content, cards_[i].id);
        page_->Cards().Children().SetAt(static_cast<std::uint32_t>(i), cards_[i].element.root);
        if (hadFocus) takeFocus(cards_[i]);
    }
}

void Stack::toPanel() const {
    if (app().state().panelVisible) app().windows().showPanel(true);
}

void Stack::takeFocus(const Card& card, bool close) {
    const auto target = close && card.element.close ? card.element.close : card.element.first;
    if (!target) return;
    card.element.root.UpdateLayout();  // карточку только что добавили, без раскладки фокус она не примет
    target.Focus(FocusState::Programmatic);
}

void Stack::focusNewest() {
    const auto it =
        std::find_if(cards_.rbegin(), cards_.rend(), [](const Card& c) { return c.element.first != nullptr; });
    if (it != cards_.rend()) takeFocus(*it);
}

bool Stack::focused(const Card& card) const {
    if (GetForegroundWindow() != host_->hwnd()) return false;
    return ui::holdsFocus(card.element.root);
}

bool Stack::held(const Card& card) const {
    if (focused(card)) return true;
    POINT cursor{};
    if (!GetCursorPos(&cursor) || GetAncestor(WindowFromPoint(cursor), GA_ROOT) != host_->hwnd()) return false;
    if (!ScreenToClient(host_->hwnd(), &cursor)) return false;
    const auto& element = card.element.root;
    const auto bounds = element.TransformToVisual(page_->Root())
                            .TransformBounds({0, 0, static_cast<float>(element.ActualWidth()),
                                              static_cast<float>(element.ActualHeight())});
    const double scale = 96.0 / host_->dpi();
    const double x = cursor.x * scale, y = cursor.y * scale;
    return x >= bounds.X && y >= bounds.Y && x < bounds.X + bounds.Width && y < bounds.Y + bounds.Height;
}

void Stack::tick() {
    std::vector<unsigned> expired;
    for (auto& card : cards_) {
        if (card.content.holds || card.content.autoHideMs <= 0 || held(card)) continue;
        card.shownMs += kTickMs;
        if (card.shownMs >= card.content.autoHideMs) expired.push_back(card.id);
    }
    for (const unsigned id : expired) remove(id);
    // Панель переносят и меняют без событий состояния: карточки следуют за ней.
    if (!cards_.empty() && app().windows().panelRect() != panel_) relayout();
}

void Stack::relayoutLater() {
    app().post(life_.wrap([this] { relayout(); }));
}

void Stack::relayout() {
    if (cards_.empty()) return;
    const auto monitors = monitorAreas(enumerateMonitors());
    panel_ = app().windows().panelRect();
    const MonitorArea* area = panel_.empty()
                                  ? primaryMonitor(monitors)
                                  : monitorAt(monitors, {panel_.x + panel_.w / 2, panel_.y + panel_.h / 2});
    if (!area) return;
    const unsigned dpi = area->dpi;
    const int gap = toPhysical(8, dpi), margin = toPhysical(kPanelMargin, dpi);
    const int space = panel_.empty()
                          ? area->work.h - 2 * margin
                          : std::max(area->work.bottom() - panel_.bottom(), panel_.y - area->work.y) - gap;
    const double limit = std::max(120.0, toLogical(space, dpi));
    page_->Scroller().MaxHeight(limit);
    ui::applyTouch(page_->Cards());
    SizeI size = host_->measure(page_->Cards());
    if (size.w <= 0 || size.h <= 0) size = kEstimate;
    size.h = std::min(size.h, static_cast<int>(limit));

    const SizeI physical{toPhysical(size.w, dpi), toPhysical(size.h, dpi)};
    const RectI rect = panel_.empty()
                           ? RectI{area->work.right() - margin - physical.w, area->work.bottom() - margin - physical.h,
                                   physical.w, physical.h}
                           : placeCard(*area, panel_, physical, panel_.x, gap);
    host_->place(rect);
    // Перенос на монитор с другим масштабом меняет поле тени: ставим повторно уже с его DPI.
    host_->place(rect);
}

}  // namespace

std::unique_ptr<CardStackView> CardStackView::create() { return std::make_unique<Stack>(); }

}  // namespace sk
