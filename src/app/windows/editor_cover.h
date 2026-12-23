#pragma once
// Блокировка сеанса для окон редакторов: окно прячется вместе с содержимым и возвращается потом.
// Повторная блокировка (после неё отключение сеанса) ничего не меняет.

namespace sk {

class SessionCover {
public:
    bool locked() const { return locked_; }

    // Новое содержимое окна. false — показ отложен до разблокировки.
    bool admit() {
        back_ = locked_ ? Back::Present : Back::Nothing;
        return !locked_;
    }
    void forget() { back_ = Back::Nothing; }  // окно закрыто: возвращать нечего

    void lock(HWND window) {
        if (std::exchange(locked_, true) || !IsWindowVisible(window)) return;
        back_ = Back::Restore;
        ShowWindow(window, SW_HIDE);
    }
    // Возвращает прежнее окно без смены фокуса и размера. true — окно ещё не показывали: это делает вызывающий.
    bool unlock(HWND window) {
        if (!std::exchange(locked_, false)) return false;
        const Back back = std::exchange(back_, Back::Nothing);
        if (back == Back::Restore) ShowWindow(window, SW_SHOWNA);
        return back == Back::Present;
    }

private:
    enum class Back : std::uint8_t { Nothing, Restore, Present };
    Back back_ = Back::Nothing;
    bool locked_ = false;
};

}  // namespace sk
