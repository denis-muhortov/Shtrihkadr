#pragma once
// Одно окно проверки и разметки снимка. Окна не уничтожаются: освободившееся берёт следующий снимок.
// editor_shot.cpp — окно и жизнь снимка, editor_shot_ui.cpp — инструменты и клавиши,
// editor_shot_refresh.cpp — вид по состоянию, editor_shot_export.cpp — сохранение, копирование и закрытие.
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "../../core/ui/shot_export.h"
#include "../model/app_controller.h"
#include "../shell/standard_window.h"
#include "ShotEditorWindow.xaml.h"
#include "editor_cover.h"
#include "editor_options.h"
#include "editor_styles.h"
#include "editor_surface.h"
#include "editor_text_entry.h"
#include "editor_tool_strip.h"

namespace sk {

class ShotSession : public std::enable_shared_from_this<ShotSession> {
public:
    // cascade — номер окна: одновременно открытые снимки не закрывают друг друга целиком.
    static std::shared_ptr<ShotSession> create(int cascade);
    ~ShotSession();

    bool isOpen() const { return open_; }
    void open(PendingShot shot, std::function<void()> closed);
    bool lost() const;  // закрытие потеряет кадр или правки
    void raise();
    void suspend(bool hidden);

private:
    explicit ShotSession(int cascade) : cascade_(cascade) {}
    void build();
    void present();
    void wireChrome();
    void wireSurface();

    void refresh();
    void refreshOptions();
    void refreshReview();
    void say(std::wstring message, bool important = false);
    bool key(winrt::Windows::System::VirtualKey code);
    void escape();
    void pick(EditorTool tool);
    void history(bool redo);
    void clearDrawings();
    void removeSelected();
    void setColor(std::uint32_t argb);
    void setWidth(int logical);
    void setFilled(bool on);
    void setFontSize(int logical);
    void restyle(const InkStyle& style);
    void applyCrop();
    void addMask();
    void cycleMask(int direction);  // Page Up и Page Down
    bool startCrop();               // рамка обрезки для клавиатуры
    void placeText();
    std::optional<InkTool> styleTool() const;

    bool allowed() const;
    std::wstring blockedReason() const;
    void exportShot(bool copy);
    void send(Image image, ShotExport::Reply reply);
    void sent(const ShotExport::Reply& reply);
    bool busy() const { return exports_.busy(); }
    bool holdsExportKey(winrt::Windows::System::VirtualKey code) const;
    void retry();
    void requestClose();
    void dismissQuestion();
    void finish();

    winrt::com_ptr<winrt::Shtrihkadr::implementation::ShotEditorWindow> page_;
    std::unique_ptr<StandardWindow> window_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    std::shared_ptr<EditorSurface> surface_;
    std::shared_ptr<TextEntry> entry_;
    std::shared_ptr<OptionsBar> options_;
    std::shared_ptr<ToolStrip> strip_;
    winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};

    EditorStyles styles_;
    ReviewGate gate_{ShotRule::ExportNow};
    std::function<void()> closed_;
    winrt::Microsoft::UI::Xaml::Controls::Control lent_{nullptr};  // фокус, отданный холсту на время экспорта
    winrt::Microsoft::UI::Xaml::FocusState lentState_{};           // с клавиатуры — вернётся вместе с рамкой
    std::optional<Error> exportError_;
    std::wstring status_;
    std::uint64_t maskRevision_ = 0;
    std::uint64_t seenRevision_ = 0;
    std::uint64_t generation_ = 0;  // ответы для прежнего снимка отбрасываются
    std::uint64_t question_ = 0;    // ответ на убранный вопрос не действует
    ShotExport exports_;
    SessionCover cover_;
    int cascade_ = 0;
    bool placed_ = false;
    bool open_ = false;
    bool captured_ = false;  // снимок есть только в памяти, пока его не сохранят или не скопируют
};

}  // namespace sk
