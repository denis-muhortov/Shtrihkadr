#pragma once
// Поле ввода подписи поверх холста. Ctrl+Enter завершает, Esc отменяет; потеря фокуса не закрывает поле,
// чтобы меню цвета и размера применялись к набираемому тексту.
#include <functional>
#include <memory>
#include <string>

#include "../../core/ink/ink_model.h"
#include "editor_surface.h"

namespace sk {

class TextEntry : public std::enable_shared_from_this<TextEntry> {
public:
    static std::shared_ptr<TextEntry> create(std::shared_ptr<EditorSurface> const& surface, std::wstring_view id);

    bool active() const { return box_ != nullptr; }
    bool hasFocus() const;
    bool pending() const;  // набранное ещё не попало в снимок
    const InkStyle& style() const { return style_; }
    void begin(PointF at, const InkStyle& style);  // новая подпись; at — щелчок в пикселях картинки
    void edit(std::uint32_t shape);                // исправление готовой
    void restyle(const InkStyle& style);           // цвет и размер набираемого текста
    void commit();
    void cancel();
    void place();  // после смены масштаба или положения

private:
    TextEntry(std::shared_ptr<EditorSurface> const& surface, std::wstring_view id) : surface_(surface), id_(id) {}
    void open(const std::wstring& initial);
    std::wstring text() const;
    void close();

    std::weak_ptr<EditorSurface> surface_;
    std::wstring id_;
    winrt::Microsoft::UI::Xaml::Controls::TextBox box_{nullptr};
    InkStyle style_;
    PointF at_{};  // левый верхний угол подписи
    std::uint32_t shape_ = 0;
};

}  // namespace sk
