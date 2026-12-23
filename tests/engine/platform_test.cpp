#include "../../src/engine/platform/win.h"  // первым: NOMINMAX до системных заголовков

#include <sddl.h>
#include <shellapi.h>

#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../../src/core/base/text.h"
#include "../../src/engine/platform/autostart.h"
#include "../../src/engine/platform/clock.h"
#include "../../src/engine/platform/journal.h"
#include "../../src/engine/platform/monitors.h"
#include "../../src/engine/platform/shell.h"
#include "../../src/engine/platform/window_list.h"
#include "../../src/engine/shot/image_file.h"
#include "../check.h"

using namespace sk;
namespace fs = std::filesystem;

namespace {

// Пустая папка теста, удаляется вместе с содержимым.
struct TempDir {
    fs::path path;
    explicit TempDir(const wchar_t* name) : path(fs::temp_directory_path() / L"sk-tests" / name) {
        std::error_code ignored;
        fs::remove_all(path, ignored);
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

struct EnvOverride {
    const wchar_t* name;
    std::optional<std::wstring> previous;
    EnvOverride(const wchar_t* variable, const std::wstring& value) : name(variable) {
        std::wstring old(32'768, L'\0');
        const DWORD length = ::GetEnvironmentVariableW(name, old.data(), static_cast<DWORD>(old.size()));
        if (length > 0 && length < old.size()) previous = old.substr(0, length);
        ::SetEnvironmentVariableW(name, value.c_str());
    }
    ~EnvOverride() { ::SetEnvironmentVariableW(name, previous ? previous->c_str() : nullptr); }
};

std::size_t entries(const fs::path& folder) {
    std::size_t count = 0;
    for (const auto& entry : fs::directory_iterator(folder)) {
        static_cast<void>(entry);
        ++count;
    }
    return count;
}

std::string content(const fs::path& path) {
    const Result<std::string> text = readFile(path);
    return text ? *text : std::string("<не прочитан>");
}

UniqueFile hold(const fs::path& path, DWORD share) {
    return UniqueFile(::CreateFileW(path.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr));
}

bool setDacl(const fs::path& path, const wchar_t* sddl) {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr)) {
        return false;
    }
    const bool ok = ::SetFileSecurityW(path.c_str(), DACL_SECURITY_INFORMATION, descriptor) != FALSE;
    ::LocalFree(descriptor);
    return ok;
}

// Значение реестра HKCU как есть: восстанавливается в деструкторе.
class SavedValue {
public:
    SavedValue(const wchar_t* key, const wchar_t* value) : key_(key), value_(value) {
        DWORD size = 0;
        if (::RegGetValueW(HKEY_CURRENT_USER, key_, value_, RRF_RT_ANY | RRF_NOEXPAND, &type_, nullptr, &size) !=
            ERROR_SUCCESS) {
            return;
        }
        data_.resize(size);
        existed_ = ::RegGetValueW(HKEY_CURRENT_USER, key_, value_, RRF_RT_ANY | RRF_NOEXPAND, &type_, data_.data(),
                                  &size) == ERROR_SUCCESS;
        data_.resize(size);
    }
    ~SavedValue() {
        if (existed_) {
            ::RegSetKeyValueW(HKEY_CURRENT_USER, key_, value_, type_, data_.data(), static_cast<DWORD>(data_.size()));
        } else {
            ::RegDeleteKeyValueW(HKEY_CURRENT_USER, key_, value_);
        }
    }
    SavedValue(const SavedValue&) = delete;
    SavedValue& operator=(const SavedValue&) = delete;

private:
    const wchar_t* key_;
    const wchar_t* value_;
    DWORD type_ = REG_NONE;
    std::vector<BYTE> data_;
    bool existed_ = false;
};

Image gradient(int width, int height) {
    Image image(SizeI{width, height});
    for (int y = 0; y < height; ++y) {
        std::uint8_t* row = image.row(y);
        for (int x = 0; x < width; ++x) {
            row[x * 4] = static_cast<std::uint8_t>(x * 3);
            row[x * 4 + 1] = static_cast<std::uint8_t>(y * 5);
            row[x * 4 + 2] = static_cast<std::uint8_t>(x + y);
            row[x * 4 + 3] = static_cast<std::uint8_t>(x * 7);  // альфа не должна сохраняться
        }
    }
    return image;
}

bool clipboardAvailable() {
    for (int attempt = 0; attempt < 10; ++attempt) {
        if (::OpenClipboard(nullptr)) {
            ::CloseClipboard();
            return true;
        }
        ::Sleep(50);
    }
    std::printf("  ПРОПУСК: буфер обмена недоступен в этом сеансе\n");
    return false;
}

void pumpMessages() {
    MSG message{};
    while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) ::DispatchMessageW(&message);
}

}  // namespace

