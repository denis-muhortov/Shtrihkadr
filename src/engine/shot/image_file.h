#pragma once
#include <filesystem>

#include "../../core/video/image.h"
#include "../platform/win.h"

namespace sk {

// PNG через WIC: временный файл рядом, затем перенос без перезаписи. Альфа не сохраняется.
Error savePng(const Image& image, const std::filesystem::path& path);
Result<Image> loadImage(const std::filesystem::path& path);
// CF_DIBV5 и PNG. Занятый буфер — до 5 попыток, затем ClipboardBusy; картинка остаётся у вызывающего.
Error copyImageToClipboard(HWND owner, const Image& image);

}  // namespace sk
