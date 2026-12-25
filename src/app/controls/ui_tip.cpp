#include "pch.h"
// Подсказки при наведении и фокусе клавиатуры. Не ToolTipService и не Popup: WinUI кладёт окно подсказки поверх
// верха кнопки и забирает щелчок, а ToolTipService ещё и не возвращает Windows объекты с каждого показа
// (см. ui_menu.cpp). Здесь одно своё окно на программу: щелчки проходят насквозь, кнопку оно не закрывает.
#include <dwmapi.h>
#include <winrt/Microsoft.UI.Interop.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

#include "../../core/geometry/tip_place.h"
#include "../../core/ui/tip_text.h"
#include "../model/app_controller.h"
#include "../overlay/overlay_draw.h"
#include "../overlay/plain_window.h"
#include "ui_kit.h"

namespace sk::ui {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;
using winrt::Windows::Foundation::IInspectable;
using Clock = std::chrono::steady_clock;

constexpr auto kDelay = std::chrono::milliseconds(600);
constexpr auto kNextDelay = std::chrono::milliseconds(100);   // соседняя кнопка сразу после первой подсказки
constexpr auto kChain = std::chrono::milliseconds(400);
constexpr auto kWatch = std::chrono::milliseconds(200);       // хозяина могли скрыть без ухода указателя
constexpr auto kLongest = std::chrono::seconds(10);           // короче срок показа в параметрах Windows не сделает
constexpr wchar_t kName[] = L"SkTip";
constexpr wchar_t kClass[] = L"Shtrihkadr.Tip";  // по классу окно находят автотесты
constexpr int kFade = 100;
// Логические пиксели. kShadow и kCardTall: поле тени FloatingWindow и предел высоты карточки, целиком
// оставляемой открытой (панель, палитра).
constexpr double kShadow = 12, kCardTall = 120, kGap = 6, kMaxWidth = 320, kFontSize = 12;
constexpr double kPadX = 8, kPadTop = 5, kPadBottom = 6, kRadius = 4;
constexpr UINT kTextFormat = DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_EXPANDTABS;

// Где на экране стоит владелец подсказки, физические пиксели.
struct Anchor {
    HWND window = nullptr;
    RectI element;
    RectI avoid;  // элемент или вся невысокая карточка с ним
    RectI tall;   // высокая карточка с элементом (выбор источника, стопка карточек); иначе пусто
};

// Как нарисована открытая подсказка.
struct Look {
    std::wstring text;
    HFONT font = nullptr;
    int padX = 0, padTop = 0, border = 1, radius = 0;
    COLORREF back = 0, edge = 0, fore = 0;
};

struct Tips {
    winrt::weak_ref<FrameworkElement> owner;  // ждёт подсказку или уже показывает её
    DispatcherTimer timer;
    Clock::time_point since{};   // когда открыта
    Clock::time_point closed{};  // когда закрыта предыдущая
    std::unique_ptr<PlainWindow> window;
    winrt::Windows::UI::ViewManagement::UISettings system;  // размер текста Windows
    Look look;
    RectI element;         // где был владелец, когда подсказку ставили
    bool open = false;
    bool stepped = false;  // последний раз фокус перевели клавишей
    bool rounded = false;  // углы скругляет Windows 11
};

void tick();

// Только поток интерфейса. Не разрушается: при выходе из процесса WinUI закрывается раньше статических объектов.
Tips& tips() {
    static Tips& state = *[] {
        auto* created = new Tips;
        created->timer.Tick([](auto&&, auto&&) { tick(); });
        return created;
    }();
    return state;
}

hstring tipOf(FrameworkElement const& element) {
    const auto stored = element.Resources().TryLookup(winrt::box_value(hstring{kName}));
    return winrt::unbox_value_or<hstring>(stored, hstring{});
}

// Тексты, которые элемент показывает целиком. Обрезанный не в счёт, хоть многоточием, хоть краем самого элемента при
// крупном тексте Windows: его конец открывает как раз подсказка.
void readTexts(FrameworkElement const& owner, DependencyObject const& node, std::vector<std::wstring>& texts) {
    if (const auto part = node.try_as<UIElement>(); part && part.Visibility() == Visibility::Collapsed) return;
    if (const auto block = node.try_as<TextBlock>()) {
        if (block.ActualWidth() <= 0 || block.IsTextTrimmed()) return;
        const auto box = block.TransformToVisual(owner).TransformBounds(
            {0, 0, static_cast<float>(block.ActualWidth()), static_cast<float>(block.ActualHeight())});
        if (box.X >= -1 && box.X + box.Width <= owner.ActualWidth() + 1) texts.emplace_back(block.Text());
        return;
    }
    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count; ++i) readTexts(owner, Media::VisualTreeHelper::GetChild(node, i), texts);
}

