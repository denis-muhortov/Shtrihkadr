#include "ink_text.h"

#include <algorithm>

namespace sk {
namespace {

bool highSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
bool lowSurrogate(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

}  // namespace

std::size_t InkTextEdit::previous(std::size_t from) const {
    if (from == 0) return 0;
    if (from > 1 && lowSurrogate(text[from - 1]) && highSurrogate(text[from - 2])) return from - 2;
    return from - 1;
}

std::size_t InkTextEdit::next(std::size_t from) const {
    if (from >= text.size()) return text.size();
    if (from + 1 < text.size() && highSurrogate(text[from]) && lowSurrogate(text[from + 1])) return from + 2;
    return from + 1;
}

std::size_t InkTextEdit::lineStart(std::size_t from) const {
    if (from == 0) return 0;
    const std::size_t found = text.rfind(L'\n', from - 1);
    return found == std::wstring::npos ? 0 : found + 1;
}

std::size_t InkTextEdit::lineEnd(std::size_t from) const {
    const std::size_t found = text.find(L'\n', from);
    return found == std::wstring::npos ? text.size() : found;
}

void InkTextEdit::insert(std::wstring_view value) {
    std::wstring clean;
    for (const wchar_t c : value) {
        if (c == L'\t') clean += L"    ";
        else if (c == L'\n' || (c >= 0x20 && c != 0x7F)) clean += c;
    }
    const std::size_t room = text.size() < kLimit ? kLimit - text.size() : 0;
    if (clean.size() > room) clean.resize(room);
    text.insert(caret, clean);
    caret += clean.size();
}

void InkTextEdit::backspace() {
    const std::size_t from = previous(caret);
    text.erase(from, caret - from);
    caret = from;
}

void InkTextEdit::erase() { text.erase(caret, next(caret) - caret); }
void InkTextEdit::left() { caret = previous(caret); }
void InkTextEdit::right() { caret = next(caret); }
void InkTextEdit::home() { caret = lineStart(caret); }
void InkTextEdit::end() { caret = lineEnd(caret); }

void InkTextEdit::line(int delta) {
    const std::size_t start = lineStart(caret);
    const std::size_t column = caret - start;
    std::size_t target = 0;
    if (delta < 0) {
        if (start == 0) return;
        target = lineStart(start - 1);
    } else {
        const std::size_t stop = lineEnd(caret);
        if (stop == text.size()) return;
        target = stop + 1;
    }
    caret = std::min(target + column, lineEnd(target));
    if (caret > 0 && caret < text.size() && lowSurrogate(text[caret])) --caret;
}

InkShape InkTextEdit::shape(SizeI measured) const {
    InkShape result;
    result.id = id;
    result.tool = InkTool::Text;
    result.style = style;
    result.points = {at};
    result.text = text;
    result.textSize = measured;
    return result;
}

}  // namespace sk
