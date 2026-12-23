// Слои кадра на видеокарте. Порядок закреплён: указатель, рисунки, размытие и мозаика, плашки.
#include <algorithm>
#include <cmath>

#include "compositor_impl.h"
#include "ink_draw.h"

namespace sk {
namespace {

// BeginDraw без EndDraw ломает все следующие кадры, поэтому пара закрывается и при исключении.
class DrawScope {
public:
    explicit DrawScope(ID2D1DeviceContext& context) : context_(context) { context_.BeginDraw(); }
    ~DrawScope() {
        if (open_) finish();
    }
    DrawScope(const DrawScope&) = delete;
    DrawScope& operator=(const DrawScope&) = delete;

    void end() { winrt::check_hresult(finish()); }

private:
    HRESULT finish() {
        open_ = false;
        const HRESULT hr = context_.EndDraw();
        context_.SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        context_.SetTarget(nullptr);
        return hr;
    }
    ID2D1DeviceContext& context_;
    bool open_ = true;
};

D2D1_RECT_F rectOf(const RectI& r) {
    return D2D1::RectF(static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.right()),
                       static_cast<float>(r.bottom()));
}

void copyRegion(ID3D11DeviceContext& context, ID3D11Texture2D& to, ID3D11Texture2D& from, const RectI& area) {
    const D3D11_BOX box{static_cast<UINT>(area.x), static_cast<UINT>(area.y), 0, static_cast<UINT>(area.right()),
                        static_cast<UINT>(area.bottom()), 1};
    context.CopySubresourceRegion(&to, 0, box.left, box.top, 0, &from, 0, &box);
}

}  // namespace

void CompositorImpl::drawLayers(const GeometryKey& geometry, const Scene& scene) {
    context_->SetTarget(composed_.bitmap.get());
    {
        DrawScope draw(*context_);
        ink_.drawPointer(scene.pointer, scene.pointerStyle);
        if (scene.ink) ink_.draw(*scene.ink);
        draw.end();
    }
    winrt::check_hresult(ink_.failure_);
    if (!scene.masks || !scene.masks->active()) return;
    stage_ = ErrorCode::MaskFailed;
    // Сначала плашки: размытие и мозаика берут соседние пиксели и вынесли бы наружу то, что под ними.
    fillPlates(geometry.size, *scene.masks);
    applyEffects(geometry, *scene.masks);
    fillPlates(geometry.size, *scene.masks);
    stage_ = ErrorCode::CaptureFailed;
}

void CompositorImpl::applyEffects(const GeometryKey& geometry, const MaskSet& masks) {
    const float scale = static_cast<float>(geometry.dpi ? geometry.dpi : 96u) / 96.0f;
    const RectI bounds{0, 0, geometry.size.w, geometry.size.h};
    for (const Mask& mask : masks.masks) {
        if (mask.kind == MaskKind::Plate) continue;
        const RectI area = intersect(mask.rect, bounds);
        if (area.empty()) continue;
        scratch_.ensure(*device_, *context_, geometry.size);
        if (mask.kind == MaskKind::Blur) blur(area, scale);
        else pixelate(area, scale);
    }
}

void CompositorImpl::blur(const RectI& area, float scale) {
    const float sigma = std::clamp(10.0f * scale, 8.0f, 40.0f);
    const RectI bounds{0, 0, composed_.size.w, composed_.size.h};
    // Размытию нужны соседи в пределах трёх сигм.
    const RectI source = intersect(area.inflate(static_cast<int>(std::ceil(3 * sigma)) + 2), bounds);
    copyRegion(*device_->context, *scratch_.texture, *composed_.texture, source);

    if (!blur_) winrt::check_hresult(context_->CreateEffect(CLSID_D2D1GaussianBlur, blur_.put()));
    blur_->SetInput(0, scratch_.bitmap.get());
    winrt::check_hresult(blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, sigma));
    winrt::check_hresult(blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD));
    winrt::com_ptr<ID2D1Image> result;
    blur_->GetOutput(result.put());

    context_->SetTarget(composed_.bitmap.get());
    DrawScope draw(*context_);
    context_->PushAxisAlignedClip(rectOf(area), D2D1_ANTIALIAS_MODE_ALIASED);
    const auto offset = D2D1::Point2F(static_cast<float>(area.x), static_cast<float>(area.y));
    const D2D1_RECT_F rectangle = rectOf(area);
    context_->DrawImage(result.get(), &offset, &rectangle, D2D1_INTERPOLATION_MODE_LINEAR,
                        D2D1_COMPOSITE_MODE_SOURCE_COPY);
    context_->PopAxisAlignedClip();
    draw.end();
    blur_->SetInput(0, nullptr);
}

void CompositorImpl::pixelate(const RectI& area, float scale) {
    const int block = std::max(8, static_cast<int>(std::lround(12.0f * scale)));
    const SizeI cells{(area.w + block - 1) / block, (area.h + block - 1) / block};
    copyRegion(*device_->context, *scratch_.texture, *composed_.texture, area);
    mosaic_.ensure(*device_, *context_, {std::max(cells.w, mosaic_.size.w), std::max(cells.h, mosaic_.size.h)});

    const D2D1_RECT_F thumb = D2D1::RectF(0, 0, static_cast<float>(cells.w), static_cast<float>(cells.h));
    const D2D1_RECT_F full = rectOf(area);
    context_->SetTarget(mosaic_.bitmap.get());
    {
        DrawScope draw(*context_);
        context_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        context_->DrawBitmap(scratch_.bitmap.get(), &thumb, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, &full,
                             nullptr);
        draw.end();
    }
    context_->SetTarget(composed_.bitmap.get());
    DrawScope draw(*context_);
    context_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    context_->DrawBitmap(mosaic_.bitmap.get(), &full, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, &thumb,
                         nullptr);
    draw.end();
}

void CompositorImpl::fillPlates(SizeI source, const MaskSet& masks) {
    winrt::com_ptr<ID2D1SolidColorBrush> paint;
    winrt::check_hresult(context_->CreateSolidColorBrush(colorOf(kPlateColor), paint.put()));
    context_->SetTarget(composed_.bitmap.get());
    DrawScope draw(*context_);
    // Без сглаживания: у плашки нет полупрозрачного края.
    context_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    for (const Mask& mask : masks.masks) {
        if (mask.kind != MaskKind::Plate) continue;
        const RectI plate = plateRect(mask, source);
        if (!plate.empty()) context_->FillRectangle(rectOf(plate), paint.get());
    }
    draw.end();
}

void CompositorImpl::scaleInto(const OutputLayout& layout) {
    scaled_.ensure(*device_, *context_, layout.frame);
    // На программном адаптере кубическая интерполяция не укладывается в бюджет кадра.
    const D2D1_INTERPOLATION_MODE mode = layout.content.size() == composed_.size
                                             ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR
                                         : device_->software ? D2D1_INTERPOLATION_MODE_LINEAR
                                                             : D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC;
    context_->SetTarget(scaled_.bitmap.get());
    DrawScope draw(*context_);
    context_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    context_->Clear(colorOf(kNeutralFill));
    const D2D1_RECT_F destination = rectOf(layout.content);
    context_->DrawBitmap(composed_.bitmap.get(), &destination, 1.0f, mode, nullptr, nullptr);
    draw.end();
}

}  // namespace sk
