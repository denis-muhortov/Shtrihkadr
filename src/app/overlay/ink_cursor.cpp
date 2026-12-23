#include "ink_cursor.h"

#include <algorithm>

#include <d2d1_3.h>
#include <dwrite_3.h>

#include "overlay_draw.h"

namespace sk {
namespace {

struct Spot { float x, y; };  // горячая точка в сетке значка 24 × 24

// Значок с белой обводкой: виден и на светлом, и на тёмном.
void paintIcon(HDC dc, int side, Icon icon, float inset) {
    winrt::com_ptr<ID2D1Factory> factory;
    winrt::check_hresult(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.put()));
    const auto properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96, 96);
    winrt::com_ptr<ID2D1DCRenderTarget> target;
    winrt::check_hresult(factory->CreateDCRenderTarget(&properties, target.put()));
    const RECT bounds{0, 0, side, side};
    winrt::check_hresult(target->BindDC(dc, &bounds));
    const float art = static_cast<float>(side) - 2 * inset;
    const auto outline = iconOutline(*factory, icon, art);
    winrt::com_ptr<ID2D1SolidColorBrush> light, dark;
    winrt::check_hresult(target->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF), light.put()));
    winrt::check_hresult(target->CreateSolidColorBrush(D2D1::ColorF(0x14211F), dark.put()));
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0, 0, 0, 0));
    if (outline) {
        target->SetTransform(D2D1::Matrix3x2F::Translation(inset, inset));
        target->DrawGeometry(outline.get(), light.get(), std::max(2.0f, inset * 1.5f));
        target->FillGeometry(outline.get(), dark.get());
    }
    winrt::check_hresult(target->EndDraw());
}

HCURSOR iconCursor(Icon icon, Spot spot, unsigned dpi) {
    const int side = std::max(32, ::GetSystemMetricsForDpi(SM_CXCURSOR, dpi));
    const float inset = static_cast<float>(side) / 16;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = side;
    info.bmiHeader.biHeight = -side;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    const HBITMAP color = ::CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!color) return nullptr;
    const HDC dc = ::CreateCompatibleDC(nullptr);
    const HGDIOBJ previous = ::SelectObject(dc, color);
    bool painted = true;
    try {
        paintIcon(dc, side, icon, inset);
    } catch (const winrt::hresult_error&) {
        painted = false;
    }
    ::SelectObject(dc, previous);
    ::DeleteDC(dc);
    HCURSOR cursor = nullptr;
    const HBITMAP mask = painted ? ::CreateBitmap(side, side, 1, 1, nullptr) : nullptr;
    if (mask) {
        const float art = static_cast<float>(side) - 2 * inset;
        ICONINFO icons{};
        icons.fIcon = FALSE;
        icons.xHotspot = static_cast<DWORD>(inset + art * spot.x / 24);
        icons.yHotspot = static_cast<DWORD>(inset + art * spot.y / 24);
        icons.hbmMask = mask;
        icons.hbmColor = color;
        cursor = static_cast<HCURSOR>(::CreateIconIndirect(&icons));
        ::DeleteObject(mask);
    }
    ::DeleteObject(color);
    return cursor;
}

HCURSOR system(LPCWSTR name) { return ::LoadCursorW(nullptr, name); }

}  // namespace

InkCursors::~InkCursors() { destroy(); }

void InkCursors::destroy() {
    for (HCURSOR* cursor : {&pen_, &marker_, &eraser_}) {
        if (*cursor) ::DestroyIcon(*cursor);
        *cursor = nullptr;
    }
}

void InkCursors::build(unsigned dpi) {
    if (dpi == dpi_) return;
    destroy();
    dpi_ = dpi;
    pen_ = iconCursor(Icon::Pen, {3, 21}, dpi);
    marker_ = iconCursor(Icon::Marker, {3, 20}, dpi);
    eraser_ = iconCursor(Icon::Eraser, {7, 20}, dpi);
}

HCURSOR InkCursors::forTool(InkTool tool, RegionHandle handle, unsigned dpi) {
    build(dpi);
    const HCURSOR fallback = system(IDC_CROSS);
    switch (tool) {
    case InkTool::Pen: return pen_ ? pen_ : fallback;
    case InkTool::Marker: return marker_ ? marker_ : fallback;
    case InkTool::Eraser: return eraser_ ? eraser_ : fallback;
    case InkTool::Text: return system(IDC_IBEAM);
    case InkTool::Line:
    case InkTool::Arrow:
    case InkTool::Rectangle:
    case InkTool::Ellipse: return fallback;
    case InkTool::Select:
    case InkTool::Cursor: break;
    }
    switch (handle) {
    case RegionHandle::TopLeft:
    case RegionHandle::BottomRight: return system(IDC_SIZENWSE);
    case RegionHandle::TopRight:
    case RegionHandle::BottomLeft: return system(IDC_SIZENESW);
    case RegionHandle::Top:
    case RegionHandle::Bottom: return system(IDC_SIZENS);
    case RegionHandle::Left:
    case RegionHandle::Right: return system(IDC_SIZEWE);
    case RegionHandle::Move: return system(IDC_SIZEALL);
    case RegionHandle::None:
    case RegionHandle::New: break;
    }
    return system(IDC_ARROW);
}

}  // namespace sk