TEST(platform_clock) {
    const Ticks before = now();
    ::Sleep(60);
    const Ticks elapsed = now() - before;
    CHECK(elapsed >= 40 * kTicksPerMs);
    CHECK(elapsed < 5 * kTicksPerSecond);
    CHECK(unixTime() > 1'700'000'000);
    CHECK(localDateTime().year >= 2024);
}

TEST(platform_atomic_write) {
    const TempDir dir(L"atomic");
    const fs::path file = dir.path / L"настройки.json";
    CHECK(!writeFileAtomic(file, "первый"));
    CHECK_EQ(content(file), std::string("первый"));
    CHECK(!writeFileAtomic(file, "второй вариант"));
    CHECK_EQ(content(file), std::string("второй вариант"));
    CHECK(!writeFileAtomic(dir.path / L"empty", ""));
    CHECK_EQ(content(dir.path / L"empty"), std::string());
    CHECK_EQ(entries(dir.path), std::size_t{2});  // временных файлов не осталось
    CHECK(!readFile(file, 4));                    // предел размера
    CHECK(!readFile(dir.path / L"нет такого"));
    CHECK_EQ(writeFileAtomic(dir.path / L"нет папки" / L"f", "x").code, ErrorCode::FolderUnavailable);
}

TEST(platform_atomic_write_target_busy) {
    const TempDir dir(L"atomic-busy");
    const fs::path file = dir.path / L"data";
    REQUIRE(!writeFileAtomic(file, "old"));
    {
        const UniqueFile holder = hold(file, FILE_SHARE_READ);
        REQUIRE(holder);
        const Error error = writeFileAtomic(file, "new");
        CHECK(error.code == ErrorCode::Busy || error.code == ErrorCode::AccessDenied);
    }
    CHECK_EQ(content(file), std::string("old"));
    CHECK_EQ(entries(dir.path), std::size_t{1});
}

TEST(platform_move_no_replace) {
    const TempDir dir(L"move");
    const fs::path first = dir.path / L"first", second = dir.path / L"second", third = dir.path / L"third";
    REQUIRE(!writeFileAtomic(first, "1"));
    CHECK(!moveFileNoReplace(first, second));
    CHECK(!fs::exists(first));
    CHECK_EQ(content(second), std::string("1"));

    REQUIRE(!writeFileAtomic(third, "3"));
    CHECK_EQ(moveFileNoReplace(third, second).code, ErrorCode::FileExists);
    CHECK_EQ(content(second), std::string("1"));
    CHECK_EQ(content(third), std::string("3"));
    {
        const UniqueFile holder = hold(third, FILE_SHARE_READ | FILE_SHARE_WRITE);  // без права удаления
        REQUIRE(holder);
        CHECK_EQ(moveFileNoReplace(third, first).code, ErrorCode::Busy);
    }
    CHECK(fs::exists(third));
    CHECK(!fs::exists(first));
}

TEST(platform_folders) {
    const TempDir dir(L"folders");
    const fs::path nested = dir.path / L"а" / L"б";
    const Result<std::uint64_t> space = freeSpace(nested);  // папки ещё нет
    CHECK(space);
    CHECK(space && *space > 0);
    CHECK(!probeFolder(nested));
    CHECK(fs::is_directory(nested));
    CHECK_EQ(entries(nested), std::size_t{0});
    CHECK_EQ(probeFolder(fs::path(L"relative")).code, ErrorCode::FolderUnavailable);
    REQUIRE(!writeFileAtomic(dir.path / L"file", "x"));
    CHECK_EQ(probeFolder(dir.path / L"file").code, ErrorCode::FolderUnavailable);
    CHECK_EQ(openFolder(dir.path / L"file").code, ErrorCode::FolderUnavailable);
}

TEST(platform_folder_access_denied) {
    const TempDir dir(L"denied");
    const fs::path closed = dir.path / L"closed";
    fs::create_directories(closed);
    // Запрещаем только создание файлов и папок: читать и вернуть права по-прежнему можно.
    REQUIRE(setDacl(closed, L"D:P(D;;0x6;;;WD)(A;OICI;FA;;;WD)"));
    const Error probe = probeFolder(closed);
    const Error write = writeFileAtomic(closed / L"f", "x");
    CHECK(setDacl(closed, L"D:(A;OICI;FA;;;WD)"));
    CHECK_EQ(probe.code, ErrorCode::AccessDenied);
    CHECK_EQ(write.code, ErrorCode::AccessDenied);
    CHECK(!probeFolder(closed));
}

TEST(platform_shell_rejects) {
    const TempDir dir(L"shell");
    CHECK_EQ(openSettingsUri(L"https://example.invalid").code, ErrorCode::InvalidArgument);
    CHECK_EQ(openSettingsUri(nullptr).code, ErrorCode::InvalidArgument);
    const fs::path missing = dir.path / L"missing.mp4";
    CHECK(openWithDefaultApp(missing));
    CHECK(revealInExplorer(missing));
    CHECK(moveToRecycleBin(missing));
}

TEST(platform_recycle_bin) {
    const TempDir dir(L"recycle");
    const fs::path file = dir.path / L"sk-test-recycle.txt";
    REQUIRE(!writeFileAtomic(file, "x"));
    const Error error = moveToRecycleBin(file);
    if (error.code == ErrorCode::NotSupported) {
        std::printf("  ПРОПУСК: корзина для временной папки недоступна\n");
        CHECK(fs::exists(file));  // без корзины файл не должен пропасть
        return;
    }
    CHECK(!error);
    CHECK(!fs::exists(file));
}

TEST(platform_app_data_and_sync_roots) {
    const TempDir dir(L"appdata");
    const EnvOverride data(L"SK_DATA_DIR", (dir.path / L"data").wstring());
    CHECK(appDataFolder() == dir.path / L"data");
    CHECK(fs::is_directory(dir.path / L"data"));

    const EnvOverride drive(L"OneDrive", (dir.path / L"cloud").wstring());
    bool found = false;
    for (const fs::path& root : syncRoots()) found = found || root == dir.path / L"cloud";
    CHECK(found);
    CHECK(!knownFolders().profile.empty());
}

TEST(platform_journal) {
    const TempDir dir(L"journal");
    const EnvOverride data(L"SK_DATA_DIR", dir.path.wstring());
    journal("test.first", "path=C:\\Users\\name");
    journalError("test.error", Error{ErrorCode::DiskFull, 112});
    const std::string start = journalText();
    CHECK(start.find("test.first") != std::string::npos);
    CHECK(start.find("test.error") != std::string::npos);
    CHECK(start.find('\\') == std::string::npos);  // пути не проходят
    CHECK(start.find("native=0x00000070") != std::string::npos);

    const std::string detail(160, 'a');
    for (int i = 0; i < 3'200; ++i) journal("test.fill", detail);
    journal("test.last");
    const fs::path current = dir.path / L"logs" / L"events.log";
    const fs::path previous = dir.path / L"logs" / L"events.1.log";
    CHECK(fs::exists(previous));
    CHECK(fs::file_size(current) <= 512u * 1024u);
    CHECK(fs::file_size(previous) <= 512u * 1024u);
    const std::string text = journalText();
    CHECK(text.find("test.last") != std::string::npos);
    CHECK(text.size() <= 1024u * 1024u);
}

TEST(platform_autostart) {
    constexpr const wchar_t* kRun = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr const wchar_t* kApproved =
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    constexpr const wchar_t* kValue = L"Shtrihkadr";
    const SavedValue run(kRun, kValue);
    const SavedValue approved(kApproved, kValue);
    ::RegDeleteKeyValueW(HKEY_CURRENT_USER, kRun, kValue);
    ::RegDeleteKeyValueW(HKEY_CURRENT_USER, kApproved, kValue);

    CHECK_EQ(autostartState(), AutostartState::Off);
    CHECK(!setAutostart(true));
    CHECK_EQ(autostartState(), AutostartState::On);
    wchar_t command[1024]{};
    DWORD size = sizeof(command);
    CHECK_EQ(::RegGetValueW(HKEY_CURRENT_USER, kRun, kValue, RRF_RT_REG_SZ, nullptr, command, &size),
             static_cast<LSTATUS>(ERROR_SUCCESS));
    const std::wstring text = command;
    CHECK(text.size() > 10 && text.front() == L'"' && text.ends_with(L"\" --login"));

    // Пользователь выключил запись в «Автозагрузке»: выбор не отменяется.
    const BYTE disabled[12] = {3};
    REQUIRE(::RegSetKeyValueW(HKEY_CURRENT_USER, kApproved, kValue, REG_BINARY, disabled, sizeof(disabled)) ==
            ERROR_SUCCESS);
    CHECK_EQ(autostartState(), AutostartState::DisabledByWindows);
    CHECK_EQ(setAutostart(true).code, ErrorCode::AccessDenied);
    BYTE after[12]{};
    DWORD afterSize = sizeof(after);
    CHECK_EQ(::RegGetValueW(HKEY_CURRENT_USER, kApproved, kValue, RRF_RT_REG_BINARY, nullptr, after, &afterSize),
             static_cast<LSTATUS>(ERROR_SUCCESS));
    CHECK(std::memcmp(after, disabled, sizeof(disabled)) == 0);

    const BYTE enabled[12] = {2};
    REQUIRE(::RegSetKeyValueW(HKEY_CURRENT_USER, kApproved, kValue, REG_BINARY, enabled, sizeof(enabled)) ==
            ERROR_SUCCESS);
    CHECK_EQ(autostartState(), AutostartState::On);
    CHECK(!setAutostart(false));
    CHECK_EQ(autostartState(), AutostartState::Off);
    CHECK(!setAutostart(false));  // повторное выключение не ошибка
}

TEST(platform_monitors) {
    const std::vector<MonitorInfo> monitors = enumerateMonitors();
    if (monitors.empty()) {
        std::printf("  ПРОПУСК: в сеансе нет мониторов\n");
        return;
    }
    CHECK(monitors.front().primary);
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        const MonitorInfo& info = monitors[i];
        CHECK_EQ(info.number, static_cast<int>(i) + 1);
        CHECK(!info.bounds.empty());
        CHECK(!info.work.empty());
        CHECK(!info.name.empty());
        CHECK(info.dpi >= 96);
        const auto byDevice = findMonitor(info.device);
        const auto byHandle = findMonitor(info.handle);
        CHECK(byDevice && byDevice->handle == info.handle);
        CHECK(byHandle && byHandle->device == info.device);
    }
    CHECK_EQ(monitorAreas(monitors).size(), monitors.size());
    CHECK(monitorKey(L"\\\\.\\DISPLAY1") != 0);
    CHECK(monitorKey(L"\\\\.\\DISPLAY1") != monitorKey(L"\\\\.\\DISPLAY2"));
}

TEST(platform_own_window) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = ::DefWindowProcW;
    wc.hInstance = ::GetModuleHandleW(nullptr);
    wc.lpszClassName = L"SkPlatformTestWindow";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    ::RegisterClassW(&wc);
    const HWND window = ::CreateWindowExW(0, wc.lpszClassName, L"SK test window", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                          100, 100, 400, 300, nullptr, nullptr, wc.hInstance, nullptr);
    REQUIRE(window != nullptr);
    ::SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    ::UpdateWindow(window);
    pumpMessages();

    const auto info = describeWindow(window);
    CHECK(info.has_value());
    if (info) {
        CHECK(info->title == L"SK test window");
        CHECK_EQ(info->processId, ::GetCurrentProcessId());
        CHECK(!info->app.empty());
        CHECK(!info->exePath.empty());
        CHECK(!info->minimized);
        CHECK(info->frame.w > 300 && info->frame.w <= 400);
        CHECK(info->frame.h > 200 && info->frame.h <= 300);
        const POINT center{info->frame.x + info->frame.w / 2, info->frame.y + info->frame.h / 2};
        DWORD owner = 0;
        ::GetWindowThreadProcessId(::WindowFromPoint(center), &owner);
        if (owner == ::GetCurrentProcessId()) CHECK(pointHitsWindow(center, window));
        else std::printf("  ПРОПУСК: тестовое окно чем-то перекрыто\n");
        CHECK(!pointHitsWindow(center, nullptr));
        CHECK(!pointHitsWindow(POINT{-30'000, -30'000}, window));
    }
    CHECK(windowDpi(window) >= 96);
    for (const WindowInfo& other : enumerateWindows()) {
        CHECK(other.processId != ::GetCurrentProcessId());
        CHECK(!other.title.empty());
        CHECK(!other.frame.empty());
    }
    ::DestroyWindow(window);
    pumpMessages();
    CHECK(!describeWindow(window));
}

