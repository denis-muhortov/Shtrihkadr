#pragma once
// Окно «Скрыть участок». editor_mask.cpp — окно и результат, editor_mask_ui.cpp — действия и клавиши.
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "../model/app_controller.h"
#include "../shell/standard_window.h"
#include "MaskEditorWindow.xaml.h"
#include "editor_cover.h"
#include "editor_mask_list.h"
#include "editor_surface.h"

namespace sk {

inline constexpr const wchar_t* kRecordingEnded = L"Запись закончена. Маски пригодятся для следующей.";

class MaskSession : public std::enable_shared_from_this<MaskSession> {
public:
    using Done = std::function<void(std::optional<MaskSet>)>;
    static std::shared_ptr<MaskSession> create();
    ~MaskSession();

    void open(Image frame, GeometryKey geometry, MaskSet current, Done done);
    void cancel() { finish(std::nullopt); }  // прежние маски остаются
    void raise();
    void settle();  // запись закончена
    void suspend(bool hidden);

private:
    MaskSession() = default;
    void build();
    void present();
    void wireChrome();
    void refresh();
    bool key(winrt::Windows::System::VirtualKey code);
    void escape();
    void pickKind(MaskKind kind);
    void select(std::uint32_t id);
    void add();
    void cycleMask(int direction);  // Page Up и Page Down
    void removeSelected();
    void confirmRemoveAll();
    void apply();
    bool changed() const;  // черновик отличается от прежних масок или участок ещё тянут
    void requestClose();   // крестик окна
    void dismissQuestion();
    void finish(std::optional<MaskSet> result);

    winrt::com_ptr<winrt::Shtrihkadr::implementation::MaskEditorWindow> page_;
    std::unique_ptr<StandardWindow> window_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    std::shared_ptr<EditorSurface> surface_;
    std::shared_ptr<MaskList> list_;
    winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};

    Done done_;
    std::vector<Mask> before_;
    std::uint64_t generation_ = 0;
    std::uint64_t question_ = 0;  // ответ на убранный вопрос не действует
    SessionCover cover_;
    PanelMode mode_ = PanelMode::Ready;
    int token_ = 0;
    bool ended_ = false;  // запись закончилась при открытом черновике
};

}  // namespace sk
