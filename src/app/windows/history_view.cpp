#include "pch.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "../../core/base/text.h"
#include "../shell/standard_window.h"
#include "HistoryWindow.xaml.h"
#include "history_row.h"
#include "history_thumbs.h"
#include "panel_lifetime.h"
#include "views.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using Rows = std::vector<std::shared_ptr<recent::HistoryRow>>;

std::shared_ptr<recent::HistoryRow> findRow(const Rows& rows, const std::string& path) {
    const auto found =
        std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row->item().path == path; });
    return found == rows.end() ? nullptr : *found;
}

class HistoryWindowView final : public HistoryView {
public:
    HistoryWindowView();
    ~HistoryWindowView() override;
    void show() override;

private:
    void changed(AppChange change);
    void repaint();
    void rebuild();
    void arrange(const Rows& rows);
    std::shared_ptr<recent::HistoryRow> makeRow(const HistoryItem& item);
    void checkFiles();
    void release();  // окно закрыто: карточки и картинки не держим

    winrt::com_ptr<winrt::Shtrihkadr::implementation::HistoryWindow> page_;
    std::unique_ptr<StandardWindow> window_;
    std::unique_ptr<ThemeLink> theme_;
    std::unique_ptr<ui::TouchLink> touch_;
    std::shared_ptr<recent::Thumbnails> thumbnails_ = std::make_shared<recent::Thumbnails>();
    Rows rows_;
    HistoryFilter filter_ = HistoryFilter::All;
    bool open_ = false;
    int generation_ = 0;  // проверка наличия файлов
    int token_ = 0;
    Lifetime life_;
};

