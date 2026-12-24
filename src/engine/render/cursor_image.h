#pragma once
#include <memory>

#include "../platform/win.h"
#include "scene.h"

namespace sk {

// Форма курсора в память: предумноженный BGRA и отдельно инвертирующие точки. systemWidth — ширина, с которой
// Windows показывает собственные указатели: сама картинка о ней не знает. 0 — взять картинку как есть.
// nullptr, если курсор уже уничтожен или прочитать его нельзя. key уникален в пределах процесса.
std::shared_ptr<const CursorImage> loadCursorImage(HCURSOR cursor, int systemWidth = 0);

// Та же форма другого размера: края сглажены, острие на своём месте.
std::shared_ptr<const CursorImage> resizedCursor(const CursorImage& image, SizeI size);

}  // namespace sk
