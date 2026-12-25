#include "pch.h"
#include "window_host.h"

#include "../overlay/source_frame.h"
#include "../windows/views.h"

namespace sk {
namespace {

// Окно создаётся при первом обращении: запуск с входом в Windows не должен ждать настроек и редактора.
template <class View>
class Lazy {
public:
    View& operator*() {
        if (!view_) view_ = View::create();
        return *view_;
    }
    View* existing() const { return view_.get(); }

private:
    std::unique_ptr<View> view_;
};

class WindowHost final : public AppWindows {
public:
    void showPanel(bool activate) override { (*panel_).show(activate); }
    void hidePanel() override {
        if (picker_.existing()) (*picker_).close();
        (*panel_).hide();
    }
    void leavePanel() override {
        if (panel_.existing()) (*panel_).leave();
    }
    void showSourcePicker() override {
        if (panel_.existing()) (*panel_).closeMenus();
        (*picker_).show();
    }
    void closePopups() override {
        if (panel_.existing()) (*panel_).closeMenus();
        if (picker_.existing()) (*picker_).closeTabs();
    }
    void showCard(CardContent card) override { (*cards_).show(std::move(card)); }
    void closeCard(const std::string& tag) override {
        if (cards_.existing()) (*cards_).close(tag);
    }
    void showSettings(int section) override {
        closeResults();
        (*settings_).show(static_cast<SettingsSection>(section));
    }
    void showHistory() override {
        closeResults();
        (*history_).show();
    }
    void showHelp() override {
        closeResults();
        (*help_).show();
    }
    void showPalette(bool visible) override {
        if (visible || palette_.existing()) (*palette_).setVisible(visible);
    }
    void pickRegion(std::vector<FrozenMonitor> frozen, std::optional<RegionChoice> last,
                    std::function<void(std::optional<RegionChoice>)> done) override {
        ++picks_;
        holdOutline();
        (*region_).pick(std::move(frozen), std::move(last),
                        [this, done = std::move(done)](std::optional<RegionChoice> choice) {
                            --picks_;
                            holdOutline();
                            done(std::move(choice));
                        });
    }
    void pickMonitor(std::function<void(std::optional<std::wstring>)> done) override {
        (*picker_).pickMonitor(std::move(done));
    }
    void pickWindow(std::function<void(HWND)> done) override { (*picker_).pickWindow(std::move(done)); }
    void identifyMonitors() override { (*region_).identify(); }
    void editShot(PendingShot shot, std::function<void()> closed) override {
        closeResults();
        (*shots_).open(std::move(shot), std::move(closed));
    }
    void editVideoMasks(Image frame, GeometryKey geometry, MaskSet current,
                        std::function<void(std::optional<MaskSet>)> done) override {
        closeResults();
        (*masks_).open(std::move(frame), geometry, std::move(current), std::move(done));
    }
    void raiseMaskEditor() override {
        if (masks_.existing()) (*masks_).raise();
    }
    void settleMaskEditor() override {
        if (masks_.existing()) (*masks_).settle();
    }
    std::size_t unsavedShots() const override { return shots_.existing() ? shots_.existing()->unsaved() : 0; }
    void raiseShotEditors() override {
        if (shots_.existing()) (*shots_).raise();
    }
    void showFrameCheck(Image image, std::wstring problem, bool activate) override {
        (*frame_).show(std::move(image), std::move(problem), activate);
    }
    bool frameCheckOpen() const override { return frame_.existing() && frame_.existing()->isOpen(); }
    void closeFrameCheck() override {
        if (frame_.existing()) (*frame_).close();
    }
    void setAway(bool away) override {
        away_ = away;
        holdOutline();
        if (away) {
            closePopups();
            if (picker_.existing()) (*picker_).close();
            if (region_.existing()) (*region_).cancel();
            closeFrameCheck();
        }
        if (shots_.existing()) (*shots_).suspend(away);
        if (masks_.existing()) (*masks_).suspend(away);
    }
    HWND panelHandle() const override { return panel_.existing() ? panel_.existing()->handle() : nullptr; }
    RectI panelRect() const override { return panel_.existing() ? panel_.existing()->rect() : RectI{}; }

private:
    // Карточки стоят поверх окон, а результат остаётся в «Последних файлах».
    void closeResults() {
        if (cards_.existing()) (*cards_).closeResults();
    }

    // Рамка источника прячется на время выделения и блокировки. Ответ выделения приходит отложенно, и отменённое
    // вернуло бы рамку поверх нового: поэтому счётчик, а не признак.
    void holdOutline() {
        if (outline_) outline_->suspend(picks_ > 0 || away_);
    }

    int picks_ = 0;
    bool away_ = false;
    Lazy<PanelView> panel_;
    Lazy<SourcePickerView> picker_;
    Lazy<CardStackView> cards_;
    Lazy<SettingsView> settings_;
    Lazy<HistoryView> history_;
    Lazy<HelpView> help_;
    Lazy<PaletteView> palette_;
    Lazy<RegionOverlay> region_;
    Lazy<ShotEditorView> shots_;
    Lazy<MaskEditorView> masks_;
    Lazy<FrameCheckView> frame_;
    std::unique_ptr<SourceHighlight> outline_ = SourceHighlight::create();  // последним: уходит первым
};

}  // namespace

std::unique_ptr<AppWindows> createWindowHost() { return std::make_unique<WindowHost>(); }

}  // namespace sk
