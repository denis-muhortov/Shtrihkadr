#pragma once
// Текстуры композитора: цели рисования Direct2D и чтение результата в память.
#include "../../core/video/image.h"
#include "../capture/graphics_device.h"

namespace sk {

// Текстура и она же как непрозрачный битмап Direct2D. Альфа игнорируется: прозрачные углы окна
// из захвата не должны менять цвета при наложении и масштабировании.
struct Surface {
    winrt::com_ptr<ID3D11Texture2D> texture;
    winrt::com_ptr<ID2D1Bitmap1> bitmap;
    SizeI size;

    // Пересоздаёт только при смене размера. Бросает hresult_error.
    void ensure(const GraphicsDevice& device, ID2D1DeviceContext& context, SizeI wanted);
    void reset() { *this = Surface{}; }
};

// Чтение текстуры через staging. Копия ставится под замком, ожидание видеокарты идёт без него,
// чтобы захват и другие потоки не стояли.
class Readback {
public:
    // Вызывать под GpuLock. Бросает hresult_error.
    void copy(const GraphicsDevice& device, ID3D11Texture2D& source, SizeI size);
    // Замок берёт сам. Альфа результата всегда 255.
    Error fetch(const GraphicsDevice& device, Image& output);
    void reset() {
        staging_ = nullptr;
        size_ = {};
    }

private:
    winrt::com_ptr<ID3D11Texture2D> staging_;
    SizeI size_;
};

}  // namespace sk
