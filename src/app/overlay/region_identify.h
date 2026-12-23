#pragma once
// Крупные номера на всех мониторах, исчезают сами.
#include <memory>
#include <vector>

#include "overlay_window.h"

namespace sk {

class MonitorNumbers {
public:
    void show();  // повторный вызов начинает показ заново
    void hide() { windows_.clear(); }

private:
    std::vector<std::unique_ptr<OverlayWindow>> windows_;
    int generation_ = 0;
};

}  // namespace sk
