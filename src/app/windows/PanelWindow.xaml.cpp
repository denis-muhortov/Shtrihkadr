#include "pch.h"
#include "PanelWindow.xaml.h"
#if __has_include("PanelWindow.g.cpp")
#include "PanelWindow.g.cpp"
#endif

#include "../../core/ui/panel_layout.h"
#include "../../engine/platform/monitors.h"

namespace winrt::Shtrihkadr::implementation {

void PanelWindow::showInitial() {
    sk::FloatingWindow::Options options;
    options.activateOnClick = false;
    host_ = std::make_unique<sk::FloatingWindow>(*this, options);
    const auto areas = sk::monitorAreas(sk::enumerateMonitors());
    const auto* primary = sk::primaryMonitor(areas);
    if (!primary) return;
    host_->show(false);
    const auto size = host_->measure(Card());
    host_->place(sk::defaultPanelRect(*primary, size));
}

}  // namespace winrt::Shtrihkadr::implementation