TEST(platform_png_roundtrip) {
    const TempDir dir(L"png");
    const fs::path file = dir.path / L"Снимок.png";
    const Image source = gradient(37, 23);  // нечётная ширина проверяет выравнивание строк
    REQUIRE(!savePng(source, file));
    const Result<Image> loaded = loadImage(file);
    REQUIRE(loaded);
    CHECK(loaded->size == source.size);
    REQUIRE(loaded->bgra.size() == source.bgra.size());
    bool colors = true, opaque = true;
    for (std::size_t i = 0; i < source.bgra.size(); i += 4) {
        colors = colors && std::memcmp(&source.bgra[i], &loaded->bgra[i], 3) == 0;
        opaque = opaque && loaded->bgra[i + 3] == 255;
    }
    CHECK(colors);
    CHECK(opaque);
    CHECK_EQ(savePng(source, file).code, ErrorCode::FileExists);
    CHECK_EQ(entries(dir.path), std::size_t{1});
    CHECK_EQ(savePng(Image{}, dir.path / L"empty.png").code, ErrorCode::InvalidArgument);
    CHECK(!loadImage(dir.path / L"нет.png"));
    REQUIRE(!writeFileAtomic(dir.path / L"broken.png", "not an image at all"));
    CHECK_EQ(loadImage(dir.path / L"broken.png").error().code, ErrorCode::Corrupted);
}

