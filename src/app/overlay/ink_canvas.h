#pragma once
// Окно холста рисунков: лежит точно над источником, следует за ним и держит своё место в порядке окон.
#include <functional>
#include <memory>

#include "../../engine/capture/capture_target.h"
#include "overlay_window.h"

namespace sk {

class InkCanvas {
public:
    struct Callbacks {
        OverlayWindow::Handler message;
        OverlayWindow::Painter paint;
        std::function<void()> tick;  // ~25 раз в секунду, пока холст нужен
    };
    static std::unique_ptr<InkCanvas> create(Callbacks callbacks);
    ~InkCanvas();
    InkCanvas(const InkCanvas&) = delete;
    InkCanvas& operator=(const InkCanvas&) = delete;

    void setTarget(const CaptureTarget& target);
    // wanted — холст должен быть виден, пока источник доступен; interactive — ловит мышь и перо.
    void update(bool wanted, bool interactive);
    void setPassthrough(bool on);  // временно пропустить мышь в программу
    void takeFocus();              // источник-окно вперёд, клавиатура холсту

    HWND hwnd() const { return window_->hwnd(); }
    bool visible() const { return window_->visible(); }
    float scale() const { return scale_; }  // масштаб монитора источника
    RectI visibleArea() const;              // часть холста в рабочей области монитора, координаты холста
    void invalidate() { window_->invalidate(); }

private:
    explicit InkCanvas(Callbacks callbacks) : callbacks_(std::move(callbacks)) {}
    std::optional<LRESULT> handle(UINT message, WPARAM wParam, LPARAM lParam);
    void locate();  // положение и масштаб источника
    void apply();   // показать, скрыть, переместить
    void restack();
    void order(HWND after);
    HWND anchor() const;

    Callbacks callbacks_;
    std::unique_ptr<OverlayWindow> window_;
    CaptureTarget target_;
    RectI bounds_, placed_;
    float scale_ = 1;
    bool available_ = false;
    bool wanted_ = false;
    bool interactive_ = false;
    bool ordering_ = false;
    int skipped_ = 0;
};

}  // namespace sk
