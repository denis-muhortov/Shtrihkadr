// Настоящий размер указателя. Увеличенный указатель Windows растягивает уже при показе, а программам по-прежнему
// отдаёт картинку обычного размера, поэтому размер берётся из параметров, а рисунок — из файла схемы.
#include "cursor_scheme.h"

#include <algorithm>

#include "../platform/registry.h"

namespace sk {
namespace {

constexpr const wchar_t* kKey = L"Control Panel\\Cursors";
constexpr DWORD kSmallest = 32, kLargest = 256;  // ползунок Windows дальше не идёт

const wchar_t* schemeName(HCURSOR cursor) {
    static constexpr std::pair<int, const wchar_t*> kNames[] = {
        {32512, L"Arrow"},    {32513, L"IBeam"},    {32514, L"Wait"},   {32515, L"Crosshair"}, {32516, L"UpArrow"},
        {32642, L"SizeNWSE"}, {32643, L"SizeNESW"}, {32644, L"SizeWE"}, {32645, L"SizeNS"},    {32646, L"SizeAll"},
        {32648, L"No"},       {32649, L"Hand"},     {32650, L"AppStarting"}, {32651, L"Help"},
        {32631, L"NWPen"},    {32671, L"Pin"},      {32672, L"Person"},
    };
    for (const auto& [id, name] : kNames) {
        // Системные указатели общие для всех программ сеанса, поэтому сравнивать можно сами дескрипторы.
        if (::LoadCursorW(nullptr, MAKEINTRESOURCEW(id)) == cursor) return name;
    }
    return nullptr;
}

}  // namespace

CursorSettings cursorSettings() {
    CursorSettings settings;
    HKEY raw = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &raw) != ERROR_SUCCESS) return settings;
    const UniqueRegKey key(raw);
    DWORD base = 0, bytes = sizeof(base);
    if (::RegGetValueW(key.get(), nullptr, L"CursorBaseSize", RRF_RT_REG_DWORD, nullptr, &base, &bytes) == ERROR_SUCCESS)
        settings.base = static_cast<int>(std::clamp(base, kSmallest, kLargest));
    FILETIME written{};
    if (::RegQueryInfoKeyW(key.get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                           nullptr, &written) == ERROR_SUCCESS)
        settings.revision = (static_cast<std::uint64_t>(written.dwHighDateTime) << 32) | written.dwLowDateTime;
    return settings;
}

bool isSystemCursor(HCURSOR cursor) { return schemeName(cursor) != nullptr; }

UniqueCursor reloadCursor(HCURSOR cursor, SizeI size) {
    if (const wchar_t* name = schemeName(cursor)) {
        const auto file = registryString(HKEY_CURRENT_USER, kKey, name);
        if (file && !file->empty()) {
            UniqueCursor large(static_cast<HCURSOR>(
                ::LoadImageW(nullptr, file->c_str(), IMAGE_CURSOR, size.w, size.h, LR_LOADFROMFILE)));
            if (large) return large;
        }
    }
    return UniqueCursor(static_cast<HCURSOR>(::CopyImage(cursor, IMAGE_CURSOR, size.w, size.h, LR_COPYFROMRESOURCE)));
}

}  // namespace sk
