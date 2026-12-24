#pragma once
#include <memory>

#include "../platform/win.h"
#include "scene.h"

namespace sk {

// Форма системного курсора в память: предумноженный BGRA и отдельно инвертирующие точки. scale — во сколько раз
// Windows увеличивает указатель при показе: сама картинка курсора об этом не знает.
// nullptr, если курсор уже уничтожен или прочитать его нельзя. key уникален в пределах процесса.
std::shared_ptr<const CursorImage> loadCursorImage(HCURSOR cursor, double scale = 1);

}  // namespace sk
