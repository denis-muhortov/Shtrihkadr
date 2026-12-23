#include "pch.h"
#include "card_wrap.h"

#include <algorithm>
#include <cmath>

namespace sk::card {
namespace {

using winrt::Windows::Foundation::Rect;
using winrt::Windows::Foundation::Size;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;

struct WrapPanel : muxc::PanelT<WrapPanel> {
    explicit WrapPanel(float gap) : gap_(gap) {}

    Size MeasureOverride(Size const& available) {
        for (const auto& child : Children()) child.Measure({available.Width, INFINITY});
        return flow(available.Width, false);
    }
    Size ArrangeOverride(Size const& size) {
        flow(size.Width, true);
        return size;
    }

private:
    Size flow(float width, bool arrange) {
        float x = 0, y = 0, row = 0, widest = 0;
        for (const auto& child : Children()) {
            const Size size = child.DesiredSize();
            if (x > 0 && x + size.Width > width) {
                y += row + gap_;
                x = row = 0;
            }
            if (arrange) child.Arrange(Rect{x, y, size.Width, size.Height});
            widest = std::max(widest, x + size.Width);
            row = std::max(row, size.Height);
            x += size.Width + gap_;
        }
        return {widest, y + row};
    }

    float gap_;
};

}  // namespace

muxc::Panel makeWrapPanel(float gap) { return winrt::make<WrapPanel>(gap).as<muxc::Panel>(); }

}  // namespace sk::card
