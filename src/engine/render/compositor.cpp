// Сборка кадра ролика и снимка: проверка масок, слои, чтение результата в память.
#include "compositor.h"

#include <new>
#include <utility>
#include <vector>

#include "../capture/gpu_lock.h"
#include "compositor_impl.h"

namespace sk {
namespace {

constexpr int kMaxSide = 16384;  // предел текстуры Direct3D 11

bool validSize(SizeI size) { return !size.empty() && size.w <= kMaxSide && size.h <= kMaxSide; }

bool validLayout(const OutputLayout& layout) {
    return validSize(layout.frame) && !layout.content.empty() &&
           RectI{0, 0, layout.frame.w, layout.frame.h}.contains(layout.content);
}

bool masked(const Scene& scene) { return scene.masks && scene.masks->active(); }

// Первая проверка каждого пути: до любого рисования и чтения.
Error checkScene(const GeometryKey& geometry, const Scene& scene) {
    if (scene.masks && !framePermitted(*scene.masks, geometry)) return {ErrorCode::MaskGeometryChanged};
    return {};
}

// Последний рубеж: плашки прямо в буфере, что бы ни получилось на видеокарте.
void protect(Image& image, const Scene& scene, SizeI source, const RectI* content) {
    if (!masked(scene)) return;
    std::vector<RectI> plates;
    for (const Mask& mask : scene.masks->masks) {
        if (mask.kind != MaskKind::Plate) continue;
        plates.push_back(content ? plateInOutput(mask, source, *content) : plateRect(mask, source));
    }
    enforcePlates(image.bgra.data(), image.stride(), image.size, plates);
}

}  // namespace

CompositorImpl::CompositorImpl(std::shared_ptr<GraphicsDevice> device, winrt::com_ptr<ID2D1DeviceContext5> context)
    : device_(std::move(device)), context_(std::move(context)), ink_(context_, device_->dwrite) {}

Result<std::unique_ptr<Compositor>> Compositor::create(std::shared_ptr<GraphicsDevice> device) {
    if (!device || !device->d3d || !device->d2d) return Error{ErrorCode::InvalidArgument};
    try {
        const GpuLock lock(*device);
        winrt::com_ptr<ID2D1DeviceContext> base;
        const auto d2d = device->d2d.as<ID2D1Device>();  // у наследников свои перегрузки метода
        winrt::check_hresult(d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, base.put()));
        auto context = base.as<ID2D1DeviceContext5>();
        context->SetDpi(96, 96);
        context->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
        context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        return std::unique_ptr<Compositor>(std::make_unique<CompositorImpl>(std::move(device), std::move(context)));
    } catch (const winrt::hresult_error& error) {
        return hrError(ErrorCode::GraphicsDeviceLost, error.code());
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::CaptureFailed, E_OUTOFMEMORY);
    }
}

Error CompositorImpl::fail(HRESULT hr) {
    // Ресурсы после сбоя создаются заново: их состояние неизвестно.
    context_->SetTarget(nullptr);
    composed_.reset();
    scratch_.reset();
    mosaic_.reset();
    scaled_.reset();
    blur_ = nullptr;
    readback_.reset();
    ink_.resetResources();
    ink_.failure_ = S_OK;
    return hrError(device_->lost() ? ErrorCode::GraphicsDeviceLost : stage_, hr);
}

template <class Body>
Error CompositorImpl::guarded(const Body& body) {
    stage_ = ErrorCode::CaptureFailed;
    try {
        return body();
    } catch (const winrt::hresult_error& error) {
        return fail(error.code());
    } catch (const std::bad_alloc&) {
        return fail(E_OUTOFMEMORY);
    }
}

