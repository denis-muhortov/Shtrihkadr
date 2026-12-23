#include "journal.h"

#include <cstdio>
#include <filesystem>
#include <mutex>

#include "clock.h"
#include "shell.h"

namespace sk {
namespace {

constexpr std::uint64_t kLimit = 512u * 1024u;
constexpr std::size_t kMaxEvent = 64;
constexpr std::size_t kMaxDetail = 160;

std::mutex& journalMutex() {
    static std::mutex mutex;
    return mutex;
}

// Страховка от случайно переданного пути или заголовка: проходят только латиница, цифры и
// несколько знаков без разделителей каталогов.
std::string sanitize(std::string_view text, std::size_t limit) {
    std::string out;
    for (const char c : text.substr(0, limit)) {
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                             c == ' ' || c == '_' || c == '-' || c == '.' || c == '=' || c == ',' ||
                             c == ':' || c == '+';
        out.push_back(allowed ? c : '?');
    }
    return out;
}

std::filesystem::path logFolder() {
    const std::filesystem::path root = appDataFolder();
    return root.empty() ? root : root / L"logs";
}

std::uint64_t fileSize(const std::filesystem::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

void append(const std::string& line) {
    const std::filesystem::path folder = logFolder();
    if (folder.empty()) return;
    std::error_code ignored;
    std::filesystem::create_directories(folder, ignored);
    const std::filesystem::path current = folder / L"events.log";

    DWORD disposition = OPEN_ALWAYS;
    if (fileSize(current) + line.size() > kLimit) {
        const std::filesystem::path previous = folder / L"events.1.log";
        // Если переименовать нельзя (файл кто-то держит), начинаем заново: предел важнее старых строк.
        if (!::MoveFileExW(current.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING)) disposition = CREATE_ALWAYS;
    }
    const UniqueFile file(::CreateFileW(current.c_str(), FILE_APPEND_DATA,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                        disposition, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) return;
    DWORD written = 0;
    // Отказ записи журнала некуда сообщить, и он не должен мешать основной работе.
    ::WriteFile(file.get(), line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
}

}  // namespace

void journal(std::string_view event, std::string_view detail) {
    try {
        const LocalDateTime t = localDateTime();
        char stamp[40]{};
        std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d ", t.year, t.month, t.day, t.hour,
                      t.minute, t.second);
        std::string line = stamp + sanitize(event, kMaxEvent);
        if (!detail.empty()) line += " " + sanitize(detail, kMaxDetail);
        line += "\n";
        const std::lock_guard lock(journalMutex());
        append(line);
    } catch (...) {
        // Журнал вызывают из обработчиков ошибок: исключение отсюда наружу не выходит.
    }
}

void journalError(std::string_view event, const Error& error) {
    char detail[64]{};
    std::snprintf(detail, sizeof(detail), "%s native=0x%08X", errorName(error.code),
                  static_cast<unsigned>(error.native));
    journal(event, detail);
}

std::string journalText() {
    try {
        const std::lock_guard lock(journalMutex());
        const std::filesystem::path folder = logFolder();
        if (folder.empty()) return {};
        std::string text;
        for (const wchar_t* name : {L"events.1.log", L"events.log"}) {
            const Result<std::string> part = readFile(folder / name, static_cast<std::size_t>(kLimit) * 2);
            if (part) text += *part;  // отсутствующий файл — обычное состояние
        }
        return text;
    } catch (...) {
        return {};
    }
}

}  // namespace sk
