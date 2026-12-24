#include "pch.h"
#include "editor_shot.h"

#include <algorithm>
#include <vector>

#include "../model/app_controller.h"
#include "views.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;

constexpr int kCascadeStep = 28;

class ShotEditor final : public ShotEditorView {
public:
    void open(PendingShot shot, std::function<void()> closed) override {
        auto it = std::find_if(sessions_.begin(), sessions_.end(), [](const auto& s) { return !s->isOpen(); });
        if (it == sessions_.end()) {
            sessions_.push_back(ShotSession::create(static_cast<int>(sessions_.size())));
            it = std::prev(sessions_.end());
            (*it)->suspend(locked_);
        }
        (*it)->open(std::move(shot), std::move(closed));
    }

    std::size_t unsaved() const override {
        return static_cast<std::size_t>(
            std::count_if(sessions_.begin(), sessions_.end(), [](const auto& s) { return s->lost(); }));
    }
    void raise() override {
        for (const auto& session : sessions_) session->raise();
    }
    void suspend(bool hidden) override {
        locked_ = hidden;
        for (const auto& session : sessions_) session->suspend(hidden);
    }

private:
    std::vector<std::shared_ptr<ShotSession>> sessions_;
    bool locked_ = false;
};

}  // namespace

std::unique_ptr<ShotEditorView> ShotEditorView::create() { return std::make_unique<ShotEditor>(); }

std::shared_ptr<ShotSession> ShotSession::create(int cascade) {
    auto session = std::shared_ptr<ShotSession>(new ShotSession(cascade));
    session->build();
    return session;
}

ShotSession::~ShotSession() {
    // Завершение программы: closed не зовётся, окно просто прячется.
    if (window_) {
        window_->closing = nullptr;
        window_->hide();
    }
}

void ShotSession::build() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::ShotEditorWindow>();
    StandardWindow::Options options;
    options.size = {1000, 720};
    options.minimum = {760, 520};
    window_ = std::make_unique<StandardWindow>(*page_, L"Разметка снимка", options);
    surface_ = EditorSurface::create(L"ShotCanvas",
                                     L"Снимок. Стрелки двигают выбранное, Ctrl меняет размер, Delete удаляет, "
                                     L"Page Up и Page Down выбирают участок");
    page_->CanvasHost().Child(surface_->canvas().element());
    entry_ = TextEntry::create(surface_, L"ShotTextInput");
    wireChrome();
    wireSurface();
    theme_ = std::make_unique<ThemeLink>(page_->Root(), [weak = weak_from_this()] {
        if (const auto self = weak.lock()) self->surface_->canvas().refreshTheme();
    });
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    // Без фокуса внутри страницы сочетания не работают.
    page_->Root().Loaded([weak = weak_from_this()](auto&&, auto&&) {
        if (const auto self = weak.lock()) self->surface_->canvas().focus();
    });
    window_->closing = [weak = weak_from_this()] {
        if (const auto self = weak.lock()) self->requestClose();
        return false;  // окно прячет finish()
    };
}

void ShotSession::open(PendingShot shot, std::function<void()> closed) {
    ++generation_;
    closed_ = std::move(closed);
    captured_ = shot.source != TargetKind::None;  // «Разметить копию»: исходный файл уже на диске
    exported_ = busy_ = false;
    exportError_.reset();
    lent_ = nullptr;
    status_.clear();
    gate_ = ReviewGate(shot.rule);
    maskRevision_ = seenRevision_ = 0;
    styles_.load(app().settings().ink, static_cast<float>(shot.geometry.dpi ? shot.geometry.dpi : 96u) / 96.0f);
    page_->Title(gate_.required() ? L"Проверка снимка" : L"Разметка снимка");
    page_->Reviewed().IsChecked(false);
    page_->NothingToHide().IsChecked(false);

    const auto source = std::make_shared<const Image>(std::move(shot.image));
    MaskSet masks;
    masks.masks = std::move(shot.masks);
    GeometryKey geometry = shot.geometry;
    geometry.size = source->size;
    masks.verified = geometry;
    const EditorTool tool = gate_.rule() == ShotRule::ReviewFromScratch ? EditorTool::Plate
                            : gate_.rule() == ShotRule::ReviewWithMasks ? EditorTool::Select
                                                                        : EditorTool::Pen;
    open_ = true;
    surface_->load(source, std::move(masks), geometry, tool);
    if (cover_.admit()) present();
}

void ShotSession::present() {
    window_->show();
    if (!std::exchange(placed_, true) && cascade_ > 0) {
        RECT rect{};
        GetWindowRect(window_->hwnd(), &rect);
        const int offset = kCascadeStep * (cascade_ % 8);
        SetWindowPos(window_->hwnd(), nullptr, rect.left + offset, rect.top + offset, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    surface_->canvas().focus();
    if (gate_.required())
        ui::announce(page_->ReviewTitle(), std::wstring_view{page_->ReviewTitle().Text()}, true);
}

void ShotSession::raise() {
    if (open_ && !cover_.locked()) window_->show();
}

void ShotSession::suspend(bool hidden) {
    if (hidden) {
        dismissQuestion();
        cover_.lock(window_->hwnd());
    } else if (cover_.unlock(window_->hwnd())) {
        present();
    }
}

void ShotSession::dismissQuestion() {
    ++question_;
    if (const auto dialog = std::exchange(dialog_, nullptr)) dialog.Hide();
}

void ShotSession::finish() {
    if (!open_) return;
    open_ = false;
    ++generation_;
    cover_.forget();
    lent_ = nullptr;
    dismissQuestion();
    entry_->cancel();
    surface_->unload();  // кадр освобождается
    window_->hide();
    if (const auto closed = std::exchange(closed_, nullptr)) closed();
}

}  // namespace sk
