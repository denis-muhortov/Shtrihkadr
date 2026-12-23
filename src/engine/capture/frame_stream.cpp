// Сеанс Windows.Graphics.Capture: кадры копируются в свои текстуры, пул WGC сразу освобождается.
#include "frame_stream.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <new>
#include <utility>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>

#include "../platform/journal.h"
#include "capture_interop.h"
#include "gpu_lock.h"

namespace sk {
namespace {

namespace wgc = winrt::Windows::Graphics::Capture;
using winrt::Windows::Foundation::Metadata::ApiInformation;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface;

constexpr auto kPixelFormat = DirectXPixelFormat::B8G8R8A8UIntNormalized;
constexpr int kBuffers = 2;
constexpr const wchar_t* kSessionType = L"Windows.Graphics.Capture.GraphicsCaptureSession";

winrt::com_ptr<ID3D11Texture2D> surfaceTexture(const IDirect3DSurface& surface) {
    const auto access = surface.as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
    winrt::com_ptr<ID3D11Texture2D> texture;
    winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
    return texture;
}

wgc::GraphicsCaptureItem createItem(const CaptureTarget& target, HMONITOR monitor) {
    const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    wgc::GraphicsCaptureItem item{nullptr};
    const auto iid = winrt::guid_of<wgc::IGraphicsCaptureItem>();
    const HRESULT hr = target.kind == TargetKind::Window
                           ? interop->CreateForWindow(target.window, reinterpret_cast<const GUID&>(iid),
                                                      winrt::put_abi(item))
                           : interop->CreateForMonitor(monitor, reinterpret_cast<const GUID&>(iid),
                                                       winrt::put_abi(item));
    winrt::check_hresult(hr);
    return item;
}

// Служба захвата Windows завершается вместе с последним источником, а канал COM к ней живёт ещё пару минут:
// частые записи и снимки копили бы такие каналы. Поэтому последний источник остаётся до следующего.
void keepService(const wgc::GraphicsCaptureItem& item) {
    struct Kept {
        std::mutex mutex;
        wgc::GraphicsCaptureItem item{nullptr};
    };
    static Kept& kept = *new Kept;  // не разрушается: к выходу из процесса COM уже закрыт
    wgc::GraphicsCaptureItem previous = item;  // прежний отпускается последним, когда новый уже создан
    const std::lock_guard lock(kept.mutex);
    std::swap(kept.item, previous);
}

// Жёлтая рамка: отключается там, где Windows это умеет. Отказ не мешает захвату.
void hideBorder(const wgc::GraphicsCaptureSession& session) {
    if (!ApiInformation::IsPropertyPresent(kSessionType, L"IsBorderRequired")) return;
    try {
        const auto request = wgc::GraphicsCaptureAccess::RequestAccessAsync(wgc::GraphicsCaptureAccessKind::Borderless);
        // Разрешение приходит позже: повторяем установку, не задерживая открытие источника.
        request.Completed([session](const auto&, winrt::Windows::Foundation::AsyncStatus status) {
            if (status != winrt::Windows::Foundation::AsyncStatus::Completed) return;
            try {
                session.IsBorderRequired(false);
            } catch (const winrt::hresult_error&) {
                journal("capture.border_kept", "after_access");  // сеанс уже закрыт или запрещено
            }
        });
        session.IsBorderRequired(false);
    } catch (const winrt::hresult_error&) {
        journal("capture.border_kept", "unavailable");
    }
}

void limitRate(const wgc::GraphicsCaptureSession& session) {
    if (!ApiInformation::IsPropertyPresent(kSessionType, L"MinUpdateInterval")) return;
    try {
        // Чуть меньше интервала 60 кадров/с, чтобы не копировать кадры 144-герцового монитора.
        session.MinUpdateInterval(winrt::Windows::Foundation::TimeSpan{150'000});
    } catch (const winrt::hresult_error&) {
        journal("capture.interval_default");
    }
}

}  // namespace

FrameStream::FrameStream(std::shared_ptr<GraphicsDevice> device, CaptureTarget target, FrameSource::Callback callback)
    : device_(std::move(device)), target_(std::move(target)), callback_(std::move(callback)) {}

FrameStream::~FrameStream() { stop(); }

Error FrameStream::start() {
    if (target_.kind == TargetKind::Window) {
        dpi_ = windowDpi(target_.window);
    } else {
        const auto monitor = targetMonitor(target_);
        if (!monitor) return Error{ErrorCode::SourceUnavailable};
        monitor_ = monitor->handle;
        monitorSize_ = monitor->bounds.size();
        dpi_ = monitor->dpi;
        rotation_ = monitor->rotation;
    }
    if (const Error error = openSession()) return error;
    try {
        watchdog_ = std::thread([self = shared_from_this()] { self->watch(); });
    } catch (const std::exception&) {
        return Error{ErrorCode::CaptureFailed};
    }
    return {};
}

Error FrameStream::openSession() {
    try {
        const auto item = createItem(target_, monitor_.load());
        keepService(item);
        const auto size = item.Size();
        if (size.Width <= 0 || size.Height <= 0) return Error{ErrorCode::CaptureFailed};
        const Pool pool = Pool::CreateFreeThreaded(device_->winrtDevice, kPixelFormat, kBuffers, size);
        const auto session = pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);  // указатель рисует композитор
        hideBorder(session);
        limitRate(session);

        const std::weak_ptr<FrameStream> weak = weak_from_this();
        const auto arrived = pool.FrameArrived([weak](const Pool& sender, const auto&) {
            if (const auto self = weak.lock()) self->onFrame(sender);
        });
        const auto closed = item.Closed([weak](const auto&, const auto&) {
            if (const auto self = weak.lock()) {
                try {
                    Events events;
                    self->close(events);
                    self->dispatch(events);
                } catch (const std::exception&) {
                    journal("capture.closed_handler_failed");
                }
            }
        });
        {
            const std::lock_guard lock(frameMutex_);
            item_ = item;
            pool_ = pool;
            session_ = session;
            arrivedToken_ = arrived;
            closedToken_ = closed;
            poolSize_ = {size.Width, size.Height};
        }
        session.StartCapture();
        return {};
    } catch (const winrt::hresult_error& error) {
        const HRESULT hr = error.code();
        return hrError(hr == E_ACCESSDENIED ? ErrorCode::CaptureDenied : ErrorCode::CaptureFailed, hr);
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::CaptureFailed, E_OUTOFMEMORY);
    }
}

void FrameStream::closeSession() {
    wgc::GraphicsCaptureItem item{nullptr};
    Pool pool{nullptr};
    wgc::GraphicsCaptureSession session{nullptr};
    winrt::event_token arrived{};
    winrt::event_token closed{};
    {
        const std::lock_guard lock(frameMutex_);
        item = std::exchange(item_, nullptr);
        pool = std::exchange(pool_, nullptr);
        session = std::exchange(session_, nullptr);
        arrived = arrivedToken_;
        closed = closedToken_;
    }
    // Close вне замка: WGC может дожидаться обработчика, который ждёт этот замок.
    try {
        if (pool) pool.FrameArrived(arrived);
        if (item) item.Closed(closed);
        if (session) session.Close();
        if (pool) pool.Close();
    } catch (const winrt::hresult_error& error) {
        journalError("capture.close_failed", hrError(ErrorCode::CaptureFailed, error.code()));
    }
}

void FrameStream::onFrame(const Pool& pool) {
    Events events;
    try {
        const std::lock_guard lock(frameMutex_);
        if (stopping_ || !pool_ || pool != pool_) return;
        takeFrame(pool, events);
    } catch (const winrt::hresult_error& error) {
        const auto code = device_->lost() ? ErrorCode::GraphicsDeviceLost : ErrorCode::CaptureFailed;
        fail(hrError(code, error.code()), events);
    } catch (const std::exception&) {
        fail(Error{ErrorCode::CaptureFailed}, events);
    }
    dispatch(events);
}

void FrameStream::takeFrame(const Pool& pool, Events& events) {
    auto frame = pool.TryGetNextFrame();
    if (!frame) return;
    // Нужен только самый свежий кадр: очередь не накапливается.
    while (auto next = pool.TryGetNextFrame()) {
        frame.Close();
        frame = next;
    }
    // Свёрнутое окно отдаёт служебный размер: ни кадр, ни размер пула по нему не меняем.
    if (target_.kind == TargetKind::Window && ::IsIconic(target_.window)) {
        frame.Close();
        return;
    }
    const auto content = frame.ContentSize();
    const SizeI contentSize{content.Width, content.Height};
    if (!contentSize.empty()) copyFrame(frame, contentSize, events);
    frame.Close();
    // И после отброшенного кадра: иначе повёрнутый монитор остался бы с обрезающим буфером.
    if (!contentSize.empty() && contentSize != poolSize_) {
        pool.Recreate(device_->winrtDevice, kPixelFormat, kBuffers, content);
        poolSize_ = contentSize;
    }
}

void FrameStream::copyFrame(const wgc::Direct3D11CaptureFrame& frame, SizeI contentSize, Events& events) {
    const auto source = surfaceTexture(frame.Surface());
    D3D11_TEXTURE2D_DESC desc{};
    source->GetDesc(&desc);
    // Всё за пределами ContentSize — мусор; всё, что не поместилось в буфер, отсутствует.
    const RectI available{0, 0, std::min(contentSize.w, static_cast<int>(desc.Width)),
                          std::min(contentSize.h, static_cast<int>(desc.Height))};
    RectI wanted{0, 0, contentSize.w, contentSize.h};
    SizeI monitorSize;
    {
        const std::lock_guard lock(stateMutex_);
        monitorSize = monitorSize_;
    }
    // Кадр должен быть уже повёрнут. Переставленные стороны означают, что координаты неверны.
    const bool swapped =
        monitorSize.w != monitorSize.h && contentSize.w == monitorSize.h && contentSize.h == monitorSize.w;
    if (target_.kind != TargetKind::Window && swapped) return;
    if (target_.kind == TargetKind::Region) wanted = intersect(target_.region, wanted);
    if (wanted.empty()) {
        fail(Error{ErrorCode::SourceUnavailable}, events);
        return;
    }
    // Масштаб читается для каждого кадра: перерисованное по-новому содержимое не должно пройти
    // проверку масок под прежней геометрией до очередного обхода сторожевого потока.
    const unsigned dpi = currentDpi();
    GeometryKey geometry;
    geometry.size = wanted.size();
    if (target_.kind == TargetKind::Region) geometry.monitor = contentSize;
    {
        const std::lock_guard lock(stateMutex_);
        if (dpi != 0) dpi_ = dpi;
        geometry.dpi = dpi_;
        geometry.rotation = rotation_;
    }
    auto texture = textures_.acquire(*device_->d3d, wanted.size());
    const RectI copy = intersect(wanted, available);
    {
        const GpuLock gpu(*device_);
        if (copy.size() != wanted.size()) {
            winrt::com_ptr<ID3D11RenderTargetView> view;
            winrt::check_hresult(device_->d3d->CreateRenderTargetView(texture.get(), nullptr, view.put()));
            const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            device_->context->ClearRenderTargetView(view.get(), black);
        }
        if (!copy.empty()) {
            const D3D11_BOX box{static_cast<UINT>(copy.x),       static_cast<UINT>(copy.y),        0,
                                static_cast<UINT>(copy.right()), static_cast<UINT>(copy.bottom()), 1};
            device_->context->CopySubresourceRegion(texture.get(), 0, static_cast<UINT>(copy.x - wanted.x),
                                                    static_cast<UINT>(copy.y - wanted.y), 0, source.get(), 0, &box);
        }
    }
    publish(std::move(texture), geometry, frame.SystemRelativeTime().count(), events);
}

unsigned FrameStream::currentDpi() const {
    if (target_.kind == TargetKind::Window) return windowDpi(target_.window);
    UINT x = 0;
    UINT y = 0;
    if (FAILED(::GetDpiForMonitor(monitor_.load(), MDT_EFFECTIVE_DPI, &x, &y))) return 0;
    return x;
}

void FrameStream::publish(winrt::com_ptr<ID3D11Texture2D> texture, const GeometryKey& geometry, Ticks time,
                          Events& events) {
    const std::lock_guard lock(stateMutex_);
    if (!lastGeometry_) {
        events.push_back({SourceEvent::FirstFrame, {}});
    } else if (*lastGeometry_ != geometry) {
        events.push_back({SourceEvent::GeometryChanged, {}});
    }
    lastGeometry_ = geometry;
    latest_ = SourceFrame{std::move(texture), geometry, time, ++sequence_};
    changed_.notify_all();
}

std::optional<SourceFrame> FrameStream::latest() const {
    const std::lock_guard lock(stateMutex_);
    return latest_;
}

Result<SourceFrame> FrameStream::waitFresh(Ticks notBefore, int timeoutMs) {
    std::unique_lock lock(stateMutex_);
    changed_.wait_for(lock, std::chrono::milliseconds(std::max(timeoutMs, 0)), [&] {
        return stopping_ || closed_ || failure_ || minimized_ || (latest_ && latest_->time >= notBefore);
    });
    if (stopping_) return Error{ErrorCode::Cancelled};
    if (closed_) return Error{ErrorCode::SourceUnavailable};
    if (failure_) return failure_;
    if (minimized_) return Error{ErrorCode::SourceMinimized};
    // Статичный экран не присылает кадров: последний известный остаётся верным.
    if (latest_) return *latest_;
    return Error{ErrorCode::CaptureFailed, static_cast<std::int32_t>(HRESULT_FROM_WIN32(ERROR_TIMEOUT))};
}

TargetState FrameStream::state() const {
    TargetState state;
    try {
        state = inspectTarget(target_);
    } catch (const std::exception&) {
        return TargetState{};
    }
    const std::lock_guard lock(stateMutex_);
    if (closed_) state.status = TargetStatus::Gone;
    // Маски сверяются с геометрией кадров: она главнее геометрии рамки окна.
    if (state.status != TargetStatus::Gone && latest_) state.geometry = latest_->geometry;
    return state;
}

void FrameStream::close(Events& events) {
    const std::lock_guard lock(stateMutex_);
    if (closed_) return;
    closed_ = true;
    events.push_back({SourceEvent::Closed, Error{ErrorCode::SourceUnavailable}});
    changed_.notify_all();
}

void FrameStream::fail(Error error, Events& events) {
    const std::lock_guard lock(stateMutex_);
    if (failure_ || closed_) return;
    failure_ = error;
    journalError("capture.failed", error);
    events.push_back({SourceEvent::Failed, error});
    changed_.notify_all();
}

void FrameStream::dispatch(const Events& events) {
    if (events.empty() || !callback_) return;
    const std::lock_guard lock(callbackMutex_);
    for (const Event& event : events) {
        if (stopping_) return;
        try {
            callback_(event.kind, event.error);
        } catch (...) {
            journal("capture.callback_failed");  // чужое исключение не должно уйти в поток WinRT
        }
    }
}

}  // namespace sk
