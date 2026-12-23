#include "pch.h"
#include "settings_sections.h"

namespace sk::prefs {

std::shared_ptr<Section> makeShotsSection(const SectionContext& context) {
    auto section = std::make_shared<FormSection>(context.host);
    Form& form = section->form();
    form.combo({.title = L"Кнопка камеры в ожидании", .id = L"SettingsShotAction", .icon = Icon::Screenshot},
               {L"Новая область", L"Текущий кадр", L"Весь экран", L"Окно", L"Последняя область"},
               [] { return static_cast<int>(app().settings().shots.idleAction); },
               [](int index) {
                   app().updateSettings(
                       [index](Settings& s) { s.shots.idleAction = static_cast<CameraAction>(index); });
               });
    form.note(L"Во время записи кнопка снимает текущий кадр.");
    form.heading(L"Сохранение");
    form.note(L"Снимок сохраняется в PNG в исходных пикселях.");
    form.toggle({.title = L"Копировать в буфер обмена", .id = L"SettingsShotCopy",
                 .hint = L"Дополнительно к файлу", .icon = Icon::Clipboard},
                [] { return app().settings().shots.copyToClipboard; },
                [](bool on) { app().updateSettings([on](Settings& s) { s.shots.copyToClipboard = on; }); });
    form.toggle({.title = L"Проверять перед сохранением", .id = L"SettingsShotReview",
                 .hint = L"Сначала открыть редактор, потом записать файл", .icon = Icon::Eye},
                [] { return app().settings().shots.reviewBeforeSave; },
                [](bool on) { app().updateSettings([on](Settings& s) { s.shots.reviewBeforeSave = on; }); });
    form.toggle({.title = L"Включать указатель в PNG", .id = L"SettingsShotPointer",
                 .hint = L"Курсор и включённые эффекты мыши", .icon = Icon::Cursor},
                [] { return app().settings().shots.includePointer; },
                [](bool on) { app().updateSettings([on](Settings& s) { s.shots.includePointer = on; }); });
    auto folders = action(Icon::Folder, L"Куда сохранять", L"SettingsShotFolder",
                          [open = context.open] { open(SettingsSection::Storage); });
    folders.HorizontalAlignment(mux::HorizontalAlignment::Left);
    folders.Margin({0, 12, 0, 0});
    form.add(folders);
    return section;
}

}  // namespace sk::prefs
