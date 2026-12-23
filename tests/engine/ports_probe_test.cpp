// Временный зонд: кто открывает порты ALPC, которые остаются после захвата. Удаляется вместе с причиной.
#include "../../src/engine/platform/win.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>

#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "../../src/engine/capture/capture_interop.h"
#include "../../src/engine/capture/frame_source.h"
#include "../../src/engine/shot/shot_service.h"
#include "handle_count.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;

namespace {

namespace wgc = winrt::Windows::Graphics::Capture;

struct Text {
    USHORT bytes;
    USHORT capacity;
    const wchar_t* text;
};
struct Attributes {
    ULONG length;
    HANDLE root;
    const Text* name;
};

std::mutex g_mutex;
std::map<HANDLE, std::string> g_ports;
std::atomic<bool> g_on{false};

std::string narrow(const wchar_t* text, std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) out.push_back(text[i] < 128 ? static_cast<char>(text[i]) : '?');
    return out;
}
std::string nameOf(const Text* text) {
    return text && text->text ? narrow(text->text, text->bytes / sizeof(wchar_t)) : std::string("-");
}

std::string callers() {
    void* frames[40]{};
    const USHORT count = ::RtlCaptureStackBackTrace(2, 40, frames, nullptr);
    std::string out, last;
    for (USHORT i = 0; i < count; ++i) {
        HMODULE module = nullptr;
        wchar_t path[MAX_PATH]{};
        ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             static_cast<const wchar_t*>(frames[i]), &module);
        const DWORD length = module ? ::GetModuleFileNameW(module, path, MAX_PATH) : 0;
        const wchar_t* slash = length ? std::wcsrchr(path, L'\\') : nullptr;
        const std::string name = slash ? narrow(slash + 1, std::wcslen(slash + 1)) : std::string("?");
        if (name != last) out += (out.empty() ? "" : " < ") + name;
        last = name;
    }
    return out;
}

std::string processName(DWORD id) {
    const HANDLE process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    wchar_t path[MAX_PATH]{};
    DWORD size = MAX_PATH;
    std::string name = std::to_string(id);
    if (process && ::QueryFullProcessImageNameW(process, 0, path, &size)) {
        const wchar_t* slash = std::wcsrchr(path, L'\\');
        if (slash) name = narrow(slash + 1, std::wcslen(slash + 1));
    }
    if (process) ::CloseHandle(process);
    return name;
}

void remember(LONG status, const HANDLE* port, std::string what) {
    if (!g_on || status < 0 || !port || !*port) return;
    what += "  [" + callers() + "]";
    const std::lock_guard lock(g_mutex);
    g_ports[*port] = std::move(what);
}

using Connect = LONG(NTAPI*)(HANDLE*, const Text*, void*, void*, ULONG, void*, void*, void*, void*, void*, void*);
using ConnectEx = LONG(NTAPI*)(HANDLE*, const Attributes*, void*, void*, ULONG, void*, void*, void*, void*, void*, void*);
using Accept = LONG(NTAPI*)(HANDLE*, HANDLE, ULONG, void*, void*, void*, const BYTE*, void*, BOOLEAN);
using Create = LONG(NTAPI*)(HANDLE*, const Attributes*, void*);
Connect g_connect = nullptr;
ConnectEx g_connectEx = nullptr;
Accept g_accept = nullptr;
Create g_create = nullptr;

