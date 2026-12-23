#include "naming.h"

#include "../base/text.h"

namespace sk {
namespace {

// Оставляет запас под расширение и « (N)» в пределах 255 единиц UTF-16 NTFS.
constexpr std::size_t kMaxStemUnits = 200;
// Защита от бесконечного поиска, если exists отвечает «занято» на любую ошибку доступа.
constexpr int kMaxAttempts = 10'000;

std::wstring padded(int value, std::size_t width) {
    std::wstring s = std::to_wstring(value);
    if (s.size() < width) s.insert(0, width - s.size(), L'0');
    return s;
}

// Windows считает занятыми и «CON», и «CON.txt», и «CON .txt».
bool isDeviceName(std::wstring_view stem) {
    std::wstring base(stem.substr(0, stem.find(L'.')));
    while (!base.empty() && base.back() == L' ') base.pop_back();
    for (wchar_t& c : base) {
        if (c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - L'a' + L'A');
    }
    for (const wchar_t* name : {L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"}) {
        if (base == name) return true;
    }
    if (base.size() != 4 || (base.compare(0, 3, L"COM") != 0 && base.compare(0, 3, L"LPT") != 0)) return false;
    const wchar_t n = base[3];
    return (n >= L'0' && n <= L'9') || n == L'\u00B9' || n == L'\u00B2' || n == L'\u00B3';
}

}  // namespace

std::wstring defaultFileName(MediaKind kind, const LocalDateTime& when) {
    const bool video = kind == MediaKind::Video;
    std::wstring name = video ? L"Запись_" : L"Снимок_";
    name += padded(when.year, 4) + L'-' + padded(when.month, 2) + L'-' + padded(when.day, 2) + L'_';
    name += padded(when.hour, 2) + L'-' + padded(when.minute, 2) + L'-' + padded(when.second, 2);
    name += video ? L".mp4" : L".png";
    return name;
}

// При исчерпании попыток возвращается пустой путь.
std::filesystem::path uniquePath(const std::filesystem::path& folder, const std::wstring& fileName,
                                 const ExistsFn& exists) {
    const auto build = [&folder](const std::wstring& name) { return folder / pathFromUtf8(toUtf8(name)); };
    std::filesystem::path candidate = build(fileName);
    if (!exists(candidate)) return candidate;
    std::size_t dot = fileName.rfind(L'.');
    if (dot == std::wstring::npos || dot == 0) dot = fileName.size();
    const std::wstring stem = fileName.substr(0, dot);
    const std::wstring extension = fileName.substr(dot);
    for (int n = 2; n <= kMaxAttempts; ++n) {
        candidate = build(stem + L" (" + std::to_wstring(n) + L")" + extension);
        if (!exists(candidate)) return candidate;
    }
    return {};
}

std::wstring validateFileStem(std::wstring_view stem) {
    if (stem.find_first_not_of(L' ') == std::wstring_view::npos) return L"Введите имя файла";
    std::size_t units = 0;
    for (const wchar_t c : stem) {
        const auto code = static_cast<std::uint32_t>(c);
        if (code < 32 || std::wstring_view(L"<>:\"/\\|?*").find(c) != std::wstring_view::npos) {
            return L"Имя не может содержать символы < > : \" / \\ | ? * и управляющие знаки";
        }
        units += code > 0xFFFF ? 2 : 1;
    }
    if (stem.back() == L'.' || stem.back() == L' ') return L"Имя не может заканчиваться точкой или пробелом";
    if (isDeviceName(stem)) return L"Это имя зарезервировано Windows";
    if (units > kMaxStemUnits) return L"Имя слишком длинное: не больше 200 знаков";
    return {};
}

}  // namespace sk