// Подсказка повторила бы подпись самой кнопки или строки: тогда она только закрывает соседей.
bool repeats(FrameworkElement const& element, hstring const& value) {
    std::vector<std::wstring> texts;
    readTexts(element, element, texts);
    return tipRepeats(value, std::move(texts));
}

// Фокус переводят клавишей прямо сейчас. Поставленный программой, например при открытии окна сочетанием, WinUI тоже
// называет клавиатурным.
bool steppingByKey() {
    constexpr int kKeys[] = {VK_TAB, VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN, VK_HOME, VK_END, VK_PRIOR, VK_NEXT};
    return std::any_of(std::begin(kKeys), std::end(kKeys), [](int key) { return ::GetKeyState(key) < 0; });
}

bool shown(FrameworkElement const& element) {
    const auto root = element.XamlRoot();
    if (!element.IsLoaded() || !root || !root.IsHostVisible()) return false;
    // Отключённая кнопка об уходе указателя может и не сообщить.
    if (const auto control = element.try_as<Control>(); control && !control.IsEnabled()) return false;
    for (DependencyObject node = element; node; node = Media::VisualTreeHelper::GetParent(node)) {
        const auto part = node.try_as<UIElement>();
        if (part && part.Visibility() == Visibility::Collapsed) return false;
    }
    return true;
}

std::optional<Anchor> anchorOf(FrameworkElement const& owner) {
    const auto root = owner.XamlRoot();
    const auto environment = root.ContentIslandEnvironment();
    if (!environment) return std::nullopt;
    const HWND window = winrt::Microsoft::UI::GetWindowFromWindowId(environment.AppWindowId());
    if (!window || !::IsWindowVisible(window) || ::IsIconic(window)) return std::nullopt;
    const auto bounds = owner.TransformToVisual(nullptr).TransformBounds(
        {0, 0, static_cast<float>(owner.ActualWidth()), static_cast<float>(owner.ActualHeight())});
    const double scale = root.RasterizationScale();
    const auto px = [scale](float value) { return static_cast<int>(std::lround(value * scale)); };
    POINT origin{};
    ::ClientToScreen(window, &origin);
    Anchor anchor{window, {origin.x + px(bounds.X), origin.y + px(bounds.Y), px(bounds.Width), px(bounds.Height)}, {}, {}};
    anchor.avoid = anchor.element;
    RECT outer{};
    if ((::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) && ::GetWindowRect(window, &outer)) {
        const UINT dpi = ::GetDpiForWindow(window);
        const RectI card = toRect(outer).inflate(-toPhysical(kShadow, dpi));
        const RectI& e = anchor.element;
        if (intersect(card, e).empty()) return anchor;
        if (card.h > toPhysical(kCardTall, dpi)) {
            anchor.tall = card;
        } else {
            anchor.avoid = RectI::fromEdges(std::min(card.x, e.x), std::min(card.y, e.y),
                                            std::max(card.right(), e.right()), std::max(card.bottom(), e.bottom()));
        }
    }
    return anchor;
}

// Раскрытое меню и выбор источника подсказками панели не закрываются; строкам самого выбора они нужны.
bool allowed(HWND window) {
    const PanelPopup popup = app().state().popup;
    return popup == PanelPopup::None ||
           (popup == PanelPopup::Sources && window != app().windows().panelHandle());
}

int fadeTime() { return app().state().reducedMotion ? 0 : kFade; }

void paint(HDC dc, SizeI size) {
    const Look& look = tips().look;
    const RECT all{0, 0, size.w, size.h};
    ::SetDCBrushColor(dc, look.back);
    ::FillRect(dc, &all, static_cast<HBRUSH>(::GetStockObject(DC_BRUSH)));
    if (const HPEN pen = ::CreatePen(PS_INSIDEFRAME, look.border, look.edge)) {
        const HGDIOBJ previousPen = ::SelectObject(dc, pen);
        const HGDIOBJ previousBrush = ::SelectObject(dc, ::GetStockObject(NULL_BRUSH));
        ::RoundRect(dc, 0, 0, size.w, size.h, look.radius * 2, look.radius * 2);
        ::SelectObject(dc, previousBrush);
        ::SelectObject(dc, previousPen);
        ::DeleteObject(pen);
    }
    if (!look.font) return;
    const HGDIOBJ previousFont = ::SelectObject(dc, look.font);
    ::SetBkMode(dc, TRANSPARENT);
    ::SetTextColor(dc, look.fore);
    RECT box{look.padX, look.padTop, size.w - look.padX, size.h};
    ::DrawTextW(dc, look.text.c_str(), -1, &box, kTextFormat);
    ::SelectObject(dc, previousFont);
}

