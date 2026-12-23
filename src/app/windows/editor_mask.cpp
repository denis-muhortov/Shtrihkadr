#include "pch.h"
#include "editor_mask.h"

#include "views.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;

class MaskWindow final : public MaskEditorView {
public:
    void open(Image frame, GeometryKey geometry, MaskSet current,
              std::function<void(std::optional<MaskSet>)> done) override {
        if (!session_) session_ = MaskSession::create();
        session_->open(std::move(frame), geometry, std::move(current), std::move(done));
    }

    void close() override {
        if (session_) session_->cancel();
    }

private:
    std::shared_ptr<MaskSession> session_;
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
    surface_ = EditorSurface::create(L"MaskCanvas", L"Кадр источника. Стрелки двигают участок, Ctrl меняет размер");
    page_->CanvasHost().Child(surface_->canvas().element());
    const auto weak = weak_from_this();
    list_ = MaskList::create(page_->Items(), [weak](std::uint32_t id) {
        if (const auto self = weak.lock()) self->select(id);
    });
    wireChrome();
    theme_ = std::make_unique<ThemeLink>(page_->Root(), [weak] {
        if (const auto self = weak.lock()) self->surface_->canvas().refreshTheme();
    });
    page_->Root().Loaded([weak](auto&&, auto&&) {
        if (const auto self = weak.lock()) self->surface_->canvas().focus();
    });
    window_->closing = [weak] {
        if (const auto self = weak.lock()) self->cancel();
        return false;  // окно прячет finish()
    };
    // Запись могла начаться или закончиться, пока окно открыто.
    token_ = app().subscribe([weak](AppChange change) {
        const auto self = weak.lock();
        if (self && has(change, AppChange::Mode))
            self->page_->Recorded().Visibility(app().state().mode == PanelMode::Ready ? mux::Visibility::Collapsed
                                                                                       : mux::Visibility::Visible);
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
    window_->show();
    surface_->canvas().focus();
}

void MaskSession::finish(std::optional<MaskSet> result) {
    if (!done_) return;
    const auto done = std::exchange(done_, nullptr);
    if (const auto dialog = std::exchange(dialog_, nullptr)) dialog.Hide();
    list_->clear();
    surface_->unload();  // кадр источника освобождается
    window_->hide();
    done(std::move(result));
}

}  // namespace sk
