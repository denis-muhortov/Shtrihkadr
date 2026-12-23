#include "pch.h"
#include "SkIcon.h"
#if __has_include("SkIcon.g.cpp")
#include "SkIcon.g.cpp"
#endif

#include "../../core/base/text.h"
#include "icon_geometry.h"

namespace winrt::Shtrihkadr::implementation {

using namespace Microsoft::UI::Xaml;

DependencyProperty SkIcon::GlyphProperty() {
    static const DependencyProperty property = DependencyProperty::Register(
        L"Glyph", xaml_typename<hstring>(), xaml_typename<Shtrihkadr::SkIcon>(),
        PropertyMetadata{box_value(L""), PropertyChangedCallback{&SkIcon::changed}});
    return property;
}

DependencyProperty SkIcon::SizeProperty() {
    static const DependencyProperty property = DependencyProperty::Register(
        L"Size", xaml_typename<double>(), xaml_typename<Shtrihkadr::SkIcon>(),
        PropertyMetadata{box_value(20.0), PropertyChangedCallback{&SkIcon::changed}});
    return property;
}

SkIcon::SkIcon() {
    // Название действия задаёт кнопка, сам рисунок экранному диктору не нужен.
    Automation::AutomationProperties::SetAccessibilityView(*this, Automation::Peers::AccessibilityView::Raw);
}

void SkIcon::changed(DependencyObject const& sender, DependencyPropertyChangedEventArgs const&) {
    get_self<SkIcon>(sender.as<Shtrihkadr::SkIcon>())->update();
}

void SkIcon::update() {
    const double size = Size();
    Width(size);
    Height(size);
    const auto icon = sk::iconByFile(sk::toUtf8(Glyph()));
    if (!icon) return;
    const auto data = sk::iconPathData(*icon, static_cast<float>(size));
    Data(Markup::XamlBindingHelper::ConvertValue(xaml_typename<Media::Geometry>(), box_value(hstring{data}))
             .as<Media::Geometry>());
}

}  // namespace winrt::Shtrihkadr::implementation

namespace sk {

winrt::Shtrihkadr::SkIcon makeIcon(Icon icon, double size) {
    auto element = winrt::make<winrt::Shtrihkadr::implementation::SkIcon>();
    element.Size(size);
    element.Glyph(winrt::to_hstring(iconInfo(icon).file));
    return element;
}

}  // namespace sk
