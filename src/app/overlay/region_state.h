#pragma once
// Состояние выделения без окна: рамка с историей для Esc и ручной ввод размеров.
// Саму геометрию рамки считает core/geometry/region_editor.h.
#include <optional>
#include <string>
#include <vector>

#include "../../core/geometry/region_editor.h"

namespace sk {

// Элементы полосы у рамки в порядке обхода Tab.
enum class RegionItem : std::uint8_t { Width, Height, Free, Wide, Classic, Square, Last, Done, Cancel };
inline constexpr int kRegionItems = 9;

class RegionSelection {
public:
    explicit RegionSelection(SizeI bounds) : bounds_(bounds), editor_(bounds) {}

    SizeI bounds() const { return bounds_; }
    const std::optional<RectI>& rect() const { return editor_.rect(); }
    RegionAspect aspect() const { return editor_.aspect(); }
    bool canConfirm() const { return editor_.canConfirm(); }
    bool dragging() const { return editor_.dragging(); }
    bool hitEdge() const { return editor_.hitEdge(); }
    RegionHandle hitTest(PointI p, int radius) const { return editor_.hitTest(p, radius); }

    void beginDrag(PointI p, int radius);
    void dragTo(PointI p) { editor_.dragTo(p); }
    void endDrag();
    void cancelDrag();
    void nudge(int dx, int dy);                    // подряд идущие стрелки — один шаг для Esc
    void setSide(bool width, int value);           // ручной ввод одной стороны
    void setAspect(RegionAspect aspect);
    void apply(const RectI& rect);                 // «Последняя область»
    bool back();                                   // Esc: прежнее состояние; false — возвращать нечего
    void clear();

private:
    struct State {
        std::optional<RectI> rect;
        RegionAspect aspect;
    };
    State current() const { return {editor_.rect(), editor_.aspect()}; }
    void remember(const State& state);
    void restore(const State& state);

    SizeI bounds_;
    RegionEditor editor_;
    std::vector<State> history_;
    std::optional<State> beforeDrag_;
    bool nudging_ = false;
};

// Фокус на полосе и набираемые цифры.
struct RegionEntry {
    std::optional<RegionItem> focus;
    std::wstring typed;  // пусто — показывается текущий размер

    bool field() const { return focus == RegionItem::Width || focus == RegionItem::Height; }
    void reset();
    void digit(wchar_t c);
    void backspace(int current);
    // Применить набранное к выделению; без набранного ничего не меняет.
    void commit(RegionSelection& selection);
};

}  // namespace sk
