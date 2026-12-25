#include "tip_text.h"

#include <algorithm>

namespace sk {
namespace {

constexpr std::wstring_view kJoints = L" \t\r\n\u00A0.,:;()\u00B7\u2026\u2013\u2014-";

bool hasWords(std::wstring_view text) { return text.find_first_not_of(kJoints) != std::wstring_view::npos; }

}  // namespace

bool tipRepeats(std::wstring_view tip, std::vector<std::wstring> shown) {
    // Длинные первыми: иначе номер экрана на плашке вырезал бы цифру из его названия.
    std::sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) { return a.size() > b.size(); });
    std::wstring rest(tip);
    for (const std::wstring& text : shown) {
        if (!hasWords(text)) continue;
        if (text.find(tip) != std::wstring::npos) return true;
        for (std::size_t at = 0; (at = rest.find(text, at)) != std::wstring::npos; ++at) rest.replace(at, text.size(), L" ");
    }
    return !hasWords(rest);
}

}  // namespace sk
