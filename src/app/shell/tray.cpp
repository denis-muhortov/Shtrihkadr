#include "tray.h"

#include <shellapi.h>
#include <commctrl.h>
#include <strsafe.h>

#include "../resource_ids.h"

namespace sk {
namespace {

constexpr UINT kIconId = 1;

bool personalizeFlag(const wchar_t* name, bool fallback) {
    DWORD value = 0, size = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER,
                                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", name,
                                        RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS ? value != 0 : fallback;
}

bool isDark(COLORREF color) {
    return GetRValue(color) * 299 + GetGValue(color) * 587 + GetBValue(color) * 114 < 128'000;
}

}  // namespace

bool highContrastOn() {
    HIGHCONTRASTW info{sizeof(info), 0, nullptr};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(info), &info, 0) && (info.dwFlags & HCF_HIGHCONTRASTON);
}

bool taskbarIsDark() {
    if (highContrastOn()) return isDark(GetSysColor(COLOR_WINDOW));
    return !personalizeFlag(L"SystemUsesLightTheme", false);
}

bool appsUseDarkTheme() {
    if (highContrastOn()) return isDark(GetSysColor(COLOR_WINDOW));
    return !personalizeFlag(L"AppsUseLightTheme", true);
}

bool animationsDisabled() {
    BOOL on = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0) && !on;
}

bool tabletMode() {
    if (GetEnvironmentVariableW(L"SK_TOUCH", nullptr, 0) != 0) return true;  // проверка раскладки без планшета
    // Без сенсорного экрана SM_CONVERTIBLESLATEMODE тоже бывает нулём, поэтому нужны оба признака.
    const int digitizer = GetSystemMetrics(SM_DIGITIZER);
    return (digitizer & NID_READY) != 0 && (digitizer & NID_INTEGRATED_TOUCH) != 0 &&
           GetSystemMetrics(SM_CONVERTIBLESLATEMODE) == 0;
}

Tray::Tray(HWND host, UINT message) : host_(host), message_(message), darkTaskbar_(taskbarIsDark()) {
    loadIcon();
    send(NIM_ADD);
}

Tray::~Tray() {
    if (added_) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = host_;
        data.uID = kIconId;
        Shell_NotifyIconW(NIM_DELETE, &data);
    }
    if (icon_) DestroyIcon(icon_);
}

void Tray::loadIcon() {
    const int id = (darkTaskbar_ ? IDI_TRAY_DARK_READY : IDI_TRAY_LIGHT_READY) + static_cast<int>(state_);
    HICON loaded = nullptr;
    LoadIconMetric(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), LIM_SMALL, &loaded);
    if (!loaded) return;
    if (icon_) DestroyIcon(icon_);
    icon_ = loaded;
}

void Tray::send(DWORD action) {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = host_;
    data.uID = kIconId;
    data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = message_;
    data.hIcon = icon_;
    StringCchCopyW(data.szTip, ARRAYSIZE(data.szTip), tip_.c_str());
    if (Shell_NotifyIconW(action, &data)) {
        if (action == NIM_ADD) {
            added_ = true;
            data.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &data);
        }
    } else if (action == NIM_ADD) {
        added_ = false;  // Проводник ещё не готов: добавим по TaskbarCreated или при следующем обновлении
    }
}

void Tray::update(TrayIconState state, const std::wstring& tip) {
    if (added_ && state == state_ && tip == tip_) return;
    const bool newIcon = state != state_;
    state_ = state;
    tip_ = tip;
    if (newIcon) loadIcon();
    send(added_ ? NIM_MODIFY : NIM_ADD);
}

void Tray::themeChanged() {
    const bool dark = taskbarIsDark();
    if (dark == darkTaskbar_) return;
    darkTaskbar_ = dark;
    loadIcon();
    send(added_ ? NIM_MODIFY : NIM_ADD);
}

void Tray::recreate() {
    darkTaskbar_ = taskbarIsDark();
    loadIcon();
    added_ = false;
    send(NIM_ADD);
}

void Tray::showMenu(const std::vector<TrayMenuItem>& items, POINT at) {
    const HMENU menu = CreatePopupMenu();
    if (!menu) return;
    UINT id = 1;
    for (const auto& item : items) {
        if (item.title.empty()) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        else AppendMenuW(menu, MF_STRING | (item.enabled ? 0u : MF_GRAYED), id, item.title.c_str());
        if (item.isDefault) SetMenuDefaultItem(menu, id, FALSE);
        ++id;
    }
    // Без активации окна-владельца меню не закрывается щелчком в стороне.
    SetForegroundWindow(host_);
    const UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    const int chosen = TrackPopupMenuEx(menu, align | TPM_BOTTOMALIGN | TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                                        at.x, at.y, host_, nullptr);
    PostMessageW(host_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (chosen > 0 && static_cast<std::size_t>(chosen) <= items.size()) {
        const auto run = items[static_cast<std::size_t>(chosen) - 1].run;
        if (run) run();
    }
}

}  // namespace sk
