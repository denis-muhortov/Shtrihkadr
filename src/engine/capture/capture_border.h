#pragma once
// Жёлтая рамка, которую Windows рисует вокруг захватываемого экрана или окна.
#include "../platform/win.h"  // первым: windows.h и unknwn.h должны предшествовать C++/WinRT

#include <winrt/Windows.Graphics.Capture.h>

#include <cstdint>

namespace sk {

enum class CaptureBorder : std::uint8_t {
    Hidden,  // программа её убирает
    Denied,  // убирать запрещено в параметрах Windows
    Always,  // эта версия Windows убирать не умеет
};

CaptureBorder captureBorder();  // обращается к службе Windows: из фонового потока

// Попросить сеанс не рисовать рамку. Отказ не мешает захвату.
void hideCaptureBorder(const winrt::Windows::Graphics::Capture::GraphicsCaptureSession& session);

}  // namespace sk
