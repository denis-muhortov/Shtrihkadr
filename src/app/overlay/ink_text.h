#pragma once
// Набираемая подпись: строка и положение каретки, без окна.
#include <cstdint>
#include <string>
#include <string_view>

#include "../../core/ink/ink_model.h"

namespace sk {

struct InkTextEdit {
    static constexpr std::size_t kLimit = 2000;

    std::uint32_t id = 0;  // 0 — новая подпись, иначе правка существующей
    PointF at;             // левый верхний угол в координатах источника
    InkStyle style;
    std::wstring text;
    std::size_t caret = 0;

    void insert(std::wstring_view value);  // переводы строк приводятся к \n, служебные знаки отбрасываются
    void backspace();
    void erase();
    void left();
    void right();
    void home();
    void end();
    void line(int delta);  // вверх и вниз по строкам с сохранением столбца
    InkShape shape(SizeI measured) const;

private:
    std::size_t previous(std::size_t from) const;
    std::size_t next(std::size_t from) const;
    std::size_t lineStart(std::size_t from) const;
    std::size_t lineEnd(std::size_t from) const;
};

}  // namespace sk