COLORREF colorOf(D2D1_COLOR_F const& color) {
    const auto channel = [](float value) { return static_cast<BYTE>(std::lround(value * 255)); };
    return RGB(channel(color.r), channel(color.g), channel(color.b));
}

bool ensureWindow() {
    Tips& state = tips();
    if (state.window) return true;
    state.window = PlainWindow::create({kClass, L"", true}, paint);
    if (!state.window) return false;
    const int corner = 3;  // DWMWCP_ROUNDSMALL; Windows 10 такого не знает и получает регион
    state.rounded = SUCCEEDED(::DwmSetWindowAttribute(state.window->hwnd(), 33, &corner, sizeof(corner)));
    return true;
}

// Размер и вид по тексту, место у владельца. false — показать негде или сейчас нельзя.
bool place(FrameworkElement const& owner, hstring const& value) {
    const auto anchor = anchorOf(owner);
    if (!anchor || !allowed(anchor->window) || !ensureWindow()) return false;
    Tips& state = tips();
    Look& look = state.look;
    const UINT dpi = ::GetDpiForWindow(anchor->window);
    look.text = value;
    look.padX = toPhysical(kPadX, dpi);
    look.padTop = toPhysical(kPadTop, dpi);
    look.border = std::max(1, toPhysical(1, dpi));
    look.radius = toPhysical(kRadius, dpi);
    if (look.font) ::DeleteObject(look.font);
    look.font = ::CreateFontW(-toPhysical(kFontSize * state.system.TextScaleFactor(), dpi), 0, 0, 0, FW_NORMAL, FALSE,
                              FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    const HDC screen = ::GetDC(nullptr);
    if (!look.font || !screen) {
        if (screen) ::ReleaseDC(nullptr, screen);
        return false;
    }
    RECT textBox{0, 0, toPhysical(kMaxWidth, dpi) - 2 * look.padX, 0};
    const HGDIOBJ previous = ::SelectObject(screen, look.font);
    ::DrawTextW(screen, look.text.c_str(), -1, &textBox, kTextFormat | DT_CALCRECT);
    ::SelectObject(screen, previous);
    ::ReleaseDC(nullptr, screen);
    const SizeI size{textBox.right + 2 * look.padX, textBox.bottom + look.padTop + toPhysical(kPadBottom, dpi)};

    const RECT element = toRECT(anchor->element);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!::GetMonitorInfoW(::MonitorFromRect(&element, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    const RectI work = toRect(monitor.rcWork);
    const int gap = toPhysical(kGap, dpi);
    // Над элементом высокой карточки стоят её же вкладки и строки: подсказке место сбоку от карточки.
    const auto beside = anchor->tall.empty() ? std::nullopt
                                             : placeTipBeside(anchor->element, anchor->tall, size, work, gap);
    const RectI rect = beside ? *beside : placeTip(anchor->element, anchor->avoid, size, work, gap);

    const auto colors = overlayColors(app().state().darkTheme, app().state().highContrast);
    look.back = colorOf(colors.surface);
    look.edge = colorOf(colors.divider);
    look.fore = colorOf(colors.text);
    state.window->setTitle(look.text);
    // Вместе с окном владельца: над панелью и карточками — поверх всех, над обычным окном — среди обычных.
    state.window->place(rect, HWND_TOPMOST);
    if (!(::GetWindowLongPtrW(anchor->window, GWL_EXSTYLE) & WS_EX_TOPMOST)) state.window->place(rect, HWND_NOTOPMOST);
    if (state.rounded) {
        ::DwmSetWindowAttribute(state.window->hwnd(), 34, &look.edge, sizeof(look.edge));  // DWMWA_BORDER_COLOR
    } else {
        const HRGN region =
            ::CreateRoundRectRgn(0, 0, rect.w + 1, rect.h + 1, look.radius * 2, look.radius * 2);
        // Принятым регионом владеет Windows.
        if (region && !::SetWindowRgn(state.window->hwnd(), region, TRUE)) ::DeleteObject(region);
    }
    state.window->invalidate();
    state.element = anchor->element;
    return true;
}

void hide() {
    Tips& state = tips();
    state.timer.Stop();
    state.owner = nullptr;
    if (!std::exchange(state.open, false)) return;
    state.window->fadeTo(0, fadeTime());
    state.closed = Clock::now();
}

void show(FrameworkElement const& owner) {
    const hstring value = tipOf(owner);
    if (value.empty() || repeats(owner, value) || !place(owner, value)) return hide();
    Tips& state = tips();
    if (!state.window->visible()) {
        state.window->setAlpha(0);
        state.window->show();
    }
    state.window->fadeTo(255, fadeTime());
    state.open = true;
    state.owner = winrt::make_weak(owner);
    state.since = Clock::now();
    state.timer.Interval(kWatch);
    state.timer.Start();
}

void tick() {
    const auto owner = tips().owner.get();
    if (!owner || !shown(owner)) return hide();
    if (!tips().open) return show(owner);
    // «Показывать уведомления в течение…» из специальных возможностей Windows.
    ULONG seconds = 0;
    SystemParametersInfoW(SPI_GETMESSAGEDURATION, 0, &seconds, 0);
    if (Clock::now() - tips().since > std::max<Clock::duration>(kLongest, std::chrono::seconds(seconds)))
        return hide();
    // Меню раскрыли с клавиатуры или окно владельца переехало.
    const auto anchor = anchorOf(owner);
    if (!anchor || !allowed(anchor->window)) return hide();
    if (anchor->element != tips().element && !place(owner, tipOf(owner))) hide();
}

void enter(IInspectable const& sender) {
    // События всплывают к обёртке: без своего текста она не должна отбирать подсказку у вложенной кнопки.
    if (tipOf(sender.as<FrameworkElement>()).empty()) return;
    hide();
    Tips& state = tips();
    state.owner = winrt::make_weak(sender.as<FrameworkElement>());
    state.timer.Interval(Clock::now() - state.closed < kChain ? kNextDelay : kDelay);
    state.timer.Start();
}

void leave(IInspectable const& sender) {
    if (tips().owner.get() == sender.try_as<FrameworkElement>()) hide();
}

void watch(FrameworkElement const& element) {
    using winrt::Microsoft::UI::Input::HoldingState;
    using winrt::Microsoft::UI::Input::PointerDeviceType;
    const auto gone = [](IInspectable const& sender, auto&&) { leave(sender); };
    element.PointerEntered([](IInspectable const& sender, Input::PointerRoutedEventArgs const& args) {
        // Пальцем подсказку вызывают удержанием: у касания нет наведения. С нажатой кнопкой идёт перетяжка.
        const auto pointer = args.Pointer();
        if (pointer.PointerDeviceType() != PointerDeviceType::Touch && !pointer.IsInContact()) enter(sender);
    });
    element.Holding([](IInspectable const& sender, Input::HoldingRoutedEventArgs const& args) {
        const auto held = sender.as<FrameworkElement>();
        if (args.HoldingState() != HoldingState::Started) leave(sender);
        else if (!tipOf(held).empty()) show(held);
    });
    element.PointerExited(gone);
    element.PointerCanceled(gone);
    element.PointerCaptureLost(gone);
    element.LostFocus(gone);
    element.Unloaded(gone);
    // Кнопка помечает нажатия обработанными: обычный обработчик их не увидел бы.
    element.AddHandler(UIElement::PointerPressedEvent(), winrt::box_value(Input::PointerEventHandler(gone)), true);
    element.AddHandler(UIElement::KeyDownEvent(), winrt::box_value(Input::KeyEventHandler(gone)), true);
    // Только фокус, который перевели клавишей: после сочетания и при открытии окна подсказка сама не выскакивает.
    // GettingFocus приходит, пока клавиша ещё нажата, а GotFocus может и опоздать.
    element.GettingFocus([](auto&&, auto&&) { tips().stepped = steppingByKey(); });
    element.GotFocus([](IInspectable const& sender, auto&&) {
        const auto control = sender.try_as<Control>();
        if (control && control.FocusState() == FocusState::Keyboard && tips().stepped) enter(sender);
    });
}

}  // namespace

void setTip(FrameworkElement const& element, std::wstring_view value, bool describe) {
    if (describe) Automation::AutomationProperties::SetHelpText(element, hstring{value});
    const auto resources = element.Resources();
    const auto key = winrt::box_value(hstring{kName});
    const auto stored = resources.TryLookup(key);
    if (!stored && value.empty()) return;
    if (stored && std::wstring_view{winrt::unbox_value<hstring>(stored)} == value) return;
    resources.Insert(key, winrt::box_value(hstring{value}));
    if (!stored) return watch(element);
    if (!tips().open || tips().owner.get() != element) return;
    if (value.empty() || repeats(element, hstring{value}) || !place(element, hstring{value})) hide();
}

}  // namespace sk::ui
