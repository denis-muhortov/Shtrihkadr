#pragma once
#include <winrt/Microsoft.UI.Dispatching.h>

#include "../../core/ui/panel_layout.h"
#include "../shell/floating_window.h"
#include "panel_lifetime.h"

namespace sk {

// Где стоит панель: первое появление, смена ширины, перетаскивание, клавиши, смена мониторов, язычок у края экрана.
// Размеры на входе логические, положение — в физических пикселях.
class PanelPlacer {
public:
    explicit PanelPlacer(FloatingWindow& host);
    ~PanelPlacer();
    PanelPlacer(const PanelPlacer&) = delete;
    PanelPlacer& operator=(const PanelPlacer&) = delete;

    void placeInitial(SizeI logical);
    void resize(SizeI logical, bool animate);  // развёрнутая панель; из язычка раскрывается на прежнем месте
    void tuck(SizeI logical, bool animate);    // язычок вплотную к краю
    DockEdge edge() const;                     // край, к которому прижат язычок или прижмётся панель
    void displayChanged();

    void beginDrag();
    void drag();
    bool endDrag();  // true — панель действительно переносили
    // Указатель ушёл дальше порога: отпускание кнопки мыши уже не щелчок. Держится до rest(): потеря захвата
    // может прийти раньше щелчка.
    bool carried() const { return carried_; }
    void rest() { carried_ = dragging_ && moved_; }
    void nudge(int dx, int dy);  // логический сдвиг стрелками

private:
    void moveTo(const RectI& card);
    void glide(const RectI& card, bool animate);
    void step();

    FloatingWindow& host_;
    RectI target_;  // куда панель или язычок стоит либо едет
    RectI from_;
    RectI full_;    // место развёрнутой панели, пока она свёрнута
    SizeI panel_;   // её логический размер
    SizeI tab_;
    DockEdge edge_ = DockEdge::Top;
    DockEdge chosen_ = DockEdge::None;  // край, к которому язычок перенёс пользователь; у угла ближайших краёв два
    bool tucked_ = false;
    ULONGLONG started_ = 0;
    POINT grab_{};
    RectI grabbed_;
    bool dragging_ = false;
    bool moved_ = false;
    bool carried_ = false;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
    Lifetime life_;
};

}  // namespace sk
