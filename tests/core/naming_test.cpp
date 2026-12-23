#include <set>
#include <string>

#include "../../src/core/base/text.h"
#include "../../src/core/files/naming.h"
#include "../check.h"

using namespace sk;

TEST(naming_default_file_names) {
    const LocalDateTime when{2026, 12, 23, 14, 8, 7};
    CHECK(defaultFileName(MediaKind::Video, when) == L"Запись_2026-12-23_14-08-07.mp4");
    CHECK(defaultFileName(MediaKind::Shot, {2027, 1, 2, 0, 0, 0}) == L"Снимок_2027-01-02_00-00-00.png");
}

TEST(naming_unique_path_adds_number_before_extension) {
    const std::filesystem::path folder = pathFromUtf8("видео");
    std::set<std::filesystem::path> taken;
    const ExistsFn exists = [&](const std::filesystem::path& p) { return taken.count(p) != 0; };
    CHECK(uniquePath(folder, L"Ролик.mp4", exists) == folder / pathFromUtf8("Ролик.mp4"));
    taken.insert(folder / pathFromUtf8("Ролик.mp4"));
    CHECK(uniquePath(folder, L"Ролик.mp4", exists) == folder / pathFromUtf8("Ролик (2).mp4"));
    taken.insert(folder / pathFromUtf8("Ролик (2).mp4"));
    CHECK(uniquePath(folder, L"Ролик.mp4", exists) == folder / pathFromUtf8("Ролик (3).mp4"));
    taken.insert(folder / pathFromUtf8("a.b"));
    taken.insert(folder / pathFromUtf8("noext"));
    CHECK(uniquePath(folder, L"a.b", exists) == folder / pathFromUtf8("a (2).b"));
    CHECK(uniquePath(folder, L"noext", exists) == folder / pathFromUtf8("noext (2)"));
}

TEST(naming_unique_path_gives_up_instead_of_hanging) {
    const ExistsFn always = [](const std::filesystem::path&) { return true; };
    CHECK(uniquePath(std::filesystem::path{}, L"x.png", always).empty());
}

TEST(naming_accepts_ordinary_stems) {
    for (const wchar_t* stem : {L"Мой ролик", L"demo.v2", L"a", L"CONSOLE", L"COM10", L"Запись (2)", L"a..b"}) {
        CHECK(validateFileStem(stem).empty());
    }
}

TEST(naming_rejects_forbidden_characters) {
    for (const wchar_t c : std::wstring(L"<>:\"/\\|?*\x01\x1f\t")) {
        CHECK(!validateFileStem(std::wstring(L"a") + c + L"b").empty());
    }
    CHECK(!validateFileStem(std::wstring(L"a\0b", 3)).empty());
}

TEST(naming_rejects_reserved_device_names) {
    for (const wchar_t* stem : {L"CON", L"con", L"Nul", L"PRN", L"AUX", L"COM1", L"com9", L"LPT1", L"LPT0",
                                L"COM\u00B9", L"CONIN$", L"CONOUT$", L"CON.txt", L"nul .x"}) {
        CHECK(!validateFileStem(stem).empty());
    }
}

TEST(naming_rejects_empty_dot_space_and_length) {
    for (const wchar_t* stem : {L"", L"   ", L"имя.", L"имя ", L".", L".."}) {
        CHECK(!validateFileStem(stem).empty());
    }
    CHECK(validateFileStem(std::wstring(200, L'я')).empty());
    CHECK(!validateFileStem(std::wstring(201, L'я')).empty());
    // Длина считается в единицах UTF-16: символ вне BMP занимает две.
    std::wstring astral;
    for (int i = 0; i < 101; ++i) astral += L"😀";
    CHECK(!validateFileStem(astral).empty());
}
