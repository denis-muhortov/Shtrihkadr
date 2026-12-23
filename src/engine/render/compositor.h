#pragma once
#include <memory>

#include "../../core/video/image.h"
#include "../capture/frame_source.h"
#include "ink_renderer.h"
#include "scene.h"

namespace sk {

// Собирает готовый кадр: исходник → указатель и эффекты → рисунки → размытие и мозаика → плашки.
// Если маски активны, а геометрия кадра не проверена, возвращает MaskGeometryChanged и ничего не выдаёт.
// Плашки дополнительно закрашиваются в прочитанном буфере (enforcePlates), это последний рубеж.
// Объект принадлежит одному потоку; разные экземпляры могут делить GraphicsDevice.
class Compositor {
public:
    static Result<std::unique_ptr<Compositor>> create(std::shared_ptr<GraphicsDevice> device);
    virtual ~Compositor() = default;

    // Кадр ролика: наложение в исходном разрешении, затем масштабирование в layout.content.
    // Поле вокруг content — нейтральный цвет. Результат в output (размер layout.frame).
    virtual Error composeVideo(const SourceFrame& frame, const Scene& scene, const OutputLayout& layout,
                               Image& output) = 0;

    // Снимок в исходных физических пикселях.
    virtual Result<Image> composeShot(const SourceFrame& frame, const Scene& scene) = 0;
    // То же для картинки из памяти (редактор снимка). geometry сверяется с масками.
    virtual Result<Image> composeShot(const Image& source, const GeometryKey& geometry, const Scene& scene) = 0;

    // Исходник без наложений — только для предпросмотра масок в памяти, никогда для экспорта.
    virtual Result<Image> readSource(const SourceFrame& frame) = 0;
};

inline constexpr std::uint32_t kNeutralFill = 0xFF14211F;  // поля вокруг изображения

// Подогнать под размер с сохранением пропорций (обложка, миниатюра истории).
Image downscale(const Image& source, SizeI maxSize);

}  // namespace sk