Error CompositorImpl::checkTexture(const SourceFrame& frame, bool hasMasks) const {
    if (!frame.texture || !validSize(frame.geometry.size)) return {ErrorCode::InvalidArgument};
    winrt::com_ptr<ID3D11Device> owner;
    frame.texture->GetDevice(owner.put());
    // Копирование с чужого устройства молча ничего не делает.
    if (owner.as<::IUnknown>() != device_->d3d.as<::IUnknown>()) return {ErrorCode::InvalidArgument};
    D3D11_TEXTURE2D_DESC desc{};
    frame.texture->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM || desc.SampleDesc.Count != 1) {
        return {ErrorCode::InvalidArgument};
    }
    // Размер текстуры не совпал с заявленной геометрией: координаты масок к ней не относятся.
    if (static_cast<int>(desc.Width) != frame.geometry.size.w ||
        static_cast<int>(desc.Height) != frame.geometry.size.h) {
        return {hasMasks ? ErrorCode::MaskGeometryChanged : ErrorCode::InvalidArgument};
    }
    return {};
}

void CompositorImpl::loadFrame(const SourceFrame& frame) {
    composed_.ensure(*device_, *context_, frame.geometry.size);
    device_->context->CopySubresourceRegion(composed_.texture.get(), 0, 0, 0, 0, frame.texture.get(), 0, nullptr);
}

Error CompositorImpl::composeVideo(const SourceFrame& frame, const Scene& scene, const OutputLayout& layout,
                                   Image& output) {
    if (const Error error = checkScene(frame.geometry, scene)) return error;
    if (!validLayout(layout)) return {ErrorCode::InvalidArgument};
    return guarded([&]() -> Error {
        {
            const GpuLock lock(*device_);
            if (const Error error = checkTexture(frame, masked(scene))) return error;
            loadFrame(frame);
            drawLayers(frame.geometry, scene);
            scaleInto(layout);
            readback_.copy(*device_, *scaled_.texture, layout.frame);
        }
        if (const Error error = readback_.fetch(*device_, output)) return error;
        protect(output, scene, frame.geometry.size, &layout.content);
        return {};
    });
}

Result<Image> CompositorImpl::composeShot(const SourceFrame& frame, const Scene& scene) {
    if (const Error error = checkScene(frame.geometry, scene)) return error;
    Image image;
    const Error error = guarded([&]() -> Error {
        {
            const GpuLock lock(*device_);
            if (const Error invalid = checkTexture(frame, masked(scene))) return invalid;
            loadFrame(frame);
            drawLayers(frame.geometry, scene);
            readback_.copy(*device_, *composed_.texture, frame.geometry.size);
        }
        if (const Error failed = readback_.fetch(*device_, image)) return failed;
        protect(image, scene, frame.geometry.size, nullptr);
        return {};
    });
    if (error) return error;
    return image;
}

Result<Image> CompositorImpl::composeShot(const Image& source, const GeometryKey& geometry, const Scene& scene) {
    if (const Error error = checkScene(geometry, scene)) return error;
    const bool sized = validSize(source.size) &&
                       source.bgra.size() >= static_cast<std::size_t>(source.stride()) *
                                                 static_cast<std::size_t>(source.size.h);
    if (!sized) return Error{ErrorCode::InvalidArgument};
    if (source.size != geometry.size) {
        return Error{masked(scene) ? ErrorCode::MaskGeometryChanged : ErrorCode::InvalidArgument};
    }
    Image image;
    const Error error = guarded([&]() -> Error {
        {
            const GpuLock lock(*device_);
            composed_.ensure(*device_, *context_, geometry.size);
            device_->context->UpdateSubresource(composed_.texture.get(), 0, nullptr, source.bgra.data(),
                                                static_cast<UINT>(source.stride()), 0);
            drawLayers(geometry, scene);
            readback_.copy(*device_, *composed_.texture, geometry.size);
        }
        if (const Error failed = readback_.fetch(*device_, image)) return failed;
        protect(image, scene, geometry.size, nullptr);
        return {};
    });
    if (error) return error;
    return image;
}

Result<Image> CompositorImpl::readSource(const SourceFrame& frame) {
    Image image;
    const Error error = guarded([&]() -> Error {
        {
            const GpuLock lock(*device_);
            if (const Error invalid = checkTexture(frame, false)) return invalid;
            readback_.copy(*device_, *frame.texture, frame.geometry.size);
        }
        return readback_.fetch(*device_, image);
    });
    if (error) return error;
    return image;
}

}  // namespace sk
