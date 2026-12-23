#pragma once
#include "PanelWindow.g.h"

#include <memory>

#include "../controls/SkIcon.h"
#include "../shell/floating_window.h"

namespace winrt::Shtrihkadr::implementation {

struct PanelWindow : PanelWindowT<PanelWindow> {
    PanelWindow() = default;
    void showInitial();

private:
    std::unique_ptr<sk::FloatingWindow> host_;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct PanelWindow : PanelWindowT<PanelWindow, implementation::PanelWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