HistoryWindowView::HistoryWindowView() {
    page_ = winrt::make_self<winrt::Shtrihkadr::implementation::HistoryWindow>();
    StandardWindow::Options options;
    options.size = {760, 600};
    options.minimum = {600, 420};
    window_ = std::make_unique<StandardWindow>(*page_, L"Штрихкадр · Последние файлы", options);
    theme_ = std::make_unique<ThemeLink>(page_->Root());
    touch_ = std::make_unique<ui::TouchLink>(page_->Root());
    page_->init(life_.wrap([this](HistoryFilter filter) {
        filter_ = filter;
        rebuild();
        checkFiles();
        page_->Scroller().ChangeView(nullptr, 0.0, nullptr, true);
    }));
    // Кисти из кода берут тему элемента, а она известна только после загрузки дерева.
    const auto painted = life_.wrap([this](auto&&, auto&&) { repaint(); });
    page_->Root().Loaded(painted);
    page_->Root().ActualThemeChanged(painted);
    // Файлы могли переместить в Проводнике, пока окно было позади.
    page_->Activated(life_.wrap([this](auto&&, WindowActivatedEventArgs const& args) {
        if (open_ && args.WindowActivationState() != WindowActivationState::Deactivated) checkFiles();
    }));
    window_->closing = [this] {
        release();
        return true;
    };
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

HistoryWindowView::~HistoryWindowView() {
    app().unsubscribe(token_);
    life_.end();
    window_->closing = nullptr;
}

void HistoryWindowView::show() {
    window_->show();
    const bool opening = !open_;
    open_ = true;
    page_->showFilter(filter_);
    page_->paintBrand();
    rebuild();
    checkFiles();
    if (opening) page_->focusFilter(filter_);
}

void HistoryWindowView::release() {
    open_ = false;
    ++generation_;
    page_->List().Children().Clear();
    rows_.clear();
    thumbnails_->clear();
}

void HistoryWindowView::changed(AppChange change) {
    if (!open_) return;
    if (has(change, AppChange::Theme)) repaint();
    if (!has(change, AppChange::History) && !has(change, AppChange::Settings)) return;
    rebuild();
    if (has(change, AppChange::History)) checkFiles();
}

void HistoryWindowView::repaint() {
    if (!open_) return;
    page_->paintBrand();
    for (const auto& row : rows_) row->paint();
}

std::shared_ptr<recent::HistoryRow> HistoryWindowView::makeRow(const HistoryItem& item) {
    recent::RowContext context;
    context.window = window_->hwnd();
    context.root = page_->Root();
    auto row = recent::HistoryRow::create(item, context);
    thumbnails_->request(item, [weak = std::weak_ptr(row)](recent::Thumbnails::Picture const& picture) {
        if (const auto target = weak.lock()) target->setPicture(picture);
    });
    return row;
}

void HistoryWindowView::rebuild() {
    const auto items = app().history().list(filter_);
    std::shared_ptr<recent::HistoryRow> focused;
    std::size_t place = 0;
    for (std::size_t i = 0; i < rows_.size() && !focused; ++i) {
        if (!rows_[i]->hasFocus()) continue;
        focused = rows_[i];
        place = i;
    }

    Rows next;
    for (const HistoryItem& item : items) {
        auto row = findRow(rows_, item.path);
        if (row) row->update(item);
        else row = makeRow(item);
        next.push_back(std::move(row));
    }
    const auto xaml = page_->Root().XamlRoot();
    const auto element = xaml && focused ? Input::FocusManager::GetFocusedElement(xaml).try_as<UIElement>() : nullptr;
    arrange(next);
    rows_ = std::move(next);
    // Окно может неделями стоять открытым: миниатюры файлов, выпавших из истории, не нужны.
    thumbnails_->keep(app().history().list(HistoryFilter::All));
    page_->showEmpty(filter_, rows_.empty(), app().settings().historyEnabled);

    if (!focused) return;
    page_->List().UpdateLayout();
    if (std::find(rows_.begin(), rows_.end(), focused) != rows_.end()) {
        if (element && !focused->hasFocus()) element.Focus(FocusState::Programmatic);  // карточка переехала
    } else if (rows_.empty()) {
        page_->focusFilter(filter_);
    } else {
        rows_[std::min(place, rows_.size() - 1)]->focus();
    }
}

// Переставляет только то, что изменилось: прокрутка и фокус остальных карточек не сбиваются.
void HistoryWindowView::arrange(const Rows& rows) {
    const auto children = page_->List().Children();
    for (std::uint32_t i = children.Size(); i-- > 0;) {
        const bool kept = std::any_of(rows.begin(), rows.end(),
                                      [&](const auto& row) { return row->element() == children.GetAt(i); });
        if (!kept) children.RemoveAt(i);
    }
    std::uint32_t at = 0;
    for (const auto& row : rows) {
        const UIElement element = row->element();
        if (at >= children.Size() || children.GetAt(at) != element) {
            std::uint32_t old = 0;
            if (children.IndexOf(element, old)) children.RemoveAt(old);
            children.InsertAt(at, element);
        }
        ++at;
    }
}

void HistoryWindowView::checkFiles() {
    const int generation = ++generation_;
    const auto paths = std::make_shared<std::vector<std::string>>();
    for (const auto& row : rows_) paths->push_back(row->item().path);
    const auto lost = std::make_shared<std::vector<std::string>>();
    const auto found = std::make_shared<std::vector<std::string>>();
    // Сетевой диск может отвечать долго, поэтому не в потоке интерфейса.
    app().backgroundFiles(
        [paths, lost, found] {
            for (const auto& path : *paths) {
                std::error_code ignored;
                (std::filesystem::exists(pathFromUtf8(path), ignored) ? found : lost)->push_back(path);
            }
        },
        life_.wrap([this, lost, found, generation] {
            if (generation != generation_) return;
            for (const auto& path : *found) {
                if (const auto row = findRow(rows_, path)) row->setMissing(false);
            }
            for (const auto& path : *lost) {
                if (const auto row = findRow(rows_, path)) row->setMissing(true);
            }
        }));
}

}  // namespace

std::unique_ptr<HistoryView> HistoryView::create() { return std::make_unique<HistoryWindowView>(); }

}  // namespace sk
