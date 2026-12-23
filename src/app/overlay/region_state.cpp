#include "region_state.h"

#include <algorithm>

namespace sk {
namespace {

constexpr std::size_t kHistory = 50;
constexpr std::size_t kDigits = 5;

struct Ratio { int a, b; };
Ratio ratioOf(RegionAspect aspect) {
    switch (aspect) {
    case RegionAspect::Wide16x9: return {16, 9};
    case RegionAspect::Classic4x3: return {4, 3};
    case RegionAspect::Square: return {1, 1};
    case RegionAspect::Free: break;
    }
    return {0, 0};
}

}  // namespace

void RegionSelection::remember(const State& state) {
    history_.push_back(state);
    if (history_.size() > kHistory) history_.erase(history_.begin());
}

void RegionSelection::restore(const State& state) {
    editor_ = RegionEditor(bounds_, state.rect);
    editor_.setAspect(state.aspect);
}

void RegionSelection::beginDrag(PointI p, int radius) {
    nudging_ = false;
    beforeDrag_ = current();
    editor_.beginDrag(p, radius);
}

void RegionSelection::endDrag() {
    if (!editor_.dragging()) return;
    editor_.endDrag();
    if (beforeDrag_ && beforeDrag_->rect != editor_.rect()) remember(*beforeDrag_);
    beforeDrag_.reset();
}

void RegionSelection::cancelDrag() {
    editor_.cancelDrag();
    beforeDrag_.reset();
}

void RegionSelection::nudge(int dx, int dy) {
    const State before = current();
    editor_.nudge(dx, dy);
    if (before.rect == editor_.rect()) return;
    if (!nudging_) remember(before);
    nudging_ = true;
}

void RegionSelection::setSide(bool width, int value) {
    if (value <= 0) return;
    const State before = current();
    const Ratio ratio = ratioOf(editor_.aspect());
    const int limit = width ? bounds_.w : bounds_.h;
    const int other = width ? bounds_.h : bounds_.w;
    int main = std::min(value, limit);
    int second = editor_.rect() ? (width ? editor_.rect()->h : editor_.rect()->w) : std::min(main, other);
    if (ratio.a != 0) {
        const int num = width ? ratio.b : ratio.a, den = width ? ratio.a : ratio.b;
        second = (main * num + den / 2) / den;
        if (second > other) {
            second = other;
            main = std::min(limit, (second * den + num / 2) / num);
        }
    }
    const SizeI size = width ? SizeI{main, second} : SizeI{second, main};
    if (!editor_.setSize(size) || before.rect == editor_.rect()) return;
    nudging_ = false;
    remember(before);
}

void RegionSelection::setAspect(RegionAspect aspect) {
    if (aspect == editor_.aspect()) return;
    const State before = current();
    editor_.setAspect(aspect);
    nudging_ = false;
    remember(before);
}

void RegionSelection::apply(const RectI& rect) {
    const State before = current();
    editor_ = RegionEditor(bounds_, rect);  // пропорции прежней рамки не навязываются
    nudging_ = false;
    if (before.rect != editor_.rect()) remember(before);
}

bool RegionSelection::back() {
    nudging_ = false;
    if (!history_.empty()) {
        const State previous = history_.back();
        history_.pop_back();
        restore(previous);
        return true;
    }
    if (!editor_.rect()) return false;
    clear();
    return true;
}

void RegionSelection::clear() {
    editor_ = RegionEditor(bounds_);
    history_.clear();
    beforeDrag_.reset();
    nudging_ = false;
}

void RegionEntry::reset() {
    focus.reset();
    typed.clear();
}

void RegionEntry::digit(wchar_t c) {
    if (!field()) {
        focus = RegionItem::Width;
        typed.clear();
    }
    if (typed.size() < kDigits && !(typed.empty() && c == L'0')) typed += c;
}

void RegionEntry::backspace(int current) {
    if (!field()) return;
    if (typed.empty() && current > 0) typed = std::to_wstring(current);
    if (!typed.empty()) typed.pop_back();
}

void RegionEntry::commit(RegionSelection& selection) {
    if (!field() || typed.empty()) return;
    int value = 0;
    for (const wchar_t c : typed) value = value * 10 + (c - L'0');
    selection.setSide(focus == RegionItem::Width, value);
    typed.clear();
}

}  // namespace sk
