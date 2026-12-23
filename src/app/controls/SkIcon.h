#pragma once
#include "SkIcon.g.h"

#include "../../core/ui/icons.h"

namespace winrt::Shtrihkadr::implementation {

struct SkIcon : SkIconT<SkIcon> {
    SkIcon();

    hstring Glyph() const { return unbox_value_or<hstring>(GetValue(s_glyph), L""); }
    void Glyph(hstring const& value) { SetValue(s_glyph, box_value(value)); }
    double Size() const { return unbox_value_or<double>(GetValue(s_size), 20.0); }
    void Size(double value) { SetValue(s_size, box_value(value)); }

    static Microsoft::UI::Xaml::DependencyProperty GlyphProperty() { return s_glyph; }
    static Microsoft::UI::Xaml::DependencyProperty SizeProperty() { return s_size; }

private:
    void update();
    static void changed(Microsoft::UI::Xaml::DependencyObject const& sender,
                        Microsoft::UI::Xaml::DependencyPropertyChangedEventArgs const&);

    static Microsoft::UI::Xaml::DependencyProperty s_glyph;
    static Microsoft::UI::Xaml::DependencyProperty s_size;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct SkIcon : SkIconT<SkIcon, implementation::SkIcon> {};
}  // namespace winrt::Shtrihkadr::factory_implementation

namespace sk {
// Значок для меню и элементов, создаваемых из кода.
winrt::Shtrihkadr::SkIcon makeIcon(Icon icon, double size = 20);
}  // namespace sk
