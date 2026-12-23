#pragma once
#include <winrt/Microsoft.UI.Dispatching.h>

#include "../../core/ui/panel_layout.h"
#include "../shell/floating_window.h"
#include "panel_lifetime.h"

namespace sk {

// Где стоит панель: первое появление, смена ширины, перетаскивание, клавиши, смена мониторов.
// Размеры на входе логические, положение — в физических пикселях.
class PanelPlacer {
public:
    explicit PanelPlacer(FloatingWindow& host);
    ~PanelPlacer();
    PanelPlacer(const PanelPlacer&) = delete;
    PanelPlacer& operator=(const PanelPlacer&) = delete;

    void placeInitial(SizeI logical);
    void resize(SizeI logical, bool animate);
    void displayChanged();

    void beginDrag();
    void drag();
    bool endDrag();  // true — панель действительно переносили
    bool dragging() const { return dragging_; }
    void nudge(int dx, int dy);  // логический сдвиг стрелками

private:
    void moveTo(const RectI& card);
    void step();

    FloatingWindow& host_;
    RectI target_;  // куда панель стоит или едет
    RectI from_;
    ULONGLONG started_ = 0;
    POINT grab_{};
    RectI grabbed_;
    bool dragging_ = false;
    bool moved_ = false;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
    Lifetime life_;
};

}  // namespace sk
