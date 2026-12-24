#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "../../engine/shot/image_file.h"
#include "app_core.h"
#include "messages.h"

// Снимки, которых ещё нет на диске: ждут проверки (reviews_) или записи (unsaved_).
namespace sk {
namespace {

constexpr std::size_t kMaxHeld = 8;  // кадр 4K занимает около 33 МБ

}  // namespace

bool AppCore::roomForShot() {
    if (reviews_.size() + unsaved_.size() < kMaxHeld) return true;
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "shot";
    card.title = L"Снимок не сделан";
    card.text = L"Прежние снимки ещё не сохранены и занимают память. Сначала проверьте или удалите их.";
    card.actions.push_back({L"Понятно", Icon::Check, {}, true});
    windows_->showCard(std::move(card));
    return false;
}

void AppCore::showReviews() {
    if (reviews_.empty()) {
        windows_->closeCard("review");
        return;
    }
    const std::size_t count = reviews_.size();
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "review";
    card.holds = true;
    if (count > 1)
        card.title = L"Проверьте " + plural(static_cast<std::int64_t>(count), L"снимок", L"снимка", L"снимков");
    else
        card.title = reviews_.front()->rule == ShotRule::ReviewFromScratch ? L"Маски нужно проверить заново"
                                                                           : L"Проверьте снимок";
    card.text = L"До подтверждения " + std::wstring(count > 1 ? L"снимки хранятся" : L"снимок хранится") +
                L" только в памяти.";
    card.actions.push_back({L"Проверить", Icon::Shield, [this] { openReview(); }, true});
    card.actions.push_back({count > 1 ? L"Удалить все" : L"Удалить снимок", Icon::Trash, [this] {
                                reviews_.clear();
                                showReviews();
                            }});
    windows_->showCard(std::move(card));
}

void AppCore::openReview() {
    if (reviews_.empty()) return;
    const auto shot = reviews_.front();
    reviews_.erase(reviews_.begin());
    openShotEditor(std::move(*shot));
    showReviews();
}

void AppCore::showUnsaved(const Error& error) {
    if (unsaved_.empty()) {
        windows_->closeCard("folder-shot");
        return;
    }
    const auto count = static_cast<std::int64_t>(unsaved_.size());
    FolderAsk ask{MediaKind::Shot, "folder-shot", [this] { saveUnsaved(); },
                  [this] {
                      unsaved_.clear();
                      windows_->closeCard("folder-shot");
                  },
                  count > 1 ? L"Ждут сохранения: " + plural(count, L"снимок", L"снимка", L"снимков") + L"."
                            : L"Снимок пока хранится только в памяти."};
    if (count > 1) ask.discardText = L"Удалить все";
    if (error) folderProblem(ask, error);
    else if (!cloudNotice(ask)) saveUnsaved();  // вопрос успели снять в другом месте
}

void AppCore::saveUnsaved() {
    windows_->closeCard("folder-shot");
    for (auto& shot : std::exchange(unsaved_, {})) storeShot(std::move(shot.image), {}, shot.copies);
}

void AppCore::saveShot(Image image, std::function<void(bool)> done) {
    storeShot(std::make_shared<const Image>(std::move(image)), std::move(done), copies_);
}

// done есть у редактора: кадр остаётся в его окне. Без редактора единственная копия — здесь, поэтому
// до успешной записи или явного удаления она лежит в unsaved_, а не в карточке.
void AppCore::storeShot(std::shared_ptr<const Image> shared, std::function<void(bool)> done, std::uint64_t copies) {
    if (done) {
        const Action again = [this, shared, done, copies] { storeShot(shared, done, copies); };
        if (cloudNotice({MediaKind::Shot, "folder-editor", again, {}, {}})) {
            done(false);  // сохранение продолжится из сообщения и тогда вызовет done(true)
            return;
        }
    } else if (cloudFolder(MediaKind::Shot)) {
        unsaved_.push_back({std::move(shared), copies});
        showUnsaved({});
        return;
    }
    const auto target = folder(MediaKind::Shot);
    const bool copy = settings_.shots.copyToClipboard && copies == copies_;
    const HWND window = owner();
    ++saving_;
    shotWork_->post([this, shared, done, target, copy, copies, window] {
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
        post([this, shared, done, error, clipboard, copy, file, bytes, copies] {
            --saving_;
            if (error) {
                journalError("shot.save", error);
                if (done) {
                    done(false);
                    folderProblem({MediaKind::Shot, "folder-editor",
                                   [this, shared, done, copies] { storeShot(shared, done, copies); }, {}, {}}, error);
                } else {
                    unsaved_.push_back({shared, copies});
                    showUnsaved(error);
                }
                workDone();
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
            if (copy && !clipboard) ++copies_;
            else if (clipboard && copies == copies_) copyShot(*shared, {});  // буфер был занят, новее копии нет
            workDone();
        });
    });
}

}  // namespace sk
