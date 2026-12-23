#include "region_bar.h"

#include <algorithm>

namespace sk {
namespace {

constexpr float kHeight = 36;   // зона нажатия
constexpr float kPad = 6;
constexpr float kGap = 12;      // между группами
constexpr float kIcon = 18;
constexpr float kField = 68;

struct Look {
    const wchar_t* label;
    std::optional<Icon> icon;
};

Look lookOf(RegionItem item) {
    switch (item) {
    case RegionItem::Free: return {L"Свободно", std::nullopt};
    case RegionItem::Wide: return {L"16∶9", std::nullopt};
    case RegionItem::Classic: return {L"4∶3", std::nullopt};
    case RegionItem::Square: return {L"1∶1", std::nullopt};
    case RegionItem::Last: return {L"Последняя область", Icon::LastRegion};
    case RegionItem::Done: return {L"Готово", Icon::Check};
    case RegionItem::Cancel: return {L"Отмена", Icon::Close};
    case RegionItem::Width:
    case RegionItem::Height: break;
    }
    return {L"", std::nullopt};
}

bool isField(RegionItem item) { return item == RegionItem::Width || item == RegionItem::Height; }

bool checked(const RegionBarModel& model, RegionItem item) {
    switch (item) {
    case RegionItem::Free: return model.aspect == RegionAspect::Free;
    case RegionItem::Wide: return model.aspect == RegionAspect::Wide16x9;
    case RegionItem::Classic: return model.aspect == RegionAspect::Classic4x3;
    case RegionItem::Square: return model.aspect == RegionAspect::Square;
    default: return false;
    }
}

float itemWidth(IDWriteFactory5& factory, RegionItem item, float scale) {
    if (isField(item)) return kField * scale;
    const Look look = lookOf(item);
    float width = textExtent(factory, look.label, {14 * scale}).width + 20 * scale;
    if (look.icon) width += (kIcon + 6) * scale;
    return std::max(width, kHeight * scale);
}

std::wstring fieldText(const RegionBarModel& model, RegionItem item) {
    if (model.entry.focus == item && !model.entry.typed.empty()) return model.entry.typed;
    if (!model.rect) return L"—";
    return std::to_wstring(item == RegionItem::Width ? model.rect->w : model.rect->h);
}

D2D1_RECT_F place(const RegionBarModel& model, float width, float height) {
    const float s = model.scale;
    const float edge = 8 * s, gap = 12 * s;
    const float screenW = static_cast<float>(model.screen.w), screenH = static_cast<float>(model.screen.h);
    float x = static_cast<float>(model.work.x) + (static_cast<float>(model.work.w) - width) / 2;
    float y = static_cast<float>(model.work.bottom()) - height - 32 * s;
    if (model.rect) {
        const RectI& r = *model.rect;
        x = static_cast<float>(r.x) + (static_cast<float>(r.w) - width) / 2;
        const float below = static_cast<float>(r.bottom()) + gap, above = static_cast<float>(r.y) - gap - height;
        if (below + height <= screenH - edge) y = below;
        else if (above >= edge) y = above;
        else y = static_cast<float>(r.bottom()) - height - gap;  // внутри у нижнего края
    }
    x = std::clamp(x, edge, std::max(edge, screenW - width - edge));
    y = std::clamp(y, edge, std::max(edge, screenH - height - edge));
    return D2D1::RectF(x, y, x + width, y + height);
}

void paintIcon(ID2D1RenderTarget& target, Icon icon, float x, float y, float side, ID2D1Brush* brush) {
    winrt::com_ptr<ID2D1Factory> factory;
    target.GetFactory(factory.put());
    if (const auto outline = iconOutline(*factory, icon, side)) {
        target.SetTransform(D2D1::Matrix3x2F::Translation(x, y));
        target.FillGeometry(outline.get(), brush);
        target.SetTransform(D2D1::Matrix3x2F::Identity());
    }
}

}  // namespace

bool regionItemEnabled(const RegionBarModel& model, RegionItem item) {
    if (item == RegionItem::Last) return model.hasLast;
    if (item == RegionItem::Done) return model.canConfirm;
    return true;
}

std::wstring regionItemName(RegionItem item) {
    switch (item) {
    case RegionItem::Width: return L"Ширина в пикселях";
    case RegionItem::Height: return L"Высота в пикселях";
    case RegionItem::Free: return L"Свободные пропорции";
    case RegionItem::Wide: return L"Пропорции 16∶9";
    case RegionItem::Classic: return L"Пропорции 4∶3";
    case RegionItem::Square: return L"Пропорции 1∶1";
    case RegionItem::Last: return L"Последняя область";
    case RegionItem::Done: return L"Готово · Enter";
    case RegionItem::Cancel: return L"Отмена · Esc";
    }
    return {};
}

RegionBar layoutRegionBar(IDWriteFactory5& factory, const RegionBarModel& model) {
    const float s = model.scale;
    struct Group { int first, count; float width; };
    Group groups[] = {{0, 2, 0}, {2, 4, 0}, {6, 1, 0}, {7, 2, 0}};
    float widths[kRegionItems]{};
    const float crossWidth = 18 * s;
    for (Group& group : groups) {
        for (int i = group.first; i < group.first + group.count; ++i) {
            widths[i] = itemWidth(factory, static_cast<RegionItem>(i), s);
            group.width += widths[i] + (i > group.first ? 2 * s : 0);
        }
    }
    groups[0].width += crossWidth;

    // На узком портретном экране группы переносятся на следующий ряд.
    const float limit = static_cast<float>(model.screen.w) - 16 * s - 2 * kPad * s;
    float rowWidth = 0, widest = 0;
    int rows = 1;
    struct Spot { float x; int row; } spots[4]{};
    for (int g = 0; g < 4; ++g) {
        const float gap = rowWidth > 0 ? kGap * s : 0;
        if (rowWidth > 0 && rowWidth + gap + groups[g].width > limit) {
            ++rows;
            rowWidth = 0;
        }
        const float x = rowWidth > 0 ? rowWidth + kGap * s : 0;
        spots[g] = {x, rows - 1};
        rowWidth = x + groups[g].width;
        widest = std::max(widest, rowWidth);
    }

    RegionBar bar;
    const float height = static_cast<float>(rows) * kHeight * s + static_cast<float>(rows + 1) * kPad * s;
    bar.frame = place(model, widest + 2 * kPad * s, height);
    for (int g = 0; g < 4; ++g) {
        float x = bar.frame.left + kPad * s + spots[g].x;
        const float y = bar.frame.top + kPad * s + static_cast<float>(spots[g].row) * (kHeight + kPad) * s;
        for (int i = groups[g].first; i < groups[g].first + groups[g].count; ++i) {
            bar.items[i] = D2D1::RectF(x, y, x + widths[i], y + kHeight * s);
            x += widths[i] + 2 * s;
            if (i == 0) {
                bar.cross = D2D1::RectF(x, y, x + crossWidth, y + kHeight * s);
                x += crossWidth;
            }
        }
    }
    return bar;
}

std::optional<RegionItem> regionItemAt(const RegionBar& bar, PointF at) {
    for (int i = 0; i < kRegionItems; ++i) {
        const D2D1_RECT_F& box = bar.items[i];
        if (at.x >= box.left && at.x < box.right && at.y >= box.top && at.y < box.bottom)
            return static_cast<RegionItem>(i);
    }
    return std::nullopt;
}

void paintRegionBar(ID2D1RenderTarget& target, IDWriteFactory5& factory, const RegionBar& bar,
                    const RegionBarModel& model, const OverlayColors& colors) {
    const float s = model.scale;
    fillRounded(target, bar.frame, 14 * s, colors.surface);
    strokeRounded(target, bar.frame, 14 * s, colors.stroke, s);
    const TextLook look{14 * s};
    drawLabel(target, factory, L"×", bar.cross, look, colors.secondary);

    for (int i = 0; i < kRegionItems; ++i) {
        const RegionItem item = static_cast<RegionItem>(i);
        const D2D1_RECT_F& box = bar.items[i];
        const bool enabled = regionItemEnabled(model, item);
        const bool on = checked(model, item);
        const bool primary = item == RegionItem::Done && enabled;
        D2D1_COLOR_F fore = enabled ? colors.text : colors.secondary;
        if (!enabled) fore.a *= 0.55f;

        if (primary) {
            fillRounded(target, box, 10 * s, colors.accent);
            fore = colors.accentFore;
        } else if (on) {
            fillRounded(target, box, 10 * s, colors.activeBack);
            strokeRounded(target, box, 10 * s, colors.activeFore, 1.5f * s);  // отметка видна и без цвета
            fore = colors.activeFore;
        } else if (model.hover == item && enabled) {
            fillRounded(target, box, 10 * s, colors.hover);
        }
        if (isField(item)) {
            const bool focused = model.entry.focus == item;
            strokeRounded(target, box, 8 * s, focused ? colors.accent : colors.divider, (focused ? 2 : 1) * s);
            drawLabel(target, factory, fieldText(model, item), box, {16 * s, DWRITE_FONT_WEIGHT_SEMI_BOLD}, fore);
            continue;
        }
        const Look content = lookOf(item);
        D2D1_RECT_F label = box;
        if (content.icon) {
            winrt::com_ptr<ID2D1SolidColorBrush> brush;
            winrt::check_hresult(target.CreateSolidColorBrush(fore, brush.put()));
            paintIcon(target, *content.icon, box.left + 10 * s, box.top + (kHeight - kIcon) * s / 2, kIcon * s,
                      brush.get());
            label.left += (10 + kIcon + 6) * s;
            label.right -= 10 * s;
        }
        drawLabel(target, factory, content.label, label, look, fore);
        if (model.entry.focus == item) {
            const D2D1_RECT_F ring = D2D1::RectF(box.left - 2 * s, box.top - 2 * s, box.right + 2 * s,
                                                 box.bottom + 2 * s);
            strokeRounded(target, ring, 11 * s, colors.accent, 2 * s);
        }
    }
}

}  // namespace sk
