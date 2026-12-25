#include "pch.h"
#include "settings_colors.h"

#include <array>

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

struct Swatch {
    std::uint32_t argb;
    const wchar_t* name;
};
constexpr std::array<Swatch, 8> kPalette{{
    {0xFFFFDF88, L"Жёлтый"}, {0xFFFF8974, L"Коралловый"}, {0xFFBF383C, L"Красный"}, {0xFF92E2C5, L"Мятный"},
    {0xFF157362, L"Бирюзовый"}, {0xFF3D8BFF, L"Синий"}, {0xFFFFFFFF, L"Белый"}, {0xFF18332F, L"Тёмный"},
}};

const wchar_t* colorName(std::uint32_t argb) {
    for (const Swatch& swatch : kPalette)
        if (swatch.argb == argb) return swatch.name;
    return L"Свой цвет";
}

Media::SolidColorBrush solid(std::uint32_t argb) {
    const auto part = [argb](int shift) { return static_cast<std::uint8_t>((argb >> shift) & 0xFF); };
    return Media::SolidColorBrush(winrt::Windows::UI::Color{part(24), part(16), part(8), part(0)});
}

}  // namespace

Button colorButton(Form& form, std::wstring_view title, std::wstring_view id, std::function<std::uint32_t()> get,
                   std::function<void(std::uint32_t)> set, bool compact) {
    Button button;
    button.Style(ui::style(L"SkTextButton"));
    button.VerticalAlignment(VerticalAlignment::Center);
    Shapes::Ellipse dot;
    dot.Width(compact ? 20 : 18);
    dot.Height(compact ? 20 : 18);
    dot.StrokeThickness(1);
    auto name = TextBlock();
    name.VerticalAlignment(VerticalAlignment::Center);
    setVisible(name, !compact);
    auto content = line(8);
    content.Children().Append(dot);
    content.Children().Append(name);
    content.Children().Append(makeIcon(Icon::ChevronDown, 16));
    button.Content(content);
    setId(button, id);

    button.Click([get, set](auto&& sender, auto&&) {
        const auto anchor = sender.template as<FrameworkElement>();
        if (ui::closedNow(anchor)) return;
        const auto menu = ui::makeMenu(anchor, L"Color");
        const std::uint32_t current = get();
        for (const Swatch& swatch : kPalette) {
            auto item = ui::menuToggle(Icon::Color, swatch.name, swatch.argb == current,
                                       [set, argb = swatch.argb] { set(argb); });
            item.Icon().Foreground(solid(swatch.argb));
            menu.Items().Append(item);
        }
        menu.ShowAt(anchor);
    });

    form.watch([get, button, dot, name, caption = std::wstring(title)] {
        const std::uint32_t color = get();
        dot.Fill(solid(color));
        dot.Stroke(ui::brush(button, L"SkTextBrush"));
        name.Text(colorName(color));
        const std::wstring full = caption + L": " + colorName(color);
        ui::describeElement(button, full);
    });
    return button;
}

void colorPicker(Form& form, const Label& label, std::function<std::uint32_t()> get,
                 std::function<void(std::uint32_t)> set) {
    const auto button = colorButton(form, label.title, label.id, get, std::move(set), false);
    form.row(label, button);
    // Строка назвала кнопку своей подписью: вернуть имя с цветом.
    form.watch([button, get, caption = std::wstring(label.title)] {
        ui::describeElement(button, caption + L": " + colorName(get()));
    });
}

}  // namespace sk::prefs
