#pragma once
#include <vector>

#include "graphics_device.h"

namespace sk {

// Небольшой пул текстур кадра. Текстура снова используется только тогда, когда кроме пула на неё
// никто не ссылается: получатель SourceFrame может держать её сколько угодно.
// Вызывать из одного потока; ошибки создания — winrt::hresult_error.
class TexturePool {
public:
    winrt::com_ptr<ID3D11Texture2D> acquire(ID3D11Device& device, SizeI size);

private:
    std::vector<winrt::com_ptr<ID3D11Texture2D>> items_;
    SizeI size_;
};

}  // namespace sk
