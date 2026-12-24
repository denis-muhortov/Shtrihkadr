#pragma once
#include <functional>
#include <memory>
#include <vector>

#include "../../core/ink/ink_model.h"
#include "../../engine/capture/capture_target.h"

namespace sk {

// Рисование поверх источника. Владеет InkDocument и холстом Win32 + Direct2D.
// Поток интерфейса. Каждое изменение передаётся рекордеру неизменяемым снимком.
class InkController {
public:
    static std::unique_ptr<InkController> create();
    virtual ~InkController() = default;

    std::function<void(std::shared_ptr<const std::vector<InkShape>>)> published;
    std::function<void()> changed;             // инструмент, цвет, доступность отмены
    std::function<void()> exitRequested;       // Esc: вернуть обычный курсор

    virtual void setTarget(const CaptureTarget& target) = 0;  // смена источника очищает рисунки
    virtual void setActive(bool active) = 0;   // false: холст пропускает ввод, рисунки остаются
    virtual bool active() const = 0;
    // Клавиатура уходит с холста или палитры прежнему окну. Только перед выходом по команде пользователя:
    // если дальше открывается своё окно, Windows уже не пустит его вперёд чужого.
    virtual void returnFocus() = 0;
    virtual void hideAll() = 0;                // сеанс заблокирован или компьютер спит
    virtual void restore() = 0;                // вернуть скрытое; рисование само не включается

    virtual void setTool(InkTool tool) = 0;
    virtual InkTool tool() const = 0;
    virtual void setColor(std::uint32_t argb) = 0;  // запоминается отдельно для каждого инструмента
    virtual void setWidth(int logical) = 0;         // 2, 4 или 8
    virtual void setFilled(bool filled) = 0;
    virtual void setFontSize(int logical) = 0;
    virtual InkStyle style() const = 0;             // толщина и шрифт логические, до учёта масштаба экрана

    virtual void undo() = 0;
    virtual void redo() = 0;
    virtual void clear() = 0;
    virtual bool canUndo() const = 0;
    virtual bool canRedo() const = 0;
    virtual bool empty() const = 0;
};

}  // namespace sk
