#include "pch.h"
#include "settings_sections.h"

#include <array>
#include <filesystem>

#include "../../core/base/text.h"
#include "../../engine/platform/shell.h"
#include "../model/messages.h"
#include "../shell/dialogs.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

struct Check {
    std::wstring text;
    bool warning = false;
};

// Фоновый поток. Отсутствующую папку не создаёт: это сделает первое сохранение.
Check checkFolder(const std::filesystem::path& folder) {
    std::error_code ignored;
    if (std::filesystem::is_directory(folder, ignored)) {
        if (const Error error = probeFolder(folder)) return {L"Папка недоступна: " + errorText(error) + L".", true};
        return {};
    }
    if (!folder.has_root_path() || !std::filesystem::exists(folder.root_path(), ignored))
        return {L"Папка недоступна: диск или сетевая папка не отвечает.", true};
    return {L"Папки пока нет: она появится при первом сохранении.", false};
}

// «Выбрать» в общем режиме меняет общую папку, в остальных переводит в раздельный — как контроллер.
void store(MediaKind kind, const std::filesystem::path& path) {
    const std::string value = pathToUtf8(path);
    app().updateSettings([kind, &value](Settings& s) {
        s.folders.cloudNoticeShown = true;  // адрес выбран явно
        if (s.folders.mode == FolderMode::Shared) {
            s.folders.shared = value;
            return;
        }
        s.folders.mode = FolderMode::Separate;
        (kind == MediaKind::Video ? s.folders.videos : s.folders.shots) = value;
    });
}

void restore(MediaKind kind) {
    app().updateSettings([kind](Settings& s) {
        if (s.folders.mode == FolderMode::Shared) s.folders.mode = FolderMode::Standard;
        else (kind == MediaKind::Video ? s.folders.videos : s.folders.shots).clear();
    });
}

bool isStandard(MediaKind kind) {
    const FolderSettings& folders = app().settings().folders;
    switch (folders.mode) {
    case FolderMode::Standard: return true;
    case FolderMode::Shared: return false;
    case FolderMode::Separate: return (kind == MediaKind::Video ? folders.videos : folders.shots).empty();
    }
    return true;
}

class StorageSection final : public Section, public std::enable_shared_from_this<StorageSection> {
public:
    StorageSection(StackPanel host, HWND window) : form_(std::move(host)), window_(window) {}

    void build() {
        form_.combo({.title = L"Куда сохранять", .id = L"SettingsFolderMode", .icon = Icon::Folder},
                    {L"Стандартные папки", L"Одна папка для всего", L"Отдельные папки"},
                    [] { return static_cast<int>(app().settings().folders.mode); },
                    [](int index) {
                        app().updateSettings(
                            [index](Settings& s) { s.folders.mode = static_cast<FolderMode>(index); });
                    });
        sharedHint_ = form_.note(L"Общая папка пока не выбрана: используются стандартные.");
        buildBlock(MediaKind::Video, L"Видео", L"Video");
        form_.note(L"Со следующей записи");
        buildBlock(MediaKind::Shot, L"Снимки", L"Shot");
        form_.note(L"Смена папки не переносит прежние файлы.");
        form_.watch([this] {
            const FolderSettings& folders = app().settings().folders;
            setVisible(sharedHint_, folders.mode == FolderMode::Shared && folders.shared.empty());
            update(false);
        });
    }

    void changed(AppChange) override { form_.refresh(); }
    void shown() override { update(true); }
    void activated() override { update(true); }  // диск могли вернуть или отключить

private:
    struct Block {
        TextBlock path{nullptr};
        Warning warning;
        TextBlock info{nullptr};
        Button restore{nullptr};
        std::filesystem::path checked;
        int generation = 0;
    };

    void buildBlock(MediaKind kind, std::wstring_view title, std::wstring_view id) {
        Block& block = blocks_[static_cast<std::size_t>(kind)];
        const std::wstring prefix = L"SettingsFolder" + std::wstring(id);
        const std::wstring lower = kind == MediaKind::Video ? L"видео" : L"снимков";
        auto head = line(10);
        head.Margin({0, 16, 0, 4});
        head.Children().Append(makeIcon(kind == MediaKind::Video ? Icon::FileVideo : Icon::FileImage, 20));
        auto caption = ui::text(title, L"SkTextStrong");
        Automation::AutomationProperties::SetHeadingLevel(caption, Automation::Peers::AutomationHeadingLevel::Level2);
        head.Children().Append(caption);
        form_.add(head);

        block.path = ui::text(L"");
        block.path.IsTextSelectionEnabled(true);
        setId(block.path, prefix + L"Path");
        form_.add(block.path);
        block.warning = form_.warning();
        block.info = form_.note(L"");
        setVisible(block.info, false);

        auto buttons = line(8);
        auto choose = action(Icon::Folder, L"Выбрать", prefix + L"Choose",
                             [weak = weak_from_this(), kind] {
                                 if (const auto self = weak.lock()) self->pick(kind);
                             });
        auto open = action(Icon::FolderOpen, L"Открыть", prefix + L"Open", [kind] {
            app().execute(kind == MediaKind::Video ? Command::OpenVideoFolder : Command::OpenShotFolder);
        });
        block.restore = action(Icon::Restore, L"Вернуть стандартную", prefix + L"Restore", [kind] { restore(kind); });
        ui::describeElement(choose, L"Выбрать папку " + lower);
        ui::describeElement(open, L"Открыть папку " + lower);
        ui::describeElement(block.restore, L"Вернуть стандартную папку " + lower);
        buttons.Children().Append(choose);
        buttons.Children().Append(open);
        buttons.Children().Append(block.restore);
        form_.add(buttons);
    }

    void pick(MediaKind kind) {
        // Диалог модальный и держит поток интерфейса, это допустимо.
        if (const auto chosen = pickFolder(window_, app().folder(kind))) store(kind, *chosen);
    }

    void update(bool force) {
        for (const MediaKind kind : {MediaKind::Video, MediaKind::Shot}) {
            Block& block = blocks_[static_cast<std::size_t>(kind)];
            const auto path = app().folder(kind);
            block.path.Text(winrt::hstring{path.wstring()});
            block.restore.IsEnabled(!isStandard(kind));
            if (!force && path == block.checked) continue;
            block.checked = path;
            const int generation = ++block.generation;
            const auto result = std::make_shared<Check>();
            app().backgroundFiles([path, result] { *result = checkFolder(path); },
                                  [weak = weak_from_this(), result, kind, generation] {
                                      if (const auto self = weak.lock()) self->show(kind, generation, *result);
                                  });
        }
    }

    void show(MediaKind kind, int generation, const Check& result) {
        Block& block = blocks_[static_cast<std::size_t>(kind)];
        if (generation != block.generation) return;  // путь уже сменили
        block.warning.show(result.warning ? std::wstring_view(result.text) : std::wstring_view{});
        block.info.Text(winrt::hstring{result.warning ? std::wstring{} : result.text});
        setVisible(block.info, !result.warning && !result.text.empty());
    }

    Form form_;
    HWND window_;
    TextBlock sharedHint_{nullptr};
    std::array<Block, 2> blocks_;  // индекс — MediaKind
};

}  // namespace

std::shared_ptr<Section> makeStorageSection(const SectionContext& context) {
    auto section = std::make_shared<StorageSection>(context.host, context.window);
    section->build();
    return section;
}

}  // namespace sk::prefs
