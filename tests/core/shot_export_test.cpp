#include "../../src/core/ui/shot_export.h"

#include "../check.h"

using namespace sk;

namespace {
ShotExport::Reply saved(std::uint64_t attempt, std::uint64_t revision, bool ok = true) { return {false, ok, attempt, revision}; }
ShotExport::Reply copied(std::uint64_t attempt, std::uint64_t revision, bool ok = true) { return {true, ok, attempt, revision}; }
}  // namespace

TEST(shot_export_current_revision_is_saved) {
    ShotExport shot;
    CHECK(!shot.unsaved(0));  // ничего не правили
    CHECK(!shot.done());
    CHECK(shot.unsaved(3));
    const auto attempt = shot.begin();
    CHECK(shot.busy());
    CHECK(shot.answer(saved(attempt, 3), 3, false) == ExportNote::Saved);
    CHECK(!shot.busy());
    CHECK(shot.done());
    CHECK(!shot.unsaved(3));
    CHECK(shot.unsaved(4));  // новая правка после сохранения
}

TEST(shot_export_repeat_is_a_new_result) {
    ShotExport shot;
    const auto first = shot.begin();
    CHECK(shot.answer(saved(first, 1), 1, false) == ExportNote::Saved);
    const auto second = shot.begin();
    CHECK(second != first);
    CHECK(shot.answer(saved(second, 1), 1, false) == ExportNote::Saved);
    CHECK(!shot.unsaved(1));
}

TEST(shot_export_unfinished_edit_is_not_saved) {
    ShotExport shot;
    const auto attempt = shot.begin();
    // Ревизия прежняя, но подпись ещё вводится: сказать «сохранено» нельзя.
    CHECK(shot.answer(saved(attempt, 2), 2, true) == ExportNote::SavedOlder);
    CHECK(shot.answer(copied(shot.begin(), 2), 2, true) == ExportNote::CopiedOlder);
}

// Папка была недоступна, снимок правили дальше, а файл записался после ответа на сообщение у панели.
TEST(shot_export_late_answer_does_not_hide_new_edits) {
    ShotExport shot;
    const auto attempt = shot.begin();
    CHECK(shot.answer(saved(attempt, 2, false), 2, false) == ExportNote::SaveFailed);
    CHECK(!shot.busy());
    CHECK(!shot.done());
    CHECK(shot.unsaved(2));
    CHECK(shot.answer(saved(attempt, 2), 5, false) == ExportNote::SavedOlder);
    CHECK(shot.done());
    CHECK(shot.unsaved(5));
}

TEST(shot_export_late_answer_does_not_unlock_or_talk_over_next_export) {
    ShotExport shot;
    const auto first = shot.begin();
    CHECK(shot.answer(saved(first, 1, false), 1, false) == ExportNote::SaveFailed);
    const auto second = shot.begin();
    CHECK(shot.answer(saved(first, 1), 2, false) == ExportNote::None);
    CHECK(shot.busy());
    CHECK(shot.answer(saved(second, 2), 2, false) == ExportNote::Saved);
    CHECK(!shot.busy());
}

TEST(shot_export_older_answer_keeps_newer_result) {
    ShotExport shot;
    const auto first = shot.begin();
    CHECK(shot.answer(saved(first, 1, false), 1, false) == ExportNote::SaveFailed);
    CHECK(shot.answer(saved(shot.begin(), 4), 4, false) == ExportNote::Saved);
    // Первый вариант дописался последним: правки четвёртого уже в файле, предупреждать не о чем.
    CHECK(shot.answer(saved(first, 1), 4, false) == ExportNote::Saved);
    CHECK(!shot.unsaved(4));
    // Отказ старой попытки ничего не говорит о новой.
    CHECK(shot.answer(saved(first, 1, false), 4, false) == ExportNote::None);
    // Буфер, в отличие от файла, хранит то, что пришло последним.
    CHECK(shot.answer(copied(first, 1), 4, false) == ExportNote::CopiedOlder);
}

TEST(shot_export_copy_does_not_make_an_older_file_current) {
    ShotExport shot;
    const auto first = shot.begin();
    CHECK(shot.answer(saved(first, 1, false), 1, false) == ExportNote::SaveFailed);
    CHECK(shot.answer(copied(shot.begin(), 2), 2, false) == ExportNote::Copied);
    // Повтор первой записи: в файле вариант без последней правки, хотя сама она уже в буфере.
    CHECK(shot.answer(saved(first, 1), 2, false) == ExportNote::SavedOlder);
    CHECK(!shot.unsaved(2));
    CHECK(shot.answer(saved(shot.begin(), 2), 2, false) == ExportNote::Saved);
}

TEST(shot_export_failure_and_abort_keep_edits_unsaved) {
    ShotExport shot;
    CHECK(shot.answer(copied(shot.begin(), 3, false), 3, false) == ExportNote::CopyFailed);
    CHECK(shot.unsaved(3));
    shot.begin();
    shot.abort();
    CHECK(!shot.busy());
    CHECK(!shot.done());
    CHECK(shot.answer(copied(shot.begin(), 3), 3, false) == ExportNote::Copied);
    CHECK(!shot.unsaved(3));
}
