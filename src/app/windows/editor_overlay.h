#pragma once
// Элементы поверх картинки: ещё не запечённые в растр пояснения, рамки масок, выделение и обрезка.
// Цвета постоянные: рамки лежат на произвольном изображении, а не на поверхности темы.
#include <cstdint>
#include <vector>

#include "../../core/ink/ink_model.h"

namespace sk {

winrt::Windows::UI::Color argbColor(std::uint32_t argb, float opacity = 1.0f);
winrt::Microsoft::UI::Xaml::Media::SolidColorBrush argbBrush(std::uint32_t argb, float opacity = 1.0f);

// Слой в пикселях картинки: вид совпадает с отрисовщиком приближённо, до прихода растра.
void addInkPreview(winrt::Microsoft::UI::Xaml::Controls::Canvas const& world, const InkShape& shape);

// Слой экрана: светлая сплошная линия под тёмным пунктиром видна на любом фоне.
void addFrame(winrt::Microsoft::UI::Xaml::Controls::Canvas const& screen, const RectF& r, bool handles);
void addCropShade(winrt::Microsoft::UI::Xaml::Controls::Canvas const& screen, const RectF& image, const RectF& crop,
                  bool handles);

}  // namespace sk
