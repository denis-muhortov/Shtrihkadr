#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace sk {

// Порядок совпадает с идентификаторами IDI_TRAY_* в resource_ids.h.
enum class TrayIconState : unsigned char { Ready, Recording, Paused, Saving, Attention };

struct TrayMenuItem {
    std::wstring title;            // пусто — разделитель
    std::function<void()> run;
    bool enabled = true;
    bool isDefault = false;        // выделено жирным: то же, что щелчок по значку
};

// Значок возле часов. Вариант выбирается по фону панели задач, а не по теме приложения.
class Tray {
public:
    Tray(HWND host, UINT message);
    ~Tray();
    Tray(const Tray&) = delete;
    Tray& operator=(const Tray&) = delete;

    void update(TrayIconState state, const std::wstring& tip);
    void themeChanged();
    void recreate();  // Проводник перезапущен: прежний значок исчез вместе с ним
    void showMenu(const std::vector<TrayMenuItem>& items, POINT at);

private:
    void send(DWORD action);
    void loadIcon();

    HWND host_;
    UINT message_;
    TrayIconState state_ = TrayIconState::Ready;
    std::wstring tip_ = L"Штрихкадр";
    HICON icon_ = nullptr;
    bool darkTaskbar_ = false;
    bool added_ = false;
};

// Системная панель задач тёмная (SystemUsesLightTheme = 0 либо тёмный контраст).
bool taskbarIsDark();
// Тема приложений Windows тёмная.
bool appsUseDarkTheme();
bool highContrastOn();
bool animationsDisabled();
bool tabletMode();  // сенсорный экран без клавиатуры и мыши

}  // namespace sk
