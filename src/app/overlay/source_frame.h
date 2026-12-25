#pragma once
#include <windows.h>

#include <array>
#include <memory>
#include <vector>

#include "../../core/geometry/frame_strips.h"

namespace sk {

class PlainWindow;

// Рамка вокруг того, что будет записано: акцент темы до записи, красная с отсчёта, толще в записи, янтарная на
// паузе. Четыре тонких окна, щелчки проходят насквозь. Всё в потоке интерфейса; экземпляр один.
class SourceHighlight {
public:
    static std::unique_ptr<SourceHighlight> create();  // nullptr — окна не создались
    ~SourceHighlight();
    SourceHighlight(const SourceHighlight&) = delete;
    SourceHighlight& operator=(const SourceHighlight&) = delete;

    void suspend(bool on);  // спрятать на время выделения области и блокировки

private:
    struct Strip {
        std::unique_ptr<PlainWindow> window;
        SizeI size;                  // для какого размера и частей задан регион
        std::array<RectI, 3> parts;
    };

    SourceHighlight() = default;
    void schedule();  // частые события сводятся в одно обновление
    void update();
    void hideAll();
    void follow(HWND window, DWORD process);  // nullptr — следить не за чем
    void unfollow();
    void stack(Strip& strip, const RectI& bounds, HWND target);
    void shape(Strip& strip, const FrameStrip& look);
    void setColor(COLORREF color, bool instant);
    void blendStep();
    bool own(HWND window) const;
    bool directlyAbove(HWND strip, HWND target) const;

    static void CALLBACK onUpdate(HWND, UINT, UINT_PTR id, DWORD);
    static void CALLBACK onBlend(HWND, UINT, UINT_PTR id, DWORD);
    static void CALLBACK onWinEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD);

    std::array<Strip, 4> strips_;
    std::vector<HWINEVENTHOOK> hooks_;
    HWND followed_ = nullptr;
    UINT_PTR pending_ = 0, blend_ = 0;  // таймеры потока
    COLORREF color_ = 0, from_ = 0, goal_ = CLR_INVALID;
    ULONGLONG blendStart_ = 0;
    bool suspended_ = false;
    int token_ = 0;
};

}  // namespace sk
