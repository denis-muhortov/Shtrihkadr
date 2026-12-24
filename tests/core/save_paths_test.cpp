#include <vector>

#include "../../src/core/base/text.h"
#include "../../src/core/files/save_paths.h"
#include "../check.h"

using namespace sk;

static KnownFolders known() {
    return {pathFromUtf8("/u/Videos"), pathFromUtf8("/u/Pictures"), pathFromUtf8("/u")};
}

TEST(save_paths_standard_folders) {
    CHECK(standardFolder(MediaKind::Video, known()) == known().videos / pathFromUtf8("Штрихкадр"));
    CHECK(standardFolder(MediaKind::Shot, known()) == known().pictures / pathFromUtf8("Штрихкадр"));
}

TEST(save_paths_resolve_by_mode) {
    FolderSettings f;
    f.shared = "/shared";
    f.videos = "/vid";
    f.shots = "/img";
    CHECK(resolveFolder(MediaKind::Video, f, known()) == standardFolder(MediaKind::Video, known()));
    f.mode = FolderMode::Shared;
    CHECK(resolveFolder(MediaKind::Video, f, known()) == pathFromUtf8("/shared"));
    CHECK(resolveFolder(MediaKind::Shot, f, known()) == pathFromUtf8("/shared"));
    f.shared.clear();
    CHECK(resolveFolder(MediaKind::Shot, f, known()) == standardFolder(MediaKind::Shot, known()));
    f.mode = FolderMode::Separate;
    CHECK(resolveFolder(MediaKind::Video, f, known()) == pathFromUtf8("/vid"));
    CHECK(resolveFolder(MediaKind::Shot, f, known()) == pathFromUtf8("/img"));
    f.videos.clear();
    CHECK(resolveFolder(MediaKind::Video, f, known()) == standardFolder(MediaKind::Video, known()));
    CHECK(resolveFolder(MediaKind::Shot, f, known()) == pathFromUtf8("/img"));
}

// Папки сеансов удаляются после сборки: ни ролик, ни снимок внутрь них не попадают.
TEST(save_paths_stay_outside_of_session_folders) {
    const auto out = [](const char* path) { return outsideRecovery(pathFromUtf8(path)); };
    CHECK(out("/v/Незавершённые записи/20261224-1") == pathFromUtf8("/v"));
    CHECK(out("/v/Незавершённые записи/20261224-1/глубже") == pathFromUtf8("/v"));
    CHECK(out("/v/Незавершённые записи") == pathFromUtf8("/v"));
    CHECK(out("/v/Незавершённые записи 2/x") == pathFromUtf8("/v/Незавершённые записи 2/x"));
    CHECK(out("/v/Штрихкадр") == pathFromUtf8("/v/Штрихкадр"));
    CHECK(out("/v/a/") == pathFromUtf8("/v/a/"));
    CHECK(out("").empty());
    FolderSettings f;
    f.mode = FolderMode::Separate;
    f.videos = "/v/Незавершённые записи/20261224-1";
    f.shots = f.videos;
    CHECK(resolveFolder(MediaKind::Video, f, known()) == pathFromUtf8("/v"));
    CHECK(resolveFolder(MediaKind::Shot, f, known()) == pathFromUtf8("/v"));
    f.mode = FolderMode::Shared;
    f.shared = f.videos;
    CHECK(resolveFolder(MediaKind::Shot, f, known()) == pathFromUtf8("/v"));
}

static FolderPlace place(const char* path, const std::vector<const char*>& roots = {}) {
    std::vector<std::filesystem::path> sync;
    for (const char* r : roots) sync.push_back(pathFromUtf8(r));
    return classifyFolder(pathFromUtf8(path), sync);
}

TEST(save_paths_classify_network) {
    CHECK(place("\\\\server\\share\\v") == FolderPlace::Network);
    CHECK(place("//server/share") == FolderPlace::Network);
    CHECK(place("\\\\?\\UNC\\server\\share") == FolderPlace::Network);
    CHECK(place("\\\\?\\C:\\Videos") == FolderPlace::Local);
    CHECK(place("C:\\Users\\a\\Videos") == FolderPlace::Local);
}

