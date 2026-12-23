#pragma once
#include <memory>

#include "../capture/frame_source.h"
#include "../record/recorder.h"
#include "../render/compositor.h"

namespace sk {

// Снимок, который ещё не покинул память. Экспорт разрешён, только если rule == ExportNow
// либо пользователь подтвердил проверку.
struct PendingShot {
    Image image;               // при ExportNow — готовый результат; иначе исходник для проверки
    GeometryKey geometry;
    ShotRule rule = ShotRule::ExportNow;
    std::vector<Mask> masks;   // перенесённые маски в координатах image
    TargetKind source = TargetKind::None;
};

// Стоп-кадр монитора для «Новой области»: запоминается в момент вызова команды.
// Маски того же момента едут вместе с кадром: сеанс может закончиться раньше, чем выбрана область.
struct FrozenMonitor {
    MonitorInfo monitor;
    Image image;
    MaskSet masks;
    VideoOrigin video;
    Scene overlay;  // только указатель момента съёмки; пуст, если в PNG он не нужен
};

// Снимки не трогают ролик: свой захват, свой композитор. Вызывать из рабочего потока.
class ShotService {
public:
    static Result<std::unique_ptr<ShotService>> create(Recorder* recorder);
    virtual ~ShotService() = default;

    // Текущий кадр ролика либо выбранного источника (в ожидании), со всеми слоями.
    virtual Result<PendingShot> currentFrame(const CaptureTarget& target, const PointerSettings& pointer) = 0;
    virtual Result<PendingShot> capture(const CaptureTarget& target, const PointerSettings& pointer) = 0;
    virtual Result<FrozenMonitor> freeze(const std::wstring& monitorDevice, const PointerSettings& pointer) = 0;
    virtual Result<PendingShot> cropFrozen(const FrozenMonitor& frozen, RectI region) = 0;

    // Применить разметку, маски и обрезку редактора к снимку из памяти.
    virtual Result<Image> render(const Image& source, const std::vector<InkShape>& ink,
                                 const std::vector<Mask>& masks, RectI crop) = 0;
};

}  // namespace sk
