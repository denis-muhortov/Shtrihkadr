#pragma once
// Холст редактора: картинка из памяти, «вписать», увеличение до 400 % и перемещение.
// Растр берётся из ShotService::render (WriteableBitmap), рамки и живой штрих — элементы XAML:
// без своего swap chain нечему теряться при сбросе видеокарты и на WARP.
#include <functional>
#include <memory>
#include <string>

#include "../../core/geometry/geometry.h"
#include "../../core/video/image.h"

namespace sk {

struct CanvasEvents {  // точки — в пикселях картинки
    std::function<void(PointF, bool shift)> press, drag, release;
    std::function<void(PointF)> doubleTap;
    std::function<void()> viewChanged;  // изменился масштаб или положение: перерисовать рамки
};

class EditorCanvas : public std::enable_shared_from_this<EditorCanvas> {
public:
    static std::shared_ptr<EditorCanvas> create(std::wstring_view automationId, std::wstring_view name,
                                                CanvasEvents events);

    winrt::Microsoft::UI::Xaml::Controls::ContentControl element() const { return root_; }
    winrt::Microsoft::UI::Xaml::Controls::Canvas world() const { return shapes_; }    // пиксели картинки
    winrt::Microsoft::UI::Xaml::Controls::Canvas screen() const { return screen_; }   // пиксели холста
    winrt::Microsoft::UI::Xaml::Controls::Canvas floating() const { return floating_; }  // поле ввода

    void setImageSize(SizeI size);  // новый снимок: снова «вписать»
    void setBitmap(const Image& image);
    void hideImage() { image_.Source(nullptr); }  // растра ещё нет: исходник без масок не показываем
    void clearImage();
    bool hasBitmap() const { return image_.Source() != nullptr; }

    PointF toScreen(PointF p) const;
    RectF toScreen(const RectF& r) const;
    float scale() const { return static_cast<float>(scale_); }
    int reach() const;        // радиус захвата маркера в пикселях картинки
    RectI visibleArea() const;  // видимая часть картинки

    void zoomIn();
    void zoomOut();
    void fit();
    std::wstring zoomText() const;

    bool pointerOver() const { return over_; }
    void setCrosshair(bool on);
    void focus();
    void refreshTheme();

private:
    explicit EditorCanvas(CanvasEvents events) : events_(std::move(events)) {}
    void build(std::wstring_view automationId, std::wstring_view name);
    void listen();
    void layout();
    void zoomTo(double zoom, PointF anchor);
    void step(bool closer, PointF anchor);
    PointF toImage(PointF view) const;
    double raster() const;
    double fitScale() const;

    CanvasEvents events_;
    winrt::Microsoft::UI::Xaml::Controls::ContentControl root_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Grid view_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Canvas world_{nullptr}, shapes_{nullptr}, screen_{nullptr},
        floating_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Image image_{nullptr};
    winrt::Microsoft::UI::Xaml::Media::CompositeTransform transform_{nullptr};
    SizeI size_;
    double zoom_ = 0;  // 0 — вписать; иначе 1.0 = пиксель картинки в пиксель экрана
    double scale_ = 1;
    double offsetX_ = 0, offsetY_ = 0;
    int wheel_ = 0;
    PointF last_{};
    bool dragging_ = false;
    bool panning_ = false;
    bool over_ = false;
};

}  // namespace sk
