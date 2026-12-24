#include "pch.h"
#include "editor_mask.h"

#include "editor_controls.h"
#include "views.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;

class MaskWindow final : public MaskEditorView {
public:
    void open(Image frame, GeometryKey geometry, MaskSet current,
              std::function<void(std::optional<MaskSet>)> done) override {
        if (!session_) {
            session_ = MaskSession::create();
            session_->suspend(locked_);
        }
        session_->open(std::move(frame), geometry, std::move(current), std::move(done));
    }

    void raise() override {
        if (session_) session_->raise();
    }
    void settle() override {
        if (session_) session_->settle();
    }
    void suspend(bool hidden) override {
        locked_ = hidden;
        if (session_) session_->suspend(hidden);
    }

private:
    std::shared_ptr<MaskSession> session_;
    bool locked_ = false;
};

}  // namespace

std::unique_ptr<MaskEditorView> MaskEditorView::create() { return std::make_unique<MaskWindow>(); }

std::shared_ptr<MaskSession> MaskSession::create() {
    auto session = std::shared_ptr<MaskSession>(new MaskSession());
    session->build();
    return session;
}

MaskSession::~MaskSession() {
    app().unsubscribe(token_);
    if (window_) {
        window_->closing = nullptr;
        window_->hide();
    }
}

void MaskSession::build() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::MaskEditorWindow>();
    StandardWindow::Options options;
    options.size = {1040, 700};
    options.minimum = {760, 520};
    window_ = std::make_unique<StandardWindow>(*page_, L"Скрыть участок", options);
    surface_ = EditorSurface::create(L"MaskCanvas",
                                     L"Кадр источника. Стрелки двигают участок, Ctrl меняет размер, "
                                     L"Page Up и Page Down выбирают участок");
    page_->CanvasHost().Child(surface_->canvas().element());
    const auto weak = weak_from_this();
    list_ = MaskList::create(page_->Items(), [weak](std::uint32_t id) {
        if (const auto self = weak.lock()) self->select(id);
    });
    wireChrome();
    theme_ = std::make_unique<ThemeLink>(page_->Root(), [weak] {
        if (const auto self = weak.lock()) self->surface_->canvas().refreshTheme();
    });
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->Root().Loaded([weak](auto&&, auto&&) {
        if (const auto self = weak.lock()) self->surface_->canvas().focus();
    });
    window_->closing = [weak] {
        if (const auto self = weak.lock()) self->requestClose();
        return false;  // окно прячет finish()
    };
    // Запись могла начаться или закончиться, пока окно открыто.
    token_ = app().subscribe([weak](AppChange change) {
        const auto self = weak.lock();
        if (!self || !has(change, AppChange::Mode)) return;
        const PanelMode mode = app().state().mode;
        self->page_->Recorded().Visibility(mode == PanelMode::Ready ? mux::Visibility::Collapsed
                                                                    : mux::Visibility::Visible);
        // Новая запись: сообщение о прежней больше не нужно.
        if (std::exchange(self->mode_, mode) == PanelMode::Ready && mode != PanelMode::Ready &&
            std::exchange(self->ended_, false))
            self->refresh();
    });
}

void MaskSession::open(Image frame, GeometryKey geometry, MaskSet current, Done done) {
    const std::uint64_t mine = ++generation_;
    finish(std::nullopt);                    // прежний запрос завершается отменой
    if (generation_ != mine) return;         // его обработчик уже открыл окно заново
    done_ = std::move(done);
    before_ = current.masks;
    page_->SourceChanged().Visibility(current.active() && current.verified != geometry ? mux::Visibility::Visible
                                                                                       : mux::Visibility::Collapsed);
    page_->ShowSource().IsChecked(false);
    const auto source = std::make_shared<const Image>(std::move(frame));
    surface_->load(source, std::move(current), geometry, EditorTool::Plate);
    if (cover_.admit()) present();
}

void MaskSession::present() {
    window_->show();
    surface_->canvas().focus();
}

void MaskSession::raise() {
    if (!done_ || cover_.locked()) return;
    window_->show();
    if (!dialog_) surface_->canvas().focus();
}

void MaskSession::suspend(bool hidden) {
    if (hidden) {
        dismissQuestion();
        cover_.lock(window_->hwnd());
    } else if (cover_.unlock(window_->hwnd())) {
        present();
    }
}

bool MaskSession::changed() const {
    return surface_->loaded() && (surface_->gesture().active() || surface_->model().masks() != before_);
}

void MaskSession::settle() {
    if (!done_) return;
    if (!changed()) {
        cancel();
        return;
    }
    ended_ = true;
    refresh();
    ui::announce(page_->Status(), kRecordingEnded);
}

void MaskSession::requestClose() {
    if (!done_ || cover_.locked()) return;
    surface_->gesture().cancel();
    surface_->update();
    if (!changed()) {
        cancel();
        return;
    }
    window_->show();  // закрытие с панели задач приходит и к свёрнутому окну: вопрос должен быть виден
    if (dialog_) return;
    dialog_ = confirmDialog(page_->Root(), L"Закрыть без изменений?", L"Новые участки не будут скрыты.", L"Закрыть",
                            [weak = weak_from_this(), question = ++question_](bool yes) {
                                const auto self = weak.lock();
                                if (!self || self->question_ != question) return;
                                self->dialog_ = nullptr;
                                if (yes) self->cancel();
                            });
}

void MaskSession::dismissQuestion() {
    ++question_;
    if (const auto dialog = std::exchange(dialog_, nullptr)) dialog.Hide();
}

void MaskSession::finish(std::optional<MaskSet> result) {
    if (!done_) return;
    const auto done = std::exchange(done_, nullptr);
    cover_.forget();
    dismissQuestion();
    ended_ = false;
    list_->clear();
    surface_->unload();  // кадр источника освобождается
    window_->hide();
    done(std::move(result));
}

}  // namespace sk
