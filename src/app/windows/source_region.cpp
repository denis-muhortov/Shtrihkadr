#include "pch.h"
#include "source_region.h"

#include "../../engine/platform/monitors.h"

namespace sk::picker {
namespace {

struct Remembered {
    std::wstring device;
    RectI region;
    SizeI monitor;  // размер экрана в момент выбора: рамка действует только при прежней геометрии
};
std::optional<Remembered> remembered;  // только поток интерфейса

void remember(const std::wstring& device, const RectI& region) {
    if (const auto monitor = findMonitor(device)) remembered = Remembered{device, region, monitor->bounds.size()};
}

}  // namespace

void rememberRegion(const CaptureTarget& target) {
    if (target.kind != TargetKind::Region || target.region.empty()) return;
    if (remembered && remembered->device == target.monitorDevice && remembered->region == target.region) return;
    remember(target.monitorDevice, target.region);
}

std::optional<AppWindows::RegionChoice> lastRegion() {
    if (!remembered) return std::nullopt;
    const auto monitor = findMonitor(remembered->device);
    if (!monitor || monitor->bounds.size() != remembered->monitor) return std::nullopt;
    return AppWindows::RegionChoice{remembered->device, remembered->region};
}

void focusPanel() {
    if (app().state().panelVisible) app().windows().showPanel(true);
}

void pickRegion() {
    const auto last = lastRegion();
    // Слой рисования перехватил бы мышь у выделения.
    if (app().state().drawing) app().execute(Command::ToggleDrawing);
    app().windows().pickRegion({}, last, [](std::optional<AppWindows::RegionChoice> choice) {
        if (choice) {
            remember(choice->monitorDevice, choice->region);
            app().selectSource(CaptureTarget::regionOn(choice->monitorDevice, choice->region));
        }
        focusPanel();
    });
}

void useLastRegion() {
    if (const auto last = lastRegion()) app().selectSource(CaptureTarget::regionOn(last->monitorDevice, last->region));
}

}  // namespace sk::picker
