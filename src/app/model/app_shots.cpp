#include <algorithm>

#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "../../engine/shot/image_file.h"
#include "app_core.h"
#include "messages.h"

namespace sk {
namespace {

constexpr int kSavedMs = 7000;

}  // namespace

void AppCore::withShots(std::function<void(ShotService&)> work) {
    shotWork_->post([this, work = std::move(work)] {
        if (!shots_) {
            auto created = ShotService::create(recorder_.get());
            if (!created) {
                const Error error = created.error();
                journalError("shot.create", error);
                post([this, error] { shotFailed(error, {}); });
                return;
            }
            shots_ = std::move(*created);
            const std::lock_guard lock(contextMutex_);
            setShotContext(*shots_, context_);
            shotsReady_ = shots_.get();
        }
        work(*shots_);
    });
}

void AppCore::syncShotContext() {
    // Без этих сведений снимок в ожидании обошёл бы маски, заданные до старта.
    const std::lock_guard lock(contextMutex_);
    context_.video = state_.source ? state_.source->target : CaptureTarget{};
    context_.masks = masks_;
    context_.ink = inkShapes_;
    if (ShotService* service = shotsReady_.load()) setShotContext(*service, context_);
}

void AppCore::shotFailed(const Error& error, const Action& retry) {
    if (error.code == ErrorCode::Cancelled) return;
    CardContent card;
    card.kind = CardKind::Error;
    card.tag = "shot";
    card.title = L"Снимок не получился";
    card.text = errorText(error) + (active() ? L". Запись не прервана." : L".");
    if (retry) card.actions.push_back({L"Повторить", Icon::Refresh, retry, true});
    card.actions.push_back({L"Закрыть", Icon::Close, {}});
    windows_->showCard(std::move(card));
}

void AppCore::shotCurrent() {
    if (!canExecute(Command::ShotCurrent)) {
        if (!active()) execute(Command::ChooseSource);
        return;
    }
    const Action retry = [this] { shotCurrent(); };
    if (!active() && !sourceReady(retry)) return;
    const CaptureTarget target = state_.source->target;
    const PointerSettings pointer = settings_.pointer;
    PointerSettings effective = pointer;
    if (!settings_.shots.includePointer) {
        effective = {};
        effective.showCursor = false;
    }
    withShots([this, target, effective, retry](ShotService& shots) {
        auto shot = std::make_shared<Result<PendingShot>>(shots.currentFrame(target, effective));
        post([this, shot, retry] {
            if (!shot->ok()) shotFailed(shot->error(), retry);
            else finishShot(std::move(**shot));
        });
    });
}

void AppCore::shotOf(const CaptureTarget& target) {
    const Action retry = [this, target] { shotOf(target); };
    PointerSettings pointer = settings_.pointer;
    if (!settings_.shots.includePointer) {
        pointer = {};
        pointer.showCursor = false;
    }
    withShots([this, target, pointer, retry](ShotService& shots) {
        auto shot = std::make_shared<Result<PendingShot>>(shots.capture(target, pointer));
        post([this, shot, retry] {
            if (!shot->ok()) shotFailed(shot->error(), retry);
            else finishShot(std::move(**shot));
        });
    });
}

void AppCore::shotMonitor() {
    const auto monitors = enumerateMonitors();
    if (monitors.size() == 1) {
        shotOf(CaptureTarget::monitor(monitors.front().device));
        return;
    }
    windows_->pickMonitor([this](std::optional<std::wstring> device) {
        if (device) shotOf(CaptureTarget::monitor(*device));
    });
}

void AppCore::shotWindow() {
    windows_->pickWindow([this](HWND window) {
        if (window) shotOf(CaptureTarget::ofWindow(window));
    });
}

void AppCore::shotRegion() {
    if (serviceDepth_ > 0) return;  // выделение уже открыто
    beginService();
    const Action retry = [this] { shotRegion(); };
    // Стоп-кадр берётся в момент команды: сначала экран, на который смотрит пользователь.
    auto monitors = enumerateMonitors();
    POINT cursor{};
    GetCursorPos(&cursor);
    std::stable_partition(monitors.begin(), monitors.end(),
                          [&](const MonitorInfo& m) { return m.bounds.contains(PointI{cursor.x, cursor.y}); });
    withShots([this, monitors, retry](ShotService& shots) {
        auto frozen = std::make_shared<std::vector<FrozenMonitor>>();
        Error error;
        for (const auto& monitor : monitors) {
            auto one = shots.freeze(monitor.device);
            if (one) frozen->push_back(std::move(*one));
            else error = one.error();
        }
        post([this, frozen, error, retry] {
            if (frozen->empty()) {
                endService();
                shotFailed(error, retry);
                return;
            }
            std::optional<AppWindows::RegionChoice> last;
            for (const auto& one : *frozen) {  // при другом разрешении прежняя рамка указывает не туда
                if (lastShotRegion_ && one.monitor.device == lastShotRegion_->device &&
                    one.monitor.bounds.size() == lastShotRegion_->monitor) {
                    last = AppWindows::RegionChoice{lastShotRegion_->device, lastShotRegion_->region};
                }
            }
            windows_->pickRegion(*frozen, last, [this, frozen](std::optional<AppWindows::RegionChoice> choice) {
                endService();
                if (!choice) return;
                const auto it = std::find_if(frozen->begin(), frozen->end(), [&](const FrozenMonitor& f) {
                    return f.monitor.device == choice->monitorDevice;
                });
                if (it == frozen->end()) return;
                lastShotRegion_ = LastRegion{choice->monitorDevice, choice->region, it->monitor.bounds.size()};
                const auto index = static_cast<std::size_t>(it - frozen->begin());
                withShots([this, frozen, index, region = choice->region](ShotService& service) {
                    auto shot = std::make_shared<Result<PendingShot>>(service.cropFrozen((*frozen)[index], region));
                    post([this, shot] {
                        if (!shot->ok()) shotFailed(shot->error(), {});
                        else finishShot(std::move(**shot));
                    });
                });
            });
        });
    });
}

void AppCore::shotLastRegion() {
    if (!lastShotRegion_) {
        shotRegion();
        return;
    }
    const auto monitor = findMonitor(lastShotRegion_->device);
    if (!monitor || monitor->bounds.size() != lastShotRegion_->monitor) {
        lastShotRegion_.reset();  // геометрия другая: прежняя рамка указывает не туда
        shotRegion();
        return;
    }
    shotOf(CaptureTarget::regionOn(lastShotRegion_->device, lastShotRegion_->region));
}

void AppCore::finishShot(PendingShot shot) {
    const bool review = shot.rule != ShotRule::ExportNow || settings_.shots.reviewBeforeSave;
    if (!review) {
        saveShot(std::move(shot.image), {});
        return;
    }
    if (!active()) {
        openShotEditor(std::move(shot));
        return;
    }
    // Во время записи окно проверки не открывается само: фокус остаётся у демонстрируемой программы.
    auto held = std::make_shared<PendingShot>(std::move(shot));
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "shot";
    card.title = held->rule == ShotRule::ReviewFromScratch ? L"Маски нужно проверить заново" : L"Проверьте снимок";
    card.text = L"До подтверждения снимок хранится только в памяти.";
    card.actions.push_back({L"Проверить", Icon::Shield, [this, held] { openShotEditor(std::move(*held)); }, true});
    card.actions.push_back({L"Удалить снимок", Icon::Trash, {}});
    windows_->showCard(std::move(card));
}

void AppCore::openShotEditor(PendingShot shot) {
    beginService();
    windows_->editShot(std::move(shot), [this] { endService(); });
}

void AppCore::saveShot(Image image, std::function<void(bool)> done) {
    const auto shared = std::make_shared<const Image>(std::move(image));
    const Action again = [this, shared, done] { saveShot(*shared, done); };
    if (cloudNotice(MediaKind::Shot, again)) {
        if (done) done(false);  // сохранение продолжится из сообщения и тогда вызовет done(true)
        return;
    }
    const auto target = folder(MediaKind::Shot);
    const bool copy = settings_.shots.copyToClipboard;
    const HWND window = owner();
    shotWork_->post([this, shared, done, again, target, copy, window] {
        Error error = probeFolder(target);
        std::filesystem::path file;
        if (!error) {
            // Имя могли занять между проверкой и переносом: savePng не перезаписывает, берём следующее.
            for (int attempt = 0; attempt < 3; ++attempt) {
                file = uniquePath(target, defaultFileName(MediaKind::Shot, localNow()), [](const auto& p) {
                    std::error_code ec;
                    return std::filesystem::exists(p, ec);
                });
                if (file.empty()) { error = Error{ErrorCode::FileFailed}; break; }
                error = savePng(*shared, file);
                if (error.code != ErrorCode::FileExists) break;
            }
        }
        std::uint64_t bytes = 0;
        if (!error) {
            std::error_code ec;
            bytes = std::filesystem::file_size(file, ec);
        }
        const Error clipboard = !error && copy ? copyImageToClipboard(window, *shared) : Error{};
        post([this, shared, done, again, error, clipboard, file, bytes] {
            if (error) {
                journalError("shot.save", error);
                if (done) done(false);
                folderProblem(MediaKind::Shot, error, again);
                return;
            }
            HistoryItem item;
            item.kind = MediaKind::Shot;
            item.path = pathToUtf8(file);
            item.createdUnix = unixNow();
            item.width = shared->size.w;
            item.height = shared->size.h;
            item.bytes = bytes;
            remember(std::move(item));
            if (done) done(true);
            showShotSaved(file, shared);
            if (clipboard) copyShot(*shared, {});
        });
    });
}

void AppCore::showShotSaved(const std::filesystem::path& file, std::shared_ptr<const Image> image) {
    CardContent card;
    card.kind = CardKind::Success;
    card.tag = "shot";
    card.title = L"Снимок сохранён";
    card.text = file.filename().wstring() + L"\n" + sizeText(image->size);
    card.autoHideMs = kSavedMs;
    const std::string path = pathToUtf8(file);
    card.actions.push_back({L"Скопировать", Icon::Copy, [this, image] { copyShot(*image, {}); }, true, true});
    if (!active()) {
        card.picture = *image;
        card.actions.push_back({L"Разметить копию", Icon::Pen, [this, path] { editCopy(path); }});
        card.actions.push_back({L"Открыть папку", Icon::FolderOpen, [this, path] { revealFile(path); }, false, true});
    }
    windows_->showCard(std::move(card));
}

void AppCore::copyShot(const Image& image, std::function<void(bool)> done) {
    const auto shared = std::make_shared<const Image>(image);
    const HWND window = owner();
    shotWork_->post([this, shared, done, window] {
        const Error error = copyImageToClipboard(window, *shared);
        post([this, shared, done, error] {
            if (done) done(!error);
            CardContent card;
            card.tag = "clipboard";
            if (!error) {
                card.kind = CardKind::Success;
                card.title = L"Снимок скопирован";
                card.autoHideMs = 2500;
            } else {
                card.kind = CardKind::Attention;
                card.title = L"Снимок готов, буфер обмена занят";
                card.text = L"Его держит другая программа.";
                card.actions.push_back({L"Скопировать ещё раз", Icon::Clipboard,
                                        [this, shared] { copyShot(*shared, {}); }, true});
                card.actions.push_back({L"Сохранить в файл", Icon::Save, [this, shared] { saveShot(*shared, {}); }});
            }
            windows_->showCard(std::move(card));
        });
    });
}

void AppCore::editCopy(const std::string& path) {
    const auto file = pathFromUtf8(path);
    shotWork_->post([this, file] {
        auto image = std::make_shared<Result<Image>>(loadImage(file));
        post([this, image] {
            if (!image->ok()) {
                failFile(image->error());
                return;
            }
            PendingShot shot;
            shot.image = std::move(**image);
            shot.geometry.size = shot.image.size;
            openShotEditor(std::move(shot));
        });
    });
}

}  // namespace sk