TEST(platform_clipboard_image) {
    if (!clipboardAvailable()) return;
    const Image source = gradient(16, 8);
    REQUIRE(!copyImageToClipboard(nullptr, source));
    CHECK(::IsClipboardFormatAvailable(::RegisterClipboardFormatW(L"PNG")));
    REQUIRE(::OpenClipboard(nullptr));
    const HANDLE data = ::GetClipboardData(CF_DIBV5);
    const auto* bytes = data ? static_cast<const BYTE*>(::GlobalLock(data)) : nullptr;
    CHECK(bytes != nullptr);
    if (bytes != nullptr) {
        BITMAPV5HEADER header{};
        std::memcpy(&header, bytes, sizeof(header));
        CHECK_EQ(header.bV5Width, static_cast<LONG>(16));
        CHECK_EQ(header.bV5Height, static_cast<LONG>(8));
        // Строки идут снизу вверх: первая в блоке — нижняя строка картинки.
        CHECK(std::memcmp(bytes + sizeof(header), source.row(7), 3) == 0);
        ::GlobalUnlock(data);
    }
    ::CloseClipboard();
}

TEST(platform_clipboard_busy) {
    if (!clipboardAvailable()) return;
    const UniqueEvent held = makeEvent(true), release = makeEvent(true);
    bool opened = false;
    std::thread holder([&] {
        const HWND owner =
            ::CreateWindowExW(0, L"STATIC", nullptr, 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        opened = ::OpenClipboard(owner) != FALSE;
        ::SetEvent(held.get());
        ::WaitForSingleObject(release.get(), 5'000);
        if (opened) ::CloseClipboard();
        ::DestroyWindow(owner);
    });
    ::WaitForSingleObject(held.get(), 5'000);
    const Error error = copyImageToClipboard(nullptr, gradient(4, 4));
    ::SetEvent(release.get());
    holder.join();
    if (!opened) {
        std::printf("  ПРОПУСК: не удалось занять буфер обмена\n");
        return;
    }
    CHECK_EQ(error.code, ErrorCode::ClipboardBusy);
}

TEST(platform_clipboard_file) {
    if (!clipboardAvailable()) return;
    const TempDir dir(L"clip-file");
    const fs::path file = dir.path / L"Запись.mp4";
    REQUIRE(!writeFileAtomic(file, "x"));
    REQUIRE(!copyFileToClipboard(nullptr, file));
    REQUIRE(::OpenClipboard(nullptr));
    const auto drop = static_cast<HDROP>(::GetClipboardData(CF_HDROP));
    wchar_t path[1024]{};
    const UINT length = drop ? ::DragQueryFileW(drop, 0, path, 1024) : 0;
    ::CloseClipboard();
    CHECK(length > 0);
    CHECK(fs::path(path) == file);
    CHECK(copyFileToClipboard(nullptr, dir.path / L"нет"));
}
