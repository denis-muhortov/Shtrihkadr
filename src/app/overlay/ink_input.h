#pragma once
// Мышь, перо и палец на холсте: сообщения Windows превращаются в нажатие, путь и отпускание.
#include "../../engine/platform/win.h"

#include <optional>
#include <vector>

namespace sk {

class InkInputSink {
public:
    virtual ~InkInputSink() = default;
    // Координаты — пиксели холста. eraserEnd — перо перевёрнуто ластиком или нажата его кнопка.
    virtual void pointerDown(PointF at, bool eraserEnd) = 0;
    virtual void pointerMove(const std::vector<PointF>& path, bool shift) = 0;  // все накопленные точки по порядку
    virtual void pointerUp(PointF at, bool shift) = 0;
    virtual void pointerLost() = 0;                     // захват отобран: жест завершается где есть
    virtual void pointerHover(PointF at) = 0;           // движение без нажатия
};

class InkInput {
public:
    explicit InkInput(InkInputSink& sink) : sink_(sink) {}

    std::optional<LRESULT> handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    void reset();  // бросить начатый жест и отпустить захват
    bool pressed() const { return pointer_ != 0 || mouse_ != nullptr; }

private:
    std::optional<LRESULT> pointer(HWND window, UINT message, WPARAM wParam);
    std::optional<LRESULT> mouse(HWND window, UINT message, LPARAM lParam);
    std::vector<PointF> history(HWND window, UINT32 id) const;

    InkInputSink& sink_;
    UINT32 pointer_ = 0;     // нажатый указатель из WM_POINTER
    HWND mouse_ = nullptr;   // окно, захватившее мышь
    PointF last_;
};

}  // namespace sk
