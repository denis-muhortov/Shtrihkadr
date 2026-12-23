#include "texture_pool.h"

namespace sk {
namespace {

constexpr std::size_t kPooled = 4;

bool unused(ID3D11Texture2D& texture) {
    texture.AddRef();
    return texture.Release() == 1;
}

}  // namespace

winrt::com_ptr<ID3D11Texture2D> TexturePool::acquire(ID3D11Device& device, SizeI size) {
    if (size != size_) {
        items_.clear();
        size_ = size;
    }
    for (const auto& item : items_) {
        if (unused(*item)) return item;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(size.w);
    desc.Height = static_cast<UINT>(size.h);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    winrt::com_ptr<ID3D11Texture2D> texture;
    winrt::check_hresult(device.CreateTexture2D(&desc, nullptr, texture.put()));
    // Все заняты: лишняя текстура живёт только пока нужна получателю и в пул не попадает.
    if (items_.size() < kPooled) items_.push_back(texture);
    return texture;
}

}  // namespace sk
