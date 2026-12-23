#pragma once
// Реализация RegionOverlay. Окна, отрисовка и итог — region_overlay.cpp, мышь и клавиатура — region_input.cpp.
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../engine/platform/monitors.h"
#include "../windows/views.h"
#include "region_identify.h"
#include "region_paint.h"

namespace sk {

inline constexpr UINT_PTR kRegionHintTimer = 1;

// Один монитор: своя рамка и, для снимка, свой стоп-кадр.
struct RegionScreen {
    MonitorInfo monitor;
    Image frozen;
    RegionSelection selection{SizeI{}};
    winrt::com_ptr<ID2D1Bitmap1> bitmap;
    winrt::com_ptr<ID2D1DeviceContext5> bitmapOwner;
    std::unique_ptr<OverlayWindow> window;

    float scale() const { return static_cast<float>(monitor.dpi) / 96.0f; }
    SizeI size() const { return monitor.bounds.size(); }
};

class RegionSession final : public RegionOverlay {
public:
    using Choice = AppWindows::RegionChoice;

    RegionSession() = default;
    ~RegionSession() override;

    void pick(std::vector<FrozenMonitor> frozen, std::optional<Choice> last,
              std::function<void(std::optional<Choice>)> done) override;
    void cancel() override { finish(std::nullopt); }
    void identify() override { numbers_.show(); }

private:
    // region_overlay.cpp
    void add(MonitorInfo monitor, Image frozen);
    RegionBarModel model(const RegionScreen& screen) const;
    std::optional<RegionItem> itemAt(const RegionScreen& screen, PointF at) const;
    bool lastFits(const RegionScreen& screen) const;
    void paint(int index, const OverlayFrame& frame);
    void refresh();
    void confirm();
    void finish(std::optional<Choice> choice);

    // region_input.cpp
    std::optional<LRESULT> message(int index, UINT message, WPARAM wParam, LPARAM lParam);
    PointI boundary(const RegionScreen& screen, LPARAM lParam) const;
    void activate(int index);
    void press(int index, LPARAM lParam);
    void move(int index, LPARAM lParam);
    void release(int index, LPARAM lParam);
    void run(RegionItem item);
    void key(WPARAM key);
    void character(wchar_t c);
    void cycle(int step);
    void showEdgeHint(const RegionScreen& screen);

    std::vector<RegionScreen> screens_;
    std::optional<Choice> last_;
    std::function<void(std::optional<Choice>)> done_;
    RegionEntry entry_;
    std::optional<RegionItem> hover_;
    std::optional<RegionItem> pressed_;
    PointF pointer_;
    int pointerScreen_ = -1;  // монитор под указателем
    int active_ = 0;
    int generation_ = 0;      // окна прежнего выделения молчат
    bool edgeHint_ = false;
    MonitorNumbers numbers_;
};

}  // namespace sk