TEST(save_paths_classify_known_sync_names) {
    for (const char* p : {"C:\\Users\\a\\OneDrive\\Видео", "C:/Users/a/OneDrive - Контора/v", "D:\\Dropbox",
                          "C:\\Users\\a\\YandexDisk\\x", "C:\\Users\\a\\Яндекс.Диск", "C:\\Users\\a\\Google Drive\\x",
                          "G:\\Мой диск\\x", "C:\\Users\\a\\iCloudDrive", "c:\\users\\a\\ONEDRIVE"}) {
        CHECK(place(p) == FolderPlace::Synced);
    }
    CHECK(place("C:\\Users\\a\\OneDriveBackup\\x") == FolderPlace::Local);
    CHECK(place("C:\\Users\\a\\OneDrive\\..\\Videos") == FolderPlace::Local);
}

TEST(save_paths_classify_sync_roots) {
    CHECK(place("D:\\Обмен\\Ролики", {"d:\\обмен"}) == FolderPlace::Synced);
    CHECK(place("D:/Обмен", {"D:\\Обмен\\"}) == FolderPlace::Synced);
    CHECK(place("D:\\Обмен2", {"D:\\Обмен"}) == FolderPlace::Local);
    CHECK(place("D:\\Обмен", {"D:\\Обмен\\внутри"}) == FolderPlace::Local);
    CHECK(place("D:\\Обмен", {""}) == FolderPlace::Local);
}

TEST(save_paths_choose_moves_only_asked_kind) {
    FolderSettings f;
    f.shots = "/old";  // остался от раздельного режима
    chooseFolder(f, MediaKind::Video, pathFromUtf8("/local"));
    CHECK(resolveFolder(MediaKind::Video, f, known()) == pathFromUtf8("/local"));
    CHECK(resolveFolder(MediaKind::Shot, f, known()) == standardFolder(MediaKind::Shot, known()));
    CHECK(folderConfirmed(f, MediaKind::Video));
    CHECK(!folderConfirmed(f, MediaKind::Shot));  // о папке снимков ещё не спрашивали
    chooseFolder(f, MediaKind::Shot, pathFromUtf8("/img"));
    CHECK(resolveFolder(MediaKind::Video, f, known()) == pathFromUtf8("/local"));
    resetFolder(f, MediaKind::Video);
    CHECK(resolveFolder(MediaKind::Video, f, known()) == standardFolder(MediaKind::Video, known()));
    CHECK(!folderConfirmed(f, MediaKind::Video));
    CHECK(folderConfirmed(f, MediaKind::Shot));
}

TEST(save_paths_mode_change_asks_about_standard_folder_again) {
    FolderSettings f;
    chooseFolder(f, MediaKind::Video, pathFromUtf8("/local"));  // «Хранить на этом компьютере»
    confirmFolder(f, MediaKind::Shot);                          // «Оставить» для стандартной папки снимков
    setFolderMode(f, FolderMode::Standard);
    CHECK(!folderConfirmed(f, MediaKind::Video));
    CHECK(folderConfirmed(f, MediaKind::Shot));  // она не изменилась: лишнего вопроса нет

    FolderSettings g;
    setFolderMode(g, FolderMode::Shared);
    chooseFolder(g, MediaKind::Video, pathFromUtf8("/all"));
    setFolderMode(g, FolderMode::Separate);  // свои пути пусты: обе папки снова стандартные
    CHECK(!folderConfirmed(g, MediaKind::Video) && !folderConfirmed(g, MediaKind::Shot));
}

TEST(save_paths_shared_folder_is_one_for_both) {
    FolderSettings f;
    f.mode = FolderMode::Shared;
    chooseFolder(f, MediaKind::Shot, pathFromUtf8("/all"));
    CHECK(resolveFolder(MediaKind::Video, f, known()) == pathFromUtf8("/all"));
    CHECK(folderConfirmed(f, MediaKind::Video) && folderConfirmed(f, MediaKind::Shot));
    resetFolder(f, MediaKind::Shot);
    CHECK(f.mode == FolderMode::Standard);
    CHECK(!folderConfirmed(f, MediaKind::Video) && !folderConfirmed(f, MediaKind::Shot));
}