LONG NTAPI onConnect(HANDLE* port, const Text* name, void* a, void* b, ULONG c, void* d, void* e, void* f, void* g,
                     void* h, void* i) {
    const LONG status = g_connect(port, name, a, b, c, d, e, f, g, h, i);
    ULONG_PTR server = 0;
    if (status >= 0 && e) std::memcpy(&server, static_cast<const BYTE*>(e) + 8, sizeof(server));
    remember(status, port, "connect " + nameOf(name).substr(0, 17) + " " + processName(static_cast<DWORD>(server)) + " #" +
                               std::to_string(server));
    return status;
}
LONG NTAPI onConnectEx(HANDLE* port, const Attributes* name, void* a, void* b, ULONG c, void* d, void* e, void* f,
                       void* g, void* h, void* i) {
    const LONG status = g_connectEx(port, name, a, b, c, d, e, f, g, h, i);
    remember(status, port, "connectEx " + (name ? nameOf(name->name) : std::string("-")));
    return status;
}
LONG NTAPI onAccept(HANDLE* port, HANDLE server, ULONG a, void* b, void* c, void* d, const BYTE* message, void* e,
                    BOOLEAN accepted) {
    ULONG_PTR client = 0;
    if (message) std::memcpy(&client, message + 8, sizeof(client));  // PORT_MESSAGE.ClientId.UniqueProcess
    const LONG status = g_accept(port, server, a, b, c, d, message, e, accepted);
    if (accepted) remember(status, port, "accept from " + processName(static_cast<DWORD>(client)));
    return status;
}
LONG NTAPI onCreate(HANDLE* port, const Attributes* name, void* a) {
    const LONG status = g_create(port, name, a);
    remember(status, port, "create " + (name ? nameOf(name->name) : std::string("-")));
    return status;
}

// Заглушка ntdll: mov r10,rcx; mov eax,N; … Номер переносится в свою копию, начало заменяется переходом.
template <class F>
bool hook(const char* name, F replacement, F& original) {
    auto* code = reinterpret_cast<BYTE*>(
        reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), name)));
    if (!code || code[0] != 0x4C || code[1] != 0x8B || code[2] != 0xD1 || code[3] != 0xB8) return false;
    auto* copy = static_cast<BYTE*>(::VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!copy) return false;
    std::memcpy(copy, code, 8);
    const BYTE tail[] = {0x0F, 0x05, 0xC3};
    std::memcpy(copy + 8, tail, sizeof(tail));
    original = reinterpret_cast<F>(reinterpret_cast<void*>(copy));
    BYTE jump[14] = {0xFF, 0x25, 0, 0, 0, 0};
    const void* address = reinterpret_cast<void*>(replacement);
    std::memcpy(jump + 6, &address, sizeof(address));
    DWORD old = 0;
    if (!::VirtualProtect(code, sizeof(jump), PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(code, jump, sizeof(jump));
    ::VirtualProtect(code, sizeof(jump), old, &old);
    ::FlushInstructionCache(::GetCurrentProcess(), code, sizeof(jump));
    return true;
}

std::set<HANDLE> openHandles() {
    using Query = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const auto query = handletest::detail::nt<Query>("NtQueryInformationProcess");
    std::set<HANDLE> open;
    std::vector<ULONG_PTR> buffer(1 << 16);
    if (query(::GetCurrentProcess(), 51, buffer.data(), static_cast<ULONG>(buffer.size() * sizeof(ULONG_PTR)), nullptr) < 0)
        return open;
    const auto* snapshot = reinterpret_cast<const handletest::detail::Snapshot*>(buffer.data());
    for (ULONG_PTR i = 0; i < snapshot->count; ++i) open.insert(snapshot->entries[i].handle);
    return open;
}

template <class F>
void probe(const char* what, F&& body, int cycles = 6) {
    for (int i = 0; i < 2; ++i) body();
    ::Sleep(300);
    {
        const std::lock_guard lock(g_mutex);
        g_ports.clear();
    }
    const auto before = handletest::countHandles();
    g_on = true;
    for (int i = 0; i < cycles; ++i) body();
    ::Sleep(300);
    g_on = false;
    handletest::printGrowth(what, before, handletest::countHandles(), cycles);
    const auto open = openHandles();
    std::map<std::string, int> left, closed;
    const std::lock_guard lock(g_mutex);
    for (const auto& [port, text] : g_ports) ++(open.count(port) ? left : closed)[text];
    for (const auto& [text, count] : left) std::printf("    остался x%d %s\n", count, text.c_str());
    for (const auto& [text, count] : closed) std::printf("    закрыт  x%d %s\n", count, text.c_str());
}

[[maybe_unused]] void raw(const GraphicsDevice& device, HWND window, bool border, bool request) {
    const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    wgc::GraphicsCaptureItem item{nullptr};
    const auto iid = winrt::guid_of<wgc::IGraphicsCaptureItem>();
    winrt::check_hresult(interop->CreateForWindow(window, reinterpret_cast<const GUID&>(iid), winrt::put_abi(item)));
    const auto pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
        device.winrtDevice, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, item.Size());
    const auto session = pool.CreateCaptureSession(item);
    if (request) (void)wgc::GraphicsCaptureAccess::RequestAccessAsync(wgc::GraphicsCaptureAccessKind::Borderless);
    if (border) session.IsBorderRequired(false);
    session.StartCapture();
    ::Sleep(60);
    session.Close();
    pool.Close();
}

