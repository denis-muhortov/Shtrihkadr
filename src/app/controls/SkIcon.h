#pragma once
#include "SkIcon.g.h"

#include "../../core/ui/icons.h"

namespace winrt::Shtrihkadr::implementation {

struct SkIcon : SkIconT<SkIcon> {
    SkIcon();

    hstring Glyph() const { return unbox_value_or<hstring>(GetValue(GlyphProperty()), L""); }
    void Glyph(hstring const& value) { SetValue(GlyphProperty(), box_value(value)); }
    double Size() const { return unbox_value_or<double>(GetValue(SizeProperty()), 20.0); }
    void Size(double value) { SetValue(SizeProperty(), box_value(value)); }

    // Регистрируются при первом обращении: до wWinMain среды WinUI ещё нет.
    static Microsoft::UI::Xaml::DependencyProperty GlyphProperty();
    static Microsoft::UI::Xaml::DependencyProperty SizeProperty();

private:
    void update();
    static void changed(Microsoft::UI::Xaml::DependencyObject const& sender,
                        Microsoft::UI::Xaml::DependencyPropertyChangedEventArgs const&);
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct SkIcon : SkIconT<SkIcon, implementation::SkIcon> {};
}  // namespace winrt::Shtrihkadr::factory_implementation

namespace sk {
// Значок для меню и элементов, создаваемых из кода.
winrt::Shtrihkadr::SkIcon makeIcon(Icon icon, double size = 20);
}  // namespace sk
