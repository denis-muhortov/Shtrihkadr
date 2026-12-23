#pragma once
#include <functional>
#include <memory>
#include <optional>

#include "../../core/base/time.h"
#include "../../core/video/image.h"
#include "capture_target.h"
#include "graphics_device.h"

namespace sk {

// Кадр источника на видеокарте. Текстура принадлежит получателю: пул WGC уже освобождён копированием.
struct SourceFrame {
    winrt::com_ptr<ID3D11Texture2D> texture;  // BGRA8, ровно geometry.size, обрезка уже выполнена
    GeometryKey geometry;
    Ticks time = 0;
    std::uint64_t sequence = 0;
};

enum class SourceEvent : std::uint8_t { FirstFrame, GeometryChanged, Minimized, Restored, Closed, Failed };

// Непрерывный захват через Windows.Graphics.Capture. Курсор WGC всегда выключен: указатель рисует
// композитор, поэтому двойного курсора не бывает. Жёлтая рамка отключается, если система разрешает.
class FrameSource {
public:
    using Callback = std::function<void(SourceEvent, Error)>;  // из рабочего потока

    static bool supported();
    static Result<std::unique_ptr<FrameSource>> open(std::shared_ptr<GraphicsDevice> device,
                                                     const CaptureTarget& target, Callback callback);
    virtual ~FrameSource() = default;

    // Последний принятый кадр; nullopt, пока источник ничего не выдал. Статичный экран — не сбой.
    virtual std::optional<SourceFrame> latest() const = 0;
    // Дождаться кадра, снятого не раньше notBefore. Для статичного экрана возвращает последний
    // известный кадр по таймауту, если источник жив.
    virtual Result<SourceFrame> waitFresh(Ticks notBefore, int timeoutMs) = 0;
    virtual TargetState state() const = 0;
    virtual void stop() = 0;  // после возврата обратных вызовов больше не будет
};

// Однократный снимок монитора, окна или области: открыть, взять первый кадр, закрыть.
Result<SourceFrame> captureOnce(const std::shared_ptr<GraphicsDevice>& device, const CaptureTarget& target,
                                int timeoutMs = 2000);

// Миниатюра для списка источников без запуска WGC. Окна программы на ней не видны.
Result<Image> captureThumbnail(const CaptureTarget& target, SizeI maxSize);

}  // namespace sk
