#include "pch.h"
#include "FrameCheckWindow.xaml.h"

#include <chrono>
#include <memory>
#include <utility>

#include "../../engine/render/compositor.h"
#include "../controls/ui_kit.h"
#include "../model/app_controller.h"
#include "../shell/standard_window.h"
#include "panel_lifetime.h"
#include "views.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using winrt::Windows::System::VirtualKey;

constexpr int kRefreshMs = 1000;

class FrameCheckWindowView final : public FrameCheckView {
public:
    FrameCheckWindowView();
    ~FrameCheckWindowView() override;
    void show(Image image, std::wstring problem, bool activate) override;
    bool isOpen() const override { return open_; }
    void close() override;

private:
    void listen();
    void changed(AppChange change);
    void remember();     // была ли запись и пауза: по этому окно закрывается само
    void greet();        // объявление диктору и начальный фокус, когда дерево уже загружено
    void rescale();      // кадр под размер области: расчёт в фоне, по одному
    void dropScaling();  // запоздавший результат не должен затереть то, что показано после него
    void syncTimer();
    void release();      // окно закрыто: кадр не держим

    winrt::com_ptr<winrt::Shtrihkadr::implementation::FrameCheckWindow> page_;
    std::unique_ptr<StandardWindow> window_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
    std::shared_ptr<const Image> source_;  // полный кадр: для пересчёта при смене размера окна
    double scale_ = 0;
    unsigned generation_ = 0;
    bool open_ = false;
    bool scaling_ = false, again_ = false;
    bool wasActive_ = false, wasPaused_ = false;
    bool announce_ = false, focus_ = false;
    int token_ = 0;
    Lifetime life_;
};

FrameCheckWindowView::FrameCheckWindowView() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::FrameCheckWindow>();
    StandardWindow::Options options;
    options.size = {720, 520};
    options.minimum = {480, 360};
    window_ = std::make_unique<StandardWindow>(*page_, L"Проверка кадра", options);
    theme_ = std::make_unique<ThemeLink>(page_->Root());
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->init(life_.wrap([this] { close(); }));
    timer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    timer_.Interval(std::chrono::milliseconds(kRefreshMs));
    timer_.Tick(life_.wrap([](auto&&, auto&&) { app().refreshFrameCheck(); }));
    listen();
    window_->closing = [this] {
        release();
        return true;
    };
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

FrameCheckWindowView::~FrameCheckWindowView() {
    app().unsubscribe(token_);
    life_.end();
    timer_.Stop();
    window_->closing = nullptr;
    window_->hide();
}

void FrameCheckWindowView::listen() {
    page_->Root().Loaded(life_.wrap([this](auto&&, auto&&) {
        // Перенос на монитор с другим масштабом не меняет логический размер области.
        page_->Root().XamlRoot().Changed(life_.wrap([this](auto&&, auto&&) {
            const auto root = page_->Root().XamlRoot();
            if (root && root.RasterizationScale() != scale_) rescale();
        }));
        app().post(life_.wrap([this] {
            rescale();
            greet();
        }));
    }));
    page_->Stage().SizeChanged(life_.wrap([this](auto&&, auto&&) { rescale(); }));
    page_->Root().KeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) {
        if (args.Key() != VirtualKey::Escape) return;
        args.Handled(true);
        close();
    }));
    // Окно, показанное без фокуса, получает его щелчком: тогда клавиатуре нужна отправная точка.
    page_->Activated(life_.wrap([this](auto&&, WindowActivatedEventArgs const& args) {
        const auto root = page_->Root().XamlRoot();
        if (open_ && root && args.WindowActivationState() != WindowActivationState::Deactivated &&
            !Input::FocusManager::GetFocusedElement(root))
            page_->focusDefault();
    }));
    // Свёртывание и восстановление: свёрнутому окну кадры не нужны.
    page_->AppWindow().Changed(life_.wrap([this](auto&&, auto&&) {
        const bool was = timer_.IsRunning();
        syncTimer();
        if (!was && timer_.IsRunning()) app().refreshFrameCheck();
    }));
}

void FrameCheckWindowView::show(Image image, std::wstring problem, bool activate) {
    const bool appearing = !open_;
    if (appearing) {
        wasActive_ = wasPaused_ = false;
        remember();
        page_->refreshActions();
    }
    if (!problem.empty()) {
        dropScaling();
        source_.reset();
        page_->showProblem(problem);
    } else if (!image.empty()) {
        source_ = std::make_shared<const Image>(std::move(image));
    }
    // Открытое окно обновляется на месте и поднимается только по просьбе.
    if (appearing || activate) window_->show(activate);
    open_ = true;
    rescale();
    syncTimer();
    announce_ = announce_ || appearing;
    focus_ = focus_ || activate;
    if (page_->Root().IsLoaded()) greet();
}

void FrameCheckWindowView::close() {
    if (!open_) return;
    release();
    window_->hide();
}

void FrameCheckWindowView::release() {
    open_ = false;
    announce_ = focus_ = false;
    timer_.Stop();
    dropScaling();
    source_.reset();
    page_->clearFrame();
}

void FrameCheckWindowView::greet() {
    if (!open_) return;
    if (std::exchange(focus_, false)) page_->focusDefault();
    if (std::exchange(announce_, false)) page_->announceShown();
}

void FrameCheckWindowView::remember() {
    const SessionState state = app().state().recorder.state;
    wasPaused_ = state == SessionState::Paused;
    wasActive_ = wasActive_ || wasPaused_ || state == SessionState::Recording;
}

void FrameCheckWindowView::changed(AppChange change) {
    if (!has(change, AppChange::Mode | AppChange::Settings)) return;
    if (open_ && has(change, AppChange::Mode)) {
        const PanelMode mode = app().state().mode;
        const bool resumed = wasPaused_ && app().state().recorder.state == SessionState::Recording;
        const bool ended = wasActive_ && (mode == PanelMode::Saving || mode == PanelMode::Ready);
        if (resumed || ended) {
            close();
            return;
        }
        remember();
    }
    page_->refreshActions();
    syncTimer();
}

void FrameCheckWindowView::rescale() {
    if (!open_ || !source_) return;
    const SizeI stage = page_->stageSize();
    if (stage.empty()) return;  // разметки ещё нет: придёт SizeChanged
    scale_ = page_->Root().XamlRoot().RasterizationScale();
    if (scaling_) {
        again_ = true;
        return;
    }
    scaling_ = true;
    again_ = false;
    const auto picture = std::make_shared<Image>();
    app().background([picture, source = source_, stage] { *picture = downscale(*source, stage); },
                     life_.wrap([this, picture, generation = generation_] {
                         if (generation != generation_) return;
                         scaling_ = false;
                         if (!picture->empty()) page_->showFrame(*picture);
                         if (again_) rescale();
                     }));
}

void FrameCheckWindowView::dropScaling() {
    ++generation_;
    scaling_ = again_ = false;
}

void FrameCheckWindowView::syncTimer() {
    const SessionState state = app().state().recorder.state;
    const bool live = open_ && window_->visible() && !IsIconic(window_->hwnd()) &&
                      (state == SessionState::Recording || state == SessionState::Paused);
    if (live == timer_.IsRunning()) return;
    if (live) timer_.Start();
    else timer_.Stop();
}

}  // namespace

std::unique_ptr<FrameCheckView> FrameCheckView::create() { return std::make_unique<FrameCheckWindowView>(); }

}  // namespace sk
