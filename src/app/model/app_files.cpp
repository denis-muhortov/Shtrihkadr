#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "../shell/dialogs.h"
#include "app_core.h"
#include "messages.h"

namespace sk {
namespace {

std::filesystem::path sessionsFolder() { return appDataFolder() / L"sessions"; }

bool onNetworkDrive(const std::filesystem::path& path) {
    const auto root = path.root_path();
    return !root.empty() && GetDriveTypeW(root.c_str()) == DRIVE_REMOTE;
}

bool hasMaterial(const UnfinishedSession& session) { return !session.manifest.segments.empty(); }

}  // namespace

std::filesystem::path AppCore::folder(MediaKind kind) const {
    return resolveFolder(kind, settings_.folders, knownFolders());
}

void AppCore::setFolder(MediaKind kind, const std::filesystem::path& path) {
    const std::string text = pathToUtf8(path);
    updateSettings([&](Settings& s) {
        s.folders.cloudNoticeShown = true;  // адрес выбран явно
        if (s.folders.mode == FolderMode::Shared) {
            s.folders.shared = text;
            return;
        }
        s.folders.mode = FolderMode::Separate;
        (kind == MediaKind::Video ? s.folders.videos : s.folders.shots) = text;
    });
}

void AppCore::useStandardFolder(MediaKind kind) {
    updateSettings([kind](Settings& s) {
        if (s.folders.mode == FolderMode::Shared) s.folders.mode = FolderMode::Standard;
        else (kind == MediaKind::Video ? s.folders.videos : s.folders.shots).clear();
    });
}

void AppCore::chooseFolder(MediaKind kind, const Action& then) {
    const auto chosen = pickFolder(owner(), folder(kind));
    if (!chosen) return;  // отмена диалога сохраняет прежний путь
    setFolder(kind, *chosen);
    if (then) then();
}

// Отмена диалога ничего не меняет, поэтому карточка остаётся на экране до выбора папки.
CardAction AppCore::folderAction(const wchar_t* title, MediaKind kind, std::string tag, Action then) {
    return {title, Icon::Folder, [this, kind, tag = std::move(tag), then = std::move(then)] {
                chooseFolder(kind, [this, tag, then] {
                    windows_->closeCard(tag);
                    then();
                });
            }, false, true};
}

std::optional<bool> AppCore::cloudFolder(MediaKind kind) const {
    if (settings_.folders.cloudNoticeShown) return std::nullopt;
    const auto path = folder(kind);
    const FolderPlace place = classifyFolder(path, syncRoots());
    const bool network = place == FolderPlace::Network || onNetworkDrive(path);
    if (place == FolderPlace::Local && !network) return std::nullopt;
    return network;
}

bool AppCore::cloudNotice(const FolderAsk& ask) {
    const auto network = cloudFolder(ask.kind);
    if (!network) return false;
    CardContent card;
    card.kind = CardKind::Attention;
    card.title = *network ? L"Папка находится в сети" : L"Папку синхронизирует другая программа";
    card.text = folder(ask.kind).wstring() + L"\n\nШтрихкадр ничего не отправляет, но файлы может загрузить " +
                (*network ? L"сетевое хранилище." : L"программа синхронизации.");
    card.actions.push_back({L"Оставить", Icon::Check, [this, proceed = ask.proceed] {
                                updateSettings([](Settings& s) { s.folders.cloudNoticeShown = true; });
                                proceed();
                            }, true});
    card.actions.push_back({L"Хранить на этом компьютере", Icon::Folder, [this, proceed = ask.proceed] {
                                const auto local = knownFolders().profile / kAppFolder;
                                updateSettings([&local](Settings& s) {
                                    s.folders.mode = FolderMode::Shared;
                                    s.folders.shared = pathToUtf8(local);
                                    s.folders.cloudNoticeShown = true;
                                });
                                proceed();
                            }});
    showFolderCard(std::move(card), ask);
    return true;
}

void AppCore::folderProblem(const FolderAsk& ask, const Error& error) {
    CardContent card;
    card.kind = CardKind::Error;
    card.title = ask.kind == MediaKind::Video ? L"Папка для видео недоступна" : L"Снимок не сохранён";
    card.text = folder(ask.kind).wstring() + L"\n" + errorText(error) + L".";
    card.actions.push_back({L"Повторить", Icon::Refresh, ask.proceed, true});
    card.actions.push_back({L"Вернуть стандартную", Icon::Restore, [this, kind = ask.kind, proceed = ask.proceed] {
                                useStandardFolder(kind);
                                proceed();
                            }});
    showFolderCard(std::move(card), ask);
}

void AppCore::showFolderCard(CardContent card, const FolderAsk& ask) {
    card.tag = ask.tag;
    if (!ask.note.empty()) card.text += L"\n\n" + ask.note;
    card.actions.push_back(folderAction(L"Выбрать папку", ask.kind, ask.tag, ask.proceed));
    if (ask.discard) {
        card.holds = true;
        card.actions.push_back({ask.discardText, Icon::Trash, ask.discard});
    }
    windows_->showCard(std::move(card));
}

void AppCore::failFile(const Error& error) {
    CardContent card;
    card.kind = CardKind::Error;
    card.tag = "file";
    card.title = L"Файл недоступен";
    card.text = errorText(error) + L".";
    card.actions.push_back({L"Последние файлы", Icon::History, [this] { execute(Command::OpenHistory); }, true});
    card.actions.push_back({L"Закрыть", Icon::Close, {}});
    windows_->showCard(std::move(card));
}

void AppCore::remember(HistoryItem item) {
    if (!settings_.historyEnabled) return;
    history_.add(std::move(item));
    scheduleSave();
    notify(AppChange::History);
}

void AppCore::openFile(const std::string& path) {
    const auto file = pathFromUtf8(path);
    fileWork_->post([this, file] {
        if (const Error error = openWithDefaultApp(file)) post([this, error] { failFile(error); });
    });
}

void AppCore::revealFile(const std::string& path) {
    const auto file = pathFromUtf8(path);
    fileWork_->post([this, file] {
        if (const Error error = revealInExplorer(file)) post([this, error] { failFile(error); });
    });
}

void AppCore::copyFile(const std::string& path) {
    if (const Error error = copyFileToClipboard(owner(), pathFromUtf8(path))) {
        failFile(error);
        return;
    }
    CardContent card;
    card.kind = CardKind::Success;
    card.tag = "clipboard";
    card.title = L"Файл скопирован";
    card.text = L"Вставьте его в письмо, чат или папку.";
    card.autoHideMs = 2500;
    windows_->showCard(std::move(card));
}

std::wstring AppCore::renameFile(const std::string& path, const std::wstring& stem) {
    if (std::wstring problem = validateFileStem(stem); !problem.empty()) return problem;
    const auto from = pathFromUtf8(path);
    const auto to = from.parent_path() / (stem + from.extension().wstring());
    if (to == from) return {};
    if (const Error error = moveFileNoReplace(from, to)) return errorText(error);
    history_.relocate(path, pathToUtf8(to));
    scheduleSave();
    notify(AppChange::History);
    return {};
}

void AppCore::recycleFile(const std::string& path) {
    const auto file = pathFromUtf8(path);
    fileWork_->post([this, file, path] {
        const Error error = moveToRecycleBin(file);
        post([this, error, path] {
            if (!error) {
                forgetFile(path);
            } else if (error.code == ErrorCode::NotSupported) {
                // Флешки и сетевые папки корзины не имеют, а удалять безвозвратно программа не станет.
                CardContent card;
                card.kind = CardKind::Attention;
                card.tag = "file";
                card.title = L"На этом диске нет корзины";
                card.text = L"Файл остался на месте. Удалить его можно в Проводнике.";
                card.actions.push_back({L"Показать в папке", Icon::FolderOpen, [this, path] { revealFile(path); }, true});
                card.actions.push_back({L"Закрыть", Icon::Close, {}});
                windows_->showCard(std::move(card));
            } else {
                failFile(error);
            }
        });
    });
}

void AppCore::forgetFile(const std::string& path) {
    if (!history_.remove(path)) return;
    scheduleSave();
    notify(AppChange::History);
}

void AppCore::locateFile(const std::string& path, const std::filesystem::path& found) {
    if (!history_.relocate(path, pathToUtf8(found))) return;
    scheduleSave();
    notify(AppChange::History);
}

void AppCore::clearHistory() {
    history_.clear();
    scheduleSave();
    notify(AppChange::History);
}

void AppCore::unfinished(std::function<void(std::vector<UnfinishedSession>)> done) {
    longWork_->post([this, done = std::move(done)] {
        auto found = std::make_shared<std::vector<UnfinishedSession>>(findUnfinished(sessionsFolder()));
        post([done, found] { done(std::move(*found)); });
    });
}

void AppCore::discardRecovery(const UnfinishedSession& session) {
    fileWork_->post([this, session] {
        const Error error = discardSession(session, sessionsFolder());
        post([this, error] {
            if (error) failFile(error);
            notify(AppChange::History);
        });
    });
}

void AppCore::offerRecovery() {
    unfinished([this](std::vector<UnfinishedSession> found) {
        std::erase_if(found, [](const auto& s) { return !hasMaterial(s); });
        if (found.empty() || active()) return;
        const auto sessions = std::make_shared<std::vector<UnfinishedSession>>(std::move(found));
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "recovery";
        card.title = L"Найдена незавершённая запись";
        card.text = sessions->size() == 1
                        ? std::wstring(L"Программа закрылась, не собрав ролик. Готовые фрагменты сохранились.")
                        : L"Сохранились фрагменты: " +
                              plural(static_cast<std::int64_t>(sessions->size()), L"запись", L"записи", L"записей") + L".";
        card.actions.push_back({L"Восстановить", Icon::Restore, [this, sessions] { recover(*sessions, {}); }, true});
        card.actions.push_back({L"Открыть папку", Icon::FolderOpen, [this, sessions] {
                                    const auto path = sessions->front().folder;
                                    fileWork_->post([this, path] {
                                        if (const Error e = openFolder(path)) post([this, e] { failFile(e); });
                                    });
                                }, false, true});
        card.actions.push_back({L"Позже", Icon::Close, {}});
        windows_->showCard(std::move(card));
    });
}

void AppCore::retryRecovery(const UnfinishedSession& session, const std::filesystem::path& target) {
    recover({session}, target);
}

void AppCore::recover(std::vector<UnfinishedSession> sessions, std::filesystem::path target) {
    CardContent progress;
    progress.tag = "recovery";
    progress.title = L"Собираем ролик…";
    progress.text = L"Исходные фрагменты останутся на месте, пока файл не проверен.";
    windows_->showCard(std::move(progress));
    ++recovering_;
    // Сборка идёт минутами. Своя очередь: проверка перед стартом и кадр для масок ждать её не должны.
    recoverWork_->post([this, sessions = std::move(sessions), target = std::move(target)] {
        for (const auto& session : sessions) {
            // Фрагменты лежат в «<папка видео>\Незавершённые записи\<сеанс>».
            const auto home = session.folder.parent_path().parent_path();
            auto result = std::make_shared<RecordResult>(recoverSession(session, target.empty() ? home : target));
            post([this, result] {
                // Восстановление могло закончиться уже во время новой записи: её состояние не трогаем.
                notify(AppChange::History);  // перечень незавершённых изменился, даже если история выключена
                if (result->error) {
                    showUnassembled(*result);
                    return;
                }
                rememberVideo(*result);
                showSaved(*result);
            });
        }
        post([this] {
            if (--recovering_ == 0) windows_->closeCard("recovery");
            workDone();
        });
    });
}

void AppCore::retryFragments(const std::filesystem::path& fragments, const std::filesystem::path& target) {
    unfinished([this, fragments, target](std::vector<UnfinishedSession> found) {
        std::erase_if(found, [&](const auto& s) { return s.folder != fragments; });
        if (found.empty()) failFile(Error{ErrorCode::FolderUnavailable});
        else recover(std::move(found), target);
    });
}

}  // namespace sk
