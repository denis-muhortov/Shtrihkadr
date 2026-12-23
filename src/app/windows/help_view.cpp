#include "pch.h"

#include <memory>

#include "HelpWindow.xaml.h"

#include "../controls/ui_kit.h"
#include "../shell/standard_window.h"
#include "panel_lifetime.h"
#include "views.h"

namespace sk {
namespace {

class HelpWindowView final : public HelpView {
public:
    HelpWindowView();
    ~HelpWindowView() override;
    void show() override;

private:
    void changed(AppChange change);

    winrt::com_ptr<winrt::Shtrihkadr::implementation::HelpWindow> page_;
    std::unique_ptr<StandardWindow> window_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    int token_ = 0;
    Lifetime life_;
};

HelpWindowView::HelpWindowView() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::HelpWindow>();
    StandardWindow::Options options;
    options.size = {640, 600};
    options.minimum = {480, 400};
    window_ = std::make_unique<StandardWindow>(*page_, L"Штрихкадр · Справка", options);
    theme_ = std::make_unique<ThemeLink>(page_->Root());
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->init();
    // Цвет одноцветного логотипа зависит от темы элемента, а она известна после загрузки дерева.
    const auto repaint = life_.wrap([this](auto&&, auto&&) { page_->paintBrand(); });
    page_->Root().Loaded(repaint);
    page_->Root().ActualThemeChanged(repaint);
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

HelpWindowView::~HelpWindowView() {
    app().unsubscribe(token_);
    life_.end();
}

void HelpWindowView::show() {
    page_->showKeys();  // занятость сочетаний могла измениться
    window_->show();
    page_->Scroller().ChangeView(nullptr, 0.0, nullptr, true);
    page_->Scroller().Focus(winrt::Microsoft::UI::Xaml::FocusState::Programmatic);
}

void HelpWindowView::changed(AppChange change) {
    if (has(change, AppChange::Theme)) page_->paintBrand();
    if (has(change, AppChange::Settings)) page_->showKeys();
}

}  // namespace

std::unique_ptr<HelpView> HelpView::create() { return std::make_unique<HelpWindowView>(); }

}  // namespace sk
