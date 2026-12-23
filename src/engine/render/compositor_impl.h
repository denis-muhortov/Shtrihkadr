#pragma once
#include <memory>

#include "compositor.h"
#include "gpu_surface.h"

namespace sk {

class CompositorImpl final : public Compositor {
public:
    CompositorImpl(std::shared_ptr<GraphicsDevice> device, winrt::com_ptr<ID2D1DeviceContext5> context);

    Error composeVideo(const SourceFrame& frame, const Scene& scene, const OutputLayout& layout,
                       Image& output) override;
    Result<Image> composeShot(const SourceFrame& frame, const Scene& scene) override;
    Result<Image> composeShot(const Image& source, const GeometryKey& geometry, const Scene& scene) override;
    Result<Image> readSource(const SourceFrame& frame) override;

private:
    // Всё ниже вызывается под GpuLock и бросает hresult_error.
    Error checkTexture(const SourceFrame& frame, bool masked) const;
    void loadFrame(const SourceFrame& frame);
    void drawLayers(const GeometryKey& geometry, const Scene& scene);
    void applyEffects(const GeometryKey& geometry, const MaskSet& masks);
    void blur(const RectI& area, float scale);
    void pixelate(const RectI& area, float scale);
    void fillPlates(SizeI source, const MaskSet& masks);
    void scaleInto(const OutputLayout& layout);

    template <class Body>
    Error guarded(const Body& body);
    Error fail(HRESULT hr);

    std::shared_ptr<GraphicsDevice> device_;
    winrt::com_ptr<ID2D1DeviceContext5> context_;
    InkRenderer ink_;
    Surface composed_;  // кадр в исходном разрешении со всеми слоями
    Surface scratch_;   // копия для эффектов: нельзя читать цель, в которую рисуешь
    Surface mosaic_;    // уменьшенная копия для мозаики, только растёт
    Surface scaled_;    // кадр ролика
    winrt::com_ptr<ID2D1Effect> blur_;
    Readback readback_;
    ErrorCode stage_ = ErrorCode::CaptureFailed;  // чем назвать сбой на текущем шаге
};

}  // namespace sk
