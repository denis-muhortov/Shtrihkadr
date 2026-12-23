#include "text.h"

#include <cstdint>
#include <type_traits>

namespace sk {
namespace {

constexpr char32_t kReplacement = 0xFFFD;

void appendUtf8(std::string& out, char32_t c) {
    const auto put = [&out](char32_t byte) { out.push_back(static_cast<char>(byte)); };
    if (c < 0x80) {
        put(c);
    } else if (c < 0x800) {
        put(0xC0 | (c >> 6));
        put(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        put(0xE0 | (c >> 12));
        put(0x80 | ((c >> 6) & 0x3F));
        put(0x80 | (c & 0x3F));
    } else {
        put(0xF0 | (c >> 18));
        put(0x80 | ((c >> 12) & 0x3F));
        put(0x80 | ((c >> 6) & 0x3F));
        put(0x80 | (c & 0x3F));
    }
}

void appendWide(std::wstring& out, char32_t c) {
    if constexpr (sizeof(wchar_t) == 2) {
        if (c >= 0x10000) {
            c -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (c >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (c & 0x3FF)));
            return;
        }
    }
    out.push_back(static_cast<wchar_t>(c));
}

// Шаблоны нужны, чтобы отбросить ветку с чужим типом символов пути.
template <class S>
std::string nativeToUtf8(const S& native) {
    if constexpr (std::is_same_v<typename S::value_type, wchar_t>) {
        return toUtf8(native);
    } else {
        return native;
    }
}

template <class Path>
Path utf8ToPath(std::string_view utf8) {
    if constexpr (std::is_same_v<typename Path::value_type, wchar_t>) {
        return Path(toWide(utf8));
    } else {
        return Path(std::string(utf8));
    }
}

wchar_t lower(wchar_t c) {
    const auto u = static_cast<std::uint32_t>(c);
    const auto shift = [u](std::uint32_t by) { return static_cast<wchar_t>(u + by); };
    if ((u >= 'A' && u <= 'Z') || (u >= 0xC0 && u <= 0xDE && u != 0xD7)) return shift(32);
    if (u >= 0x0410 && u <= 0x042F) return shift(32);
    if (u >= 0x0400 && u <= 0x040F) return shift(0x50);
    // Расширенная кириллица: прописные на чётных позициях.
    if (((u >= 0x0460 && u <= 0x0481) || (u >= 0x048A && u <= 0x04BF)) && u % 2 == 0) return shift(1);
    return c;
}

std::wstring lowered(std::wstring_view text) {
    std::wstring out(text);
    for (wchar_t& c : out) c = lower(c);
    return out;
}

}  // namespace

std::string toUtf8(std::wstring_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        auto c = static_cast<char32_t>(text[i]);
        if constexpr (sizeof(wchar_t) == 2) {
            if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text.size()) {
                const auto next = static_cast<char32_t>(text[i + 1]);
                if (next >= 0xDC00 && next <= 0xDFFF) {
                    c = 0x10000 + ((c - 0xD800) << 10) + (next - 0xDC00);
                    ++i;
                }
            }
        }
        if ((c >= 0xD800 && c <= 0xDFFF) || c > 0x10FFFF) c = kReplacement;
        appendUtf8(out, c);
    }
    return out;
}

// Каждый неверный отрезок (максимальное начало допустимой последовательности) даёт один U+FFFD.
std::wstring toWide(std::string_view utf8) {
    std::wstring out;
    out.reserve(utf8.size());
    std::size_t i = 0;
    while (i < utf8.size()) {
        const auto lead = static_cast<unsigned char>(utf8[i++]);
        if (lead < 0x80) {
            out.push_back(static_cast<wchar_t>(lead));
            continue;
        }
        int tail = 0;
        char32_t c = 0;
        // Границы второго байта отсекают удлинённые записи, суррогаты и значения выше U+10FFFF.
        unsigned char low = 0x80, high = 0xBF;
        if (lead >= 0xC2 && lead <= 0xDF) {
            tail = 1;
            c = lead & 0x1Fu;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            tail = 2;
            c = lead & 0x0Fu;
            if (lead == 0xE0) low = 0xA0;
            if (lead == 0xED) high = 0x9F;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            tail = 3;
            c = lead & 0x07u;
            if (lead == 0xF0) low = 0x90;
            if (lead == 0xF4) high = 0x8F;
        }
        bool ok = tail > 0;
        for (int k = 0; ok && k < tail; ++k) {
            const unsigned char next = i < utf8.size() ? static_cast<unsigned char>(utf8[i]) : 0;
            if (next < low || next > high) {
                ok = false;
                break;
            }
            c = (c << 6) | (next & 0x3Fu);
            ++i;
            low = 0x80;
            high = 0xBF;
        }
        appendWide(out, ok ? c : kReplacement);
    }
    return out;
}

std::string pathToUtf8(const std::filesystem::path& path) { return nativeToUtf8(path.native()); }

std::filesystem::path pathFromUtf8(std::string_view utf8) { return utf8ToPath<std::filesystem::path>(utf8); }

bool containsNoCase(std::wstring_view text, std::wstring_view needle) {
    return lowered(text).find(lowered(needle)) != std::wstring::npos;
}

}  // namespace sk
