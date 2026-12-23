#include "messages.h"

#include <windows.h>

#include <ctime>
#include <cwchar>

#include "../../core/session/timeline.h"

namespace sk {

std::wstring errorText(const Error& error) {
    switch (error.code) {
    case ErrorCode::None: return {};
    case ErrorCode::Cancelled: return L"Действие отменено";
    case ErrorCode::InvalidArgument: return L"Команду не удалось выполнить";
    case ErrorCode::NotSupported: return L"Эта версия Windows не поддерживает такую запись";
    case ErrorCode::MediaMissing:
        return L"В Windows нет компонентов мультимедиа. Добавьте Media Feature Pack в «Дополнительных компонентах» и перезагрузите компьютер";
    case ErrorCode::SourceUnavailable: return L"Источник больше недоступен. Выберите его заново";
    case ErrorCode::SourceMinimized: return L"Окно свёрнуто. Разверните его, чтобы продолжить";
    case ErrorCode::CaptureDenied: return L"Windows не разрешила захват этого источника";
    case ErrorCode::CaptureFailed: return L"Источник не отдаёт изображение. Выберите другой или попробуйте ещё раз";
    case ErrorCode::GraphicsDeviceLost: return L"Видеокарта перестала отвечать. Попробуйте ещё раз";
    case ErrorCode::MaskGeometryChanged: return L"Размер источника изменился. Проверьте скрытые участки";
    case ErrorCode::MaskFailed: return L"Не удалось закрыть участок. Кадр не сохранён";
    case ErrorCode::EncoderUnavailable: return L"Не удалось запустить кодировщик видео. Уменьшите размер или частоту кадров";
    case ErrorCode::EncoderFailed: return L"Кодировщик видео остановился";
    case ErrorCode::MuxFailed: return L"Не удалось собрать ролик";
    case ErrorCode::VerifyFailed: return L"Собранный файл не прошёл проверку";
    case ErrorCode::AudioDeviceMissing: return L"Звуковое устройство не найдено";
    case ErrorCode::AudioAccessDenied: return L"Windows не разрешила доступ к микрофону";
    case ErrorCode::AudioDeviceLost: return L"Звуковое устройство отключено";
    case ErrorCode::AudioFailed: return L"Звуковое устройство не отвечает";
    case ErrorCode::FolderUnavailable: return L"Папка для сохранения недоступна";
    case ErrorCode::AccessDenied: return L"Нет доступа к файлу или папке";
    case ErrorCode::DiskFull: return L"На диске не хватает места";
    case ErrorCode::FileExists: return L"Файл с таким именем уже есть";
    case ErrorCode::FileFailed: return L"Не удалось записать файл";
    case ErrorCode::ClipboardBusy: return L"Буфер обмена занят другой программой";
    case ErrorCode::Corrupted: return L"Файл повреждён";
    case ErrorCode::Busy: return L"Файл занят другой программой";
    }
    return L"Произошла ошибка";
}

std::wstring stopReasonText(StopReason reason) {
    switch (reason) {
    case StopReason::SourceClosed: return L"Окно закрылось. Сохранили всё до этого момента";
    case StopReason::DisplayRemoved: return L"Экран отключился. Сохранили всё до этого момента";
    case StopReason::DiskLow: return L"На диске закончилось место. Запись остановлена";
    case StopReason::DiskLost: return L"Диск перестал отвечать. Запись остановлена";
    case StopReason::EncoderFailed: return L"Кодировщик остановился. Сохранили готовую часть. Попробуйте меньший размер или 30 кадров/с";
    case StopReason::None:
    case StopReason::User:
    case StopReason::AppExit: break;
    }
    return {};
}

std::wstring pauseText(PauseReason reason, RejectReason blocker) {
    const bool blocked = blocker != RejectReason::None;
    switch (reason) {
    case PauseReason::GeometryChanged:
        return blocked ? L"Окно изменило размер. Проверьте скрытые участки" : L"Маски проверены";
    case PauseReason::MaskFailure:
        return blocked ? L"Не удалось закрыть участок. Проверьте маски" : L"Маски проверены";
    case PauseReason::SourceMinimized: return blocked ? L"Окно свёрнуто" : L"Окно снова доступно";
    case PauseReason::SourceStalled: return blocked ? L"Источник не отвечает" : L"Источник снова доступен";
    case PauseReason::SessionLocked: return blocked ? L"Windows заблокирована" : L"Запись ждала разблокировки";
    case PauseReason::SystemSuspended: return blocked ? L"Компьютер в режиме сна" : L"Компьютер вышел из сна";
    case PauseReason::MaskEdit: return L"Пауза для проверки";
    case PauseReason::None:
    case PauseReason::Manual: break;
    }
    if (blocker == RejectReason::MasksNotVerified) return L"Проверьте скрытые участки";
    if (blocker == RejectReason::SourceNotReady) return L"Источник пока недоступен";
    return {};
}

std::wstring sizeText(SizeI size) { return std::to_wstring(size.w) + L" × " + std::to_wstring(size.h); }

std::wstring bytesText(std::uint64_t bytes) {
    static constexpr const wchar_t* kUnits[] = {L"Б", L"КБ", L"МБ", L"ГБ", L"ТБ"};
    double value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 1000 && unit + 1 < std::size(kUnits)) {
        value /= 1024;
        ++unit;
    }
    wchar_t text[32]{};
    std::swprintf(text, std::size(text), unit < 2 || value >= 100 ? L"%.0f" : L"%.1f", value);
    std::wstring result(text);
    if (const auto dot = result.find(L'.'); dot != std::wstring::npos) result[dot] = L',';
    return result + L" " + kUnits[unit];
}

std::wstring durationText(Ticks duration) {
    const std::string text = formatDuration(duration);
    return {text.begin(), text.end()};
}

std::wstring plural(std::int64_t n, const wchar_t* one, const wchar_t* few, const wchar_t* many) {
    const std::int64_t tens = n % 100, units = n % 10;
    const wchar_t* word = many;
    if (tens < 11 || tens > 14) {
        if (units == 1) word = one;
        else if (units >= 2 && units <= 4) word = few;
    }
    return std::to_wstring(n) + L" " + word;
}

std::wstring minutesText(std::int64_t seconds) {
    if (seconds < 60) return L"меньше минуты";
    return L"около " + plural(seconds / 60, L"минуты", L"минут", L"минут");
}

LocalDateTime localNow() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return {t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond};
}

std::int64_t unixNow() { return static_cast<std::int64_t>(std::time(nullptr)); }

}  // namespace sk
