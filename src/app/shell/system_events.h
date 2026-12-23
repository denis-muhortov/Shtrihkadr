#pragma once
#include <windows.h>

#include <functional>

namespace sk {

// Команды, которые вторая копия программы и установщик передают работающей.
enum class RemoteCommand : unsigned { Show = 1, Quit = 2 };

// Невидимое окно верхнего уровня: горячие клавиши, трей, блокировка сеанса, сон, мониторы, тема.
// Окно «только для сообщений» не подходит: оно не получает TaskbarCreated и WM_SETTINGCHANGE.
class SystemEvents {
public:
    struct Handlers {
        std::function<void(int index)> hotkey;       // индекс HotkeyCommand
        std::function<void()> trayClick;
        std::function<void(POINT)> trayMenu;
        std::function<void()> taskbarCreated;
        std::function<void()> displayChanged;
        std::function<void()> appearanceChanged;     // тема, контраст, анимация
        std::function<void(bool)> sessionLocked;
        std::function<void(bool)> suspended;
        std::function<void(RemoteCommand)> remote;
        std::function<bool()> busy;                  // true — идёт сеанс, выключение нужно придержать
        std::function<bool()> unsaved;               // есть снимки только в памяти: спросить пользователя
        std::function<void()> endSession;            // сохранить всё, пока Windows ждёт
    };
    static constexpr UINT kTrayMessage = WM_APP + 1;

    explicit SystemEvents(Handlers handlers);
    ~SystemEvents();
    SystemEvents(const SystemEvents&) = delete;
    SystemEvents& operator=(const SystemEvents&) = delete;

    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handle(UINT message, WPARAM wParam, LPARAM lParam);

    Handlers handlers_;
    HWND hwnd_ = nullptr;
    HPOWERNOTIFY power_ = nullptr;
    UINT taskbarCreated_ = 0;
    UINT remoteMessage_ = 0;
};

// Один экземпляр на сеанс пользователя. Объект живёт до конца процесса.
class SingleInstance {
public:
    SingleInstance();
    ~SingleInstance();
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;

    bool first() const { return first_; }
    // Передать команду работающей копии и разрешить ей выйти на передний план.
    static bool send(RemoteCommand command);

private:
    HANDLE mutex_ = nullptr;
    bool first_ = false;
};

// Именованный признак активной записи: по нему установщик откладывает обновление.
class RecordingFlag {
public:
    ~RecordingFlag() { set(false); }
    void set(bool active);

private:
    HANDLE mutex_ = nullptr;
};

}  // namespace sk
