#pragma once
#include <windows.h>

namespace sk {

// Служебные окна не должны попадать в ролик и снимки. Страж ставит WDA_EXCLUDEFROMCAPTURE каждому
// окну верхнего уровня потока интерфейса до его первого показа, включая всплывающие меню и подсказки
// WinUI: у них собственные HWND. Переменная SK_UI_SCREENSHOTS=1 отключает защиту для снимков
// интерфейса в автотестах.
class CaptureGuard {
public:
    static void install();      // вызвать в потоке интерфейса до создания окон
    static bool protect(HWND window);
    // Все видимые окна процесса исключены. false — до старта предложить убрать панель (раздел 14).
    static bool verify();
    static bool enabled();
};

}  // namespace sk
