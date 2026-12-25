#include "pch.h"
#include "settings_recovery.h"

#include "../../core/base/text.h"
#include "../model/messages.h"
#include "../shell/dialogs.h"
#include "help_common.h"

namespace sk::prefs {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

void RecoveryList::build(Form& form, HWND window, const FrameworkElement& root) {
    window_ = window;
    root_ = root;
    form.heading(L"Незавершённые записи");
    empty_ = form.note(L"Проверяем…");
    list_ = column(0);
    setVisible(list_, false);  // пустой список не должен оставлять черту
    form.join(list_);
    auto refresh = action(Icon::Refresh, L"Обновить", L"SettingsRecoveryRefresh", [weak = weak_from_this()] {
        if (const auto self = weak.lock()) self->reload();
    });
    ui::describeElement(refresh, L"Обновить список незавершённых записей");
    refresh.HorizontalAlignment(HorizontalAlignment::Left);
    form.join(refresh);
    refresh_ = refresh;
}

// Пока контроллер собирает ролик, повторное нажатие дало бы второй файл.
void RecoveryList::lock(StackPanel const& buttons) {
    if (ui::holdsFocus(buttons)) refresh_.Focus(FocusState::Programmatic);
    for (const auto& child : buttons.Children()) child.as<Button>().IsEnabled(false);
}

void RecoveryList::reload() {
    const int generation = ++generation_;
    app().unfinished([weak = weak_from_this(), generation](std::vector<UnfinishedSession> found) {
        const auto self = weak.lock();
        if (self && generation == self->generation_) self->show(std::move(found));
    });
}

void RecoveryList::show(std::vector<UnfinishedSession> sessions) {
    std::erase_if(sessions, [](const UnfinishedSession& s) { return s.manifest.segments.empty(); });
    if (ui::holdsFocus(list_)) refresh_.Focus(FocusState::Programmatic);  // строки заменяются вместе с кнопками
    list_.Children().Clear();
    empty_.Text(sessions.empty() ? L"Незавершённых записей нет." : L"Готовые фрагменты сохранились.");
    int number = 0;
    for (const auto& session : sessions) append(session, number++);
    setVisible(list_, !sessions.empty());
}

void RecoveryList::append(const UnfinishedSession& session, int number) {
    auto block = column(6);
    const std::wstring name = toWide(session.manifest.outputName);
    block.Children().Append(ui::text(name));
    block.Children().Append(ui::text(
        durationText(session.manifest.duration()) + L" · " + bytesText(session.bytes), L"SkCaption"));

    auto buttons = line(8);
    const std::wstring suffix = std::to_wstring(number);
    const auto weak = weak_from_this();
    // Слабая ссылка: кнопки лежат в этой же строке, и захват самой строки не дал бы её освободить.
    const auto lockRow = [weak, panel = winrt::make_weak(buttons)] {
        const auto self = weak.lock();
        if (const auto row = panel.get(); self && row) self->lock(row);
    };
    auto restore = action(Icon::Restore, L"Восстановить", L"SettingsRecoveryRestore" + suffix, [lockRow, session] {
        lockRow();
        app().retryRecovery(session, {});  // пустой путь — папка, где лежат фрагменты
    });
    auto elsewhere = action(Icon::Folder, L"Выбрать папку", L"SettingsRecoveryFolder" + suffix,
                            [weak, session, lockRow] {
                                const auto self = weak.lock();
                                if (!self) return;
                                const auto chosen = pickFolder(self->window_, app().folder(MediaKind::Video));
                                if (!chosen) return;
                                lockRow();
                                app().retryRecovery(session, *chosen);
                            });
    auto remove = action(Icon::Trash, L"Удалить", L"SettingsRecoveryDelete" + suffix,
                         [weak, session, lockRow, name] {
                             const auto self = weak.lock();
                             if (!self) return;
                             help::confirm(self->root_, L"Удалить незавершённую запись?",
                                           name + L"\nФрагменты попадут в корзину.", L"Удалить", [session, lockRow] {
                                               lockRow();
                                               app().discardRecovery(session);
                                           });
                         });
    ui::describeElement(restore, L"Восстановить " + name);
    ui::describeElement(elsewhere, L"Выбрать папку и восстановить " + name);
    ui::describeElement(remove, L"Удалить " + name);
    buttons.Children().Append(restore);
    buttons.Children().Append(elsewhere);
    buttons.Children().Append(remove);
    block.Children().Append(wrapping(buttons));
    Border item;  // та же черта, что между строками карточки
    item.Style(ui::style(L"SkSettingsSlot"));
    item.BorderThickness({0, number == 0 ? 0.0 : 1.0, 0, 0});
    item.Padding({0, 8, 0, 8});
    item.Child(block);
    list_.Children().Append(item);
}

}  // namespace sk::prefs
