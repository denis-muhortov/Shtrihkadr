// Временный опыт: растёт ли число дескрипторов при записи со звуком без предела и что это за файлы.
#include "handle_count.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;

namespace {

// Виды файловых дескрипторов: диск (с именем), устройство, канал.
std::map<std::wstring, int> files() {
    using QueryProcess = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    using QueryObject = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const auto queryProcess = handletest::detail::nt<QueryProcess>("NtQueryInformationProcess");
    static const auto queryObject = handletest::detail::nt<QueryObject>("NtQueryObject");
    std::map<std::wstring, int> found;
    std::vector<ULONG_PTR> buffer(1 << 16);
    if (queryProcess(::GetCurrentProcess(), 51, buffer.data(), static_cast<ULONG>(buffer.size() * sizeof(ULONG_PTR)), nullptr) < 0) return found;
    const auto* snapshot = reinterpret_cast<const handletest::detail::Snapshot*>(buffer.data());
    for (ULONG_PTR i = 0; i < snapshot->count; ++i) {
        const HANDLE handle = snapshot->entries[i].handle;
        ULONG_PTR info[128]{};
        if (queryObject(handle, 2, info, sizeof(info), nullptr) < 0) continue;
        const auto* type = reinterpret_cast<const handletest::detail::TypeName*>(info);
        if (std::wstring(type->text, type->bytes / sizeof(wchar_t)) != L"File") continue;
        const DWORD kind = ::GetFileType(handle);
        std::wstring name = L"вид " + std::to_wstring(kind) + L" доступ " + std::to_wstring(snapshot->entries[i].access);
        if (kind == FILE_TYPE_DISK) {
            wchar_t path[600]{};
            if (::GetFinalPathNameByHandleW(handle, path, 600, 0)) name += L" " + std::filesystem::path(path).filename().wstring();
        } else if (kind != FILE_TYPE_PIPE) {
            // Имя устройства: у каналов такой запрос может ждать вечно, у устройств — нет.
            ULONG_PTR text[256]{};
            if (queryObject(handle, 1, text, sizeof(text), nullptr) >= 0) {
                const auto* object = reinterpret_cast<const handletest::detail::TypeName*>(text);
                if (object->text) name += L" " + std::wstring(object->text, object->bytes / sizeof(wchar_t));
            }
        }
        ++found[name];
    }
    return found;
}

void show(const char* title, const handletest::Counts& before, const handletest::Counts& after) {
    std::string line;
    handletest::Counts change = after;
    for (const auto& [name, count] : before) change[name] -= count;
    std::printf("  %s: всего %d;", title, handletest::total(after));
    for (const auto& [name, count] : change)
        if (count) std::printf(" %ls %+d", name.c_str(), count);
    std::printf("\n");
    std::fflush(stdout);
}

void series(const char* folder, bool audio, bool withPause) {
    const Dirs dirs(folder);
    TestWindow window(80, 80, 480, 360);
    Harness h;
    RecordRequest r = request(window.hwnd(), dirs);
    if (!ready(h, r)) return;
    r.audio.speaker = r.audio.microphone = audio;
    const auto cycle = [&] {
        if (!startRecording(h, r)) return;
        pause(300ms);
        if (withPause) {
            CHECK(h.rec->pause().accepted);
            pause(100ms);
            CHECK(h.rec->resume().accepted);
            pause(300ms);
        }
        const auto result = stopAndWait(h);
        h.rec->waitFinished();
        CHECK(result && !result->error);
    };
    for (int i = 0; i < 3; ++i) cycle();
    ::Sleep(300);
    const auto before = handletest::countHandles();
    const auto beforeFiles = files();
    for (int i = 1; i <= 32; ++i) {
        cycle();
        if (i % 4) continue;
        ::Sleep(300);
        show(("после " + std::to_string(i)).c_str(), before, handletest::countHandles());
    }
    show("файлы", beforeFiles, files());
    ::Sleep(12'000);
    show("через 12 с", before, handletest::countHandles());
    show("файлы через 12 с", beforeFiles, files());
}

}  // namespace

TEST(diag_handles_sound_pause) { series("diag-sound-pause", true, true); }
TEST(diag_handles_sound) { series("diag-sound", true, false); }
TEST(diag_handles_silent_pause) { series("diag-pause", false, true); }
