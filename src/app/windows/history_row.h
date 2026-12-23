#pragma once
#include <windows.h>

#include <memory>
#include <string>

#include "../../core/files/history.h"
#include "../controls/ui_kit.h"

namespace sk::recent {

namespace mux = winrt::Microsoft::UI::Xaml;

struct RowContext {
    HWND window = nullptr;               // владелец диалога «Найти»
    mux::FrameworkElement root{nullptr};  // тема кистей и XamlRoot для подтверждения
};

// Карточка одного результата: миниатюра, сведения, действия и переименование на месте.
class HistoryRow : public std::enable_shared_from_this<HistoryRow> {
public:
    static std::shared_ptr<HistoryRow> create(const HistoryItem& item, const RowContext& context);

    const HistoryItem& item() const { return item_; }
    mux::Controls::Border const& element() const { return card_; }
    void update(const HistoryItem& item);  // тот же путь, другие сведения
    void setMissing(bool missing);
    void setPicture(mux::Media::ImageSource const& picture);
    void paint();  // кисти из кода: после смены темы
    bool hasFocus() const;
    void focus();

private:
    HistoryRow(HistoryItem item, RowContext context);

    void build();
    mux::Controls::Grid buildPicture();
    mux::Controls::StackPanel buildInfo();
    void buildActions();
    mux::Controls::Button moreButton();
    void find();
    void startRename();
    void commitRename();
    void endRename();

    HistoryItem item_;
    RowContext context_;
    std::wstring name_;
    bool missing_ = false;
    mux::Controls::Border card_{nullptr};
    mux::Controls::Grid frame_{nullptr};
    mux::Controls::Image picture_{nullptr};
    mux::Controls::TextBlock title_{nullptr};
    mux::Controls::TextBlock details_{nullptr};
    mux::Controls::StackPanel lost_{nullptr};
    mux::Controls::Grid editor_{nullptr};
    mux::Controls::TextBox input_{nullptr};
    mux::Controls::TextBlock problem_{nullptr};
    mux::Controls::StackPanel actions_{nullptr};
    mux::Controls::StackPanel recovery_{nullptr};
    mux::Controls::Button open_{nullptr};
    mux::Controls::Button more_{nullptr};
    mux::Controls::Button find_{nullptr};
};

}  // namespace sk::recent
