#pragma once
#include <memory>

#include "../../core/base/time.h"
#include "../capture/capture_target.h"
#include "scene.h"

namespace sk {

// Положение и форма указателя, клики и разрешённые сочетания. Хуки ставятся только пока включены
// соответствующие эффекты и идёт запись. Коды обычных клавиш не сохраняются и не передаются дальше:
// хук сравнивает сочетание со списком разрешённых и сразу забывает нажатие.
class PointerTracker {
public:
    static std::unique_ptr<PointerTracker> create();
    virtual ~PointerTracker() = default;

    virtual void setTarget(const CaptureTarget& target) = 0;
    virtual void setOptions(const PointerSettings& settings) = 0;
    // Рисование, выделение снимка и другие служебные режимы: клики и сочетания не показываются.
    virtual void setSuppressed(bool suppressed) = 0;
    virtual void start() = 0;
    virtual void stop() = 0;

    // Состояние для кадра. desktop — текущее положение источника на рабочем столе.
    virtual PointerState sample(const RectI& desktop, Ticks at) = 0;
};

PointerStyle pointerStyle(const PointerSettings& settings, unsigned dpi, bool reducedMotion);

// Ввод в окно верхнего уровня относится к источнику: для окна — это оно само, для монитора — окно на нём,
// для области — окно, заходящее в область. Всё, что определить не удалось, не относится.
bool windowFeedsTarget(const CaptureTarget& target, HWND window);

}  // namespace sk