bool prepare() {
    return FrameSource::supported() && hook("NtAlpcConnectPort", &onConnect, g_connect) &&
           hook("NtAlpcConnectPortEx", &onConnectEx, g_connectEx) &&
           hook("NtAlpcAcceptConnectPort", &onAccept, g_accept) && hook("NtAlpcCreatePort", &onCreate, g_create);
}

struct Held {
    wgc::GraphicsCaptureItem item{nullptr};
    wgc::Direct3D11CaptureFramePool pool{nullptr};
    wgc::GraphicsCaptureSession session{nullptr};
};
Held hold(const GraphicsDevice& device, HWND window, int steps) {
    Held held;
    const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    const auto iid = winrt::guid_of<wgc::IGraphicsCaptureItem>();
    winrt::check_hresult(
        interop->CreateForWindow(window, reinterpret_cast<const GUID&>(iid), winrt::put_abi(held.item)));
    if (steps < 2) return held;
    held.pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
        device.winrtDevice, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 1, {16, 16});
    if (steps < 3) return held;
    held.session = held.pool.CreateCaptureSession(held.item);
    return held;
}

}  // namespace

TEST(ports_probe_steps) {
    REQUIRE(prepare());
    TestWindow window(80, 80, 480, 360);
    const CaptureTarget target = CaptureTarget::ofWindow(window.hwnd());
    auto device = GraphicsDevice::create();
    REQUIRE(device.ok());
    const GraphicsDevice& graphics = *device.value();
    const auto once = [&] { CHECK(captureOnce(device.value(), target).ok()); };
    probe("только IsSupported", [] { (void)wgc::GraphicsCaptureSession::IsSupported(); });
    probe("только источник", [&] { (void)hold(graphics, window.hwnd(), 1); });
    probe("источник и пул", [&] { (void)hold(graphics, window.hwnd(), 2); });
    probe("источник, пул и сеанс без старта", [&] { (void)hold(graphics, window.hwnd(), 3); });
    probe("captureOnce", once);
    {
        const Held item = hold(graphics, window.hwnd(), 1);
        probe("captureOnce, удержан источник", once);
    }
    {
        const Held session = hold(graphics, window.hwnd(), 3);
        probe("captureOnce, удержан сеанс без старта", once);
    }
    {
        Held session = hold(graphics, window.hwnd(), 3);
        session.item = nullptr;
        session.pool.Close();
        session.pool = nullptr;
        probe("captureOnce, удержан сеанс с закрытым пулом", once);
    }
    probe("captureOnce в конце", once);
}

// Кэш или утечка: освобождает ли COM каналы завершившихся процессов сам и когда.
TEST(ports_probe_expiry) {
    REQUIRE(prepare());
    TestWindow window(80, 80, 480, 360);
    const CaptureTarget target = CaptureTarget::ofWindow(window.hwnd());
    auto device = GraphicsDevice::create();
    REQUIRE(device.ok());
    const auto ports = [] { return handletest::countHandles()[L"ALPC Port"]; };
    std::printf("  до: %d\n", ports());
    for (int i = 0; i < 10; ++i) CHECK(captureOnce(device.value(), target).ok());
    std::printf("  после 10 захватов: %d\n", ports());
    for (int minute = 1; minute <= 8; ++minute) {
        ::Sleep(60'000);
        const int idle = ports();
        CHECK(captureOnce(device.value(), target).ok());
        std::printf("  минута %d: %d, после ещё одного захвата %d\n", minute, idle, ports());
    }
}
