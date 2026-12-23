# Карта использования графики

Файл создаёт `python tools/check-assets.py --write`, та же программа проверяет полноту в CI.

## Пиктограммы

| Команда | SVG | Где используется |
| --- | --- | --- |
| Выбрать экран | [monitor](../assets/ui/monitor.svg) | `model/app_commands.cpp`, `model/app_recording.cpp`, `model/app_start.cpp`, `model/app_types.h`, `windows/PanelWindow.xaml`, `windows/PanelWindow.xaml.cpp`, `windows/SourcePickerWindow.xaml`, `windows/source_list.cpp` |
| Выбрать окно | [window](../assets/ui/window.svg) | `model/app_commands.cpp`, `model/app_recording.cpp`, `windows/SourcePickerWindow.xaml`, `windows/source_rows.h` |
| Выделить область | [region](../assets/ui/region.svg) | `model/app_commands.cpp`, `model/app_recording.cpp`, `windows/SourcePickerWindow.xaml` |
| Показать номера экранов | [identify](../assets/ui/identify.svg) | `windows/SourcePickerWindow.xaml` |
| Повторить область | [last-region](../assets/ui/last-region.svg) | `model/app_commands.cpp`, `overlay/region_bar.cpp`, `windows/SourcePickerWindow.xaml` |
| Сделать снимок | [screenshot](../assets/ui/screenshot.svg) | `model/app_commands.cpp`, `model/app_core.cpp`, `windows/HelpWindow.xaml`, `windows/PanelWindow.xaml`, `windows/SettingsWindow.xaml.cpp`, `windows/panel_menus.cpp`, `windows/settings_shots.cpp` |
| Снять текущий кадр | [snapshot](../assets/ui/snapshot.svg) | `model/app_commands.cpp` |
| Режим видеозаписи | [video](../assets/ui/video.svg) | `windows/SettingsWindow.xaml.cpp`, `windows/settings_recording.cpp` |
| Отсчёт | [countdown](../assets/ui/countdown.svg) | `windows/PanelWindow.xaml`, `windows/settings_recording.cpp` |
| Начать запись | [record](../assets/ui/record.svg) | `model/app_commands.cpp`, `model/app_start.cpp`, `windows/HelpWindow.xaml`, `windows/PanelWindow.xaml` |
| Пауза | [pause](../assets/ui/pause.svg) | `model/app_commands.cpp`, `windows/PanelWindow.xaml` |
| Продолжить запись | [resume](../assets/ui/resume.svg) | `model/app_commands.cpp`, `windows/FrameCheckWindow.xaml.cpp`, `windows/PanelWindow.xaml`, `windows/PanelWindow.xaml.cpp` |
| Остановить и сохранить | [stop](../assets/ui/stop.svg) | `model/app_commands.cpp`, `model/app_exit.cpp`, `model/app_masks.cpp`, `model/app_recording.cpp`, `windows/FrameCheckWindow.xaml.cpp`, `windows/PanelWindow.xaml`, `windows/settings_audio_channel.cpp` |
| Начать заново | [restart](../assets/ui/restart.svg) | `model/app_commands.cpp`, `windows/PanelWindow.xaml` |
| Микрофон включён | [microphone](../assets/ui/microphone.svg) | `model/app_commands.cpp`, `model/app_recording.cpp`, `model/app_start.cpp`, `windows/HelpWindow.xaml`, `windows/settings_audio_channel.cpp` |
| Микрофон выключен | [microphone-off](../assets/ui/microphone-off.svg) | `model/app_audio.cpp`, `model/app_commands.cpp`, `model/app_recording.cpp`, `model/app_start.cpp`, `windows/PanelWindow.xaml`, `windows/panel_menus.cpp` |
| Звук компьютера включён | [speaker](../assets/ui/speaker.svg) | `model/app_commands.cpp`, `model/app_recording.cpp`, `model/app_start.cpp`, `windows/HelpWindow.xaml`, `windows/SettingsWindow.xaml.cpp`, `windows/settings_audio_channel.cpp` |
| Звук компьютера выключен | [speaker-off](../assets/ui/speaker-off.svg) | `model/app_audio.cpp`, `model/app_commands.cpp`, `model/app_recording.cpp`, `model/app_start.cpp`, `windows/PanelWindow.xaml`, `windows/panel_menus.cpp` |
| Громкость | [volume](../assets/ui/volume.svg) | `windows/panel_menus.cpp`, `windows/settings_audio_channel.cpp` |
| Уровень сигнала | [audio-level](../assets/ui/audio-level.svg) | `windows/panel_menus.cpp`, `windows/settings_audio_channel.cpp` |
| Карандаш | [pen](../assets/ui/pen.svg) | `model/app_commands.cpp`, `model/app_shots.cpp`, `overlay/ink_cursor.cpp`, `windows/HelpWindow.xaml`, `windows/PaletteWindow.xaml`, `windows/PanelWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/history_row.cpp`, `windows/palette_menus.h`, `windows/settings_ink.cpp` |
| Маркер | [marker](../assets/ui/marker.svg) | `overlay/ink_cursor.cpp`, `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.h`, `windows/settings_ink.cpp` |
| Линия | [line](../assets/ui/line.svg) | `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.h`, `windows/settings_ink.cpp` |
| Стрелка | [arrow](../assets/ui/arrow.svg) | `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.h`, `windows/settings_ink.cpp` |
| Прямоугольник | [rectangle](../assets/ui/rectangle.svg) | `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.h`, `windows/settings_ink.cpp` |
| Эллипс | [ellipse](../assets/ui/ellipse.svg) | `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.h`, `windows/settings_ink.cpp` |
| Текст | [text](../assets/ui/text.svg) | `windows/PaletteWindow.xaml`, `windows/editor_options.cpp`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.cpp`, `windows/palette_menus.h`, `windows/settings_ink.cpp` |
| Выделить объект | [select](../assets/ui/select.svg) | `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.h` |
| Ластик | [eraser](../assets/ui/eraser.svg) | `overlay/ink_cursor.cpp`, `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp`, `windows/palette_menus.h` |
| Цвет | [color](../assets/ui/color.svg) | `windows/editor_options.cpp`, `windows/palette_menus.cpp`, `windows/settings_colors.cpp` |
| Толщина линии | [stroke-width](../assets/ui/stroke-width.svg) | `windows/editor_options.cpp`, `windows/palette_menus.cpp`, `windows/settings_ink.cpp` |
| Отменить | [undo](../assets/ui/undo.svg) | `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp` |
| Повторить | [redo](../assets/ui/redo.svg) | `windows/PaletteWindow.xaml`, `windows/editor_tool_strip.cpp` |
| Очистить рисунки | [clear](../assets/ui/clear.svg) | `windows/PaletteWindow.xaml`, `windows/editor_mask_ui.cpp`, `windows/editor_tool_strip.cpp`, `windows/settings_data.cpp` |
| Обрезать | [crop](../assets/ui/crop.svg) | `windows/editor_tool_strip.cpp` |
| Заливка | [fill](../assets/ui/fill.svg) | `windows/PaletteWindow.xaml`, `windows/editor_options.cpp`, `windows/palette_menus.cpp`, `windows/settings_ink.cpp` |
| Управление масками | [shield](../assets/ui/shield.svg) | `model/app_commands.cpp`, `model/app_held.cpp`, `model/app_masks.cpp`, `model/app_recording.cpp`, `model/app_start.cpp`, `windows/HelpWindow.xaml`, `windows/PanelWindow.xaml`, `windows/PanelWindow.xaml.cpp`, `windows/ShotEditorWindow.xaml`, `windows/SourcePickerWindow.xaml` |
| Непрозрачная плашка | [mask](../assets/ui/mask.svg) | `windows/HelpWindow.xaml`, `windows/editor_controls.cpp`, `windows/editor_mask_list.cpp`, `windows/editor_mask_ui.cpp`, `windows/editor_options.cpp`, `windows/editor_tool_strip.cpp` |
| Размытие | [blur](../assets/ui/blur.svg) | `windows/editor_controls.cpp`, `windows/editor_mask_ui.cpp`, `windows/editor_tool_strip.cpp` |
| Мозаика | [pixelate](../assets/ui/pixelate.svg) | `windows/editor_controls.cpp`, `windows/editor_mask_ui.cpp`, `windows/editor_tool_strip.cpp` |
| Обычный курсор | [cursor](../assets/ui/cursor.svg) | `model/app_commands.cpp`, `windows/PaletteWindow.xaml`, `windows/panel_menus.cpp`, `windows/settings_look.cpp`, `windows/settings_shots.cpp` |
| Подсветка курсора | [halo](../assets/ui/halo.svg) | `model/app_commands.cpp`, `windows/panel_menus.cpp`, `windows/settings_look.cpp` |
| Показать клики | [click](../assets/ui/click.svg) | `model/app_commands.cpp`, `windows/panel_menus.cpp`, `windows/settings_look.cpp` |
| Показать сочетания | [keyboard](../assets/ui/keyboard.svg) | `model/app_commands.cpp`, `windows/panel_menus.cpp`, `windows/settings_look.cpp` |
| Показать | [eye](../assets/ui/eye.svg) | `model/app_commands.cpp`, `windows/editor_mask_ui.cpp`, `windows/settings_diagnostics.cpp`, `windows/settings_shots.cpp` |
| Скрыть | [eye-off](../assets/ui/eye-off.svg) | `model/app_commands.cpp`, `model/app_start.cpp`, `windows/editor_mask_ui.cpp`, `windows/history_row.cpp`, `windows/settings_diagnostics.cpp` |
| Закрепить поверх окон | [pin](../assets/ui/pin.svg) | `model/app_commands.cpp`, `windows/settings_general.cpp` |
| Открепить | [pin-off](../assets/ui/pin-off.svg) | `model/app_commands.cpp` |
| Выбрать папку | [folder](../assets/ui/folder.svg) | `model/app_commands.cpp`, `model/app_core.cpp`, `model/app_files.cpp`, `model/app_recording.cpp`, `model/app_start.cpp`, `windows/HelpWindow.xaml`, `windows/SettingsWindow.xaml.cpp`, `windows/settings_recovery.cpp`, `windows/settings_shots.cpp`, `windows/settings_storage.cpp` |
| Показать в Проводнике | [folder-open](../assets/ui/folder-open.svg) | `model/app_files.cpp`, `model/app_recording.cpp`, `model/app_shots.cpp`, `windows/history_row.cpp`, `windows/settings_storage.cpp` |
| Видео MP4 | [file-video](../assets/ui/file-video.svg) | `model/app_commands.cpp`, `windows/HistoryWindow.xaml`, `windows/HistoryWindow.xaml.cpp`, `windows/history_row.cpp`, `windows/settings_storage.cpp` |
| Снимок PNG | [file-image](../assets/ui/file-image.svg) | `model/app_commands.cpp`, `model/app_exit.cpp`, `windows/HistoryWindow.xaml`, `windows/HistoryWindow.xaml.cpp`, `windows/history_row.cpp`, `windows/settings_storage.cpp` |
| Сохранить | [save](../assets/ui/save.svg) | `model/app_shots.cpp`, `windows/editor_shot_ui.cpp`, `windows/settings_diagnostics.cpp` |
| Копировать | [copy](../assets/ui/copy.svg) | `model/app_recording.cpp`, `model/app_shots.cpp`, `windows/editor_shot_ui.cpp`, `windows/history_row.cpp`, `windows/settings_diagnostics.cpp` |
| Буфер обмена | [clipboard](../assets/ui/clipboard.svg) | `model/app_shots.cpp`, `windows/settings_shots.cpp` |
| Воспроизвести | [play](../assets/ui/play.svg) | `model/app_recording.cpp`, `windows/history_row.cpp` |
| Переименовать | [rename](../assets/ui/rename.svg) | `windows/history_row.cpp` |
| В корзину | [trash](../assets/ui/trash.svg) | `model/app_commands.cpp`, `model/app_files.cpp`, `model/app_held.cpp`, `model/app_masks.cpp`, `windows/editor_mask_ui.cpp`, `windows/editor_options.cpp`, `windows/history_row.cpp`, `windows/settings_recovery.cpp` |
| Последние файлы | [history](../assets/ui/history.svg) | `model/app_commands.cpp`, `model/app_files.cpp`, `windows/HelpWindow.xaml`, `windows/HistoryWindow.xaml.cpp`, `windows/settings_data.cpp` |
| Поиск | [search](../assets/ui/search.svg) | `windows/SourcePickerWindow.xaml`, `windows/history_row.cpp` |
| Восстановить запись | [restore](../assets/ui/restore.svg) | `model/app_files.cpp`, `windows/editor_options.cpp`, `windows/settings_keys.cpp`, `windows/settings_recovery.cpp`, `windows/settings_storage.cpp` |
| Открыть отдельно | [external-link](../assets/ui/external-link.svg) | `model/app_audio.cpp`, `model/app_start.cpp`, `windows/settings_audio_channel.cpp`, `windows/settings_general.cpp` |
| Переместить панель | [grip](../assets/ui/grip.svg) | `windows/PanelWindow.xaml` |
| Дополнительные действия | [more](../assets/ui/more.svg) | `model/app_commands.cpp`, `windows/PanelWindow.xaml`, `windows/history_row.cpp` |
| Раскрыть меню | [chevron-down](../assets/ui/chevron-down.svg) | `windows/PaletteWindow.xaml`, `windows/PanelWindow.xaml`, `windows/settings_colors.cpp` |
| Перейти к разделу | [chevron-right](../assets/ui/chevron-right.svg) | `windows/SettingsWindow.xaml.cpp` |
| Назад | [back](../assets/ui/back.svg) | `windows/SettingsWindow.xaml` |
| Обновить | [refresh](../assets/ui/refresh.svg) | `model/app_files.cpp`, `model/app_recording.cpp`, `model/app_shots.cpp`, `model/app_start.cpp`, `windows/FrameCheckWindow.xaml.cpp`, `windows/SourcePickerWindow.xaml`, `windows/editor_mask_ui.cpp`, `windows/editor_shot_ui.cpp`, `windows/settings_recovery.cpp` |
| Закрыть | [close](../assets/ui/close.svg) | `model/app_commands.cpp`, `model/app_core.cpp`, `model/app_exit.cpp`, `model/app_files.cpp`, `model/app_masks.cpp`, `model/app_shots.cpp`, `model/app_start.cpp`, `overlay/region_bar.cpp`, `windows/FrameCheckWindow.xaml.cpp`, `windows/SourcePickerWindow.xaml`, `windows/card_view.cpp`, `windows/editor_mask_ui.cpp`, `windows/history_row.cpp` |
| Свернуть | [minimize](../assets/ui/minimize.svg) | `model/app_commands.cpp` |
| Развернуть | [expand](../assets/ui/expand.svg) | `model/app_commands.cpp`, `model/app_start.cpp`, `windows/PanelWindow.xaml` |
| Компактный режим | [compact](../assets/ui/compact.svg) | `model/app_commands.cpp` |
| Увеличить | [plus](../assets/ui/plus.svg) | `windows/MaskEditorWindow.xaml`, `windows/ShotEditorWindow.xaml`, `windows/editor_mask_ui.cpp` |
| Уменьшить | [minus](../assets/ui/minus.svg) | `windows/MaskEditorWindow.xaml`, `windows/ShotEditorWindow.xaml` |
| Системная тема | [system-theme](../assets/ui/system-theme.svg) | `windows/settings_general.cpp` |
| Светлая тема | [sun](../assets/ui/sun.svg) | `windows/settings_general.cpp` |
| Тёмная тема | [moon](../assets/ui/moon.svg) | `windows/settings_general.cpp` |
| Выйти | [exit](../assets/ui/exit.svg) | `model/app_commands.cpp`, `model/app_core.cpp`, `model/app_exit.cpp` |
| Настройки | [settings](../assets/ui/settings.svg) | `model/app_commands.cpp`, `windows/HistoryWindow.xaml`, `windows/SettingsWindow.xaml.cpp` |
| Параметры | [sliders](../assets/ui/sliders.svg) | `model/app_commands.cpp`, `model/app_start.cpp`, `windows/SettingsWindow.xaml.cpp` |
| Автозапуск | [startup](../assets/ui/startup.svg) | `windows/settings_general.cpp` |
| Горячая клавиша | [hotkey](../assets/ui/hotkey.svg) | `model/app_commands.cpp`, `model/app_core.cpp`, `windows/HelpWindow.xaml`, `windows/SettingsWindow.xaml.cpp` |
| Информация | [info](../assets/ui/info.svg) | `model/app_core.cpp`, `windows/HelpWindow.xaml`, `windows/SettingsWindow.xaml.cpp`, `windows/card_view.cpp` |
| Помощь | [help](../assets/ui/help.svg) | `model/app_commands.cpp`, `windows/settings_data.cpp` |
| Предупреждение | [warning](../assets/ui/warning.svg) | `windows/FrameCheckWindow.xaml`, `windows/HelpWindow.xaml`, `windows/PanelWindow.xaml`, `windows/card_view.cpp`, `windows/history_row.cpp`, `windows/settings_rows.cpp` |
| Ошибка | [error](../assets/ui/error.svg) | `windows/MaskEditorWindow.xaml`, `windows/ShotEditorWindow.xaml`, `windows/card_view.cpp` |
| Подтвердить | [check](../assets/ui/check.svg) | `model/app_audio.cpp`, `model/app_core.cpp`, `model/app_files.cpp`, `model/app_held.cpp`, `model/app_recording.cpp`, `model/app_types.h`, `overlay/region_bar.cpp`, `windows/HistoryWindow.xaml.cpp`, `windows/card_view.cpp`, `windows/editor_mask_list.cpp`, `windows/editor_mask_ui.cpp`, `windows/editor_options.cpp`, `windows/history_row.cpp`, `windows/settings_rows.cpp`, `windows/source_rows.cpp` |

## Логотипы

| Файл | Где используется |
| --- | --- |
| [logo-dark](../assets/brand/logo-dark.svg) | `src/app/windows/HelpWindow.xaml.cpp` |
| [logo-light](../assets/brand/logo-light.svg) | `src/app/windows/HelpWindow.xaml.cpp` |
| [logo-mono](../assets/brand/logo-mono.svg) | `src/app/windows/HelpWindow.xaml.cpp`, `src/app/windows/HistoryWindow.xaml.cpp` |
| [mark-mono](../assets/brand/mark-mono.svg) | `src/app/windows/HelpWindow.xaml.cpp`, `src/app/windows/SettingsWindow.xaml.cpp` |
| [mark-small](../assets/brand/mark-small.svg) | `src/app/windows/SettingsWindow.xaml.cpp` |
| [mark](../assets/brand/mark.svg) | `src/app/windows/HelpWindow.xaml.cpp` |
| [stacked-dark](../assets/brand/stacked-dark.svg) | `src/app/windows/HistoryWindow.xaml.cpp` |
| [stacked-light](../assets/brand/stacked-light.svg) | `src/app/windows/HistoryWindow.xaml.cpp` |
| [wordmark](../assets/brand/wordmark.svg) | `src/app/windows/help_common.cpp`, `src/app/windows/settings_data.cpp` |

## Область уведомлений

Вариант выбирает `shell/tray.cpp` по фону панели задач Windows.

| Состояние | Светлая панель | Тёмная панель |
| --- | --- | --- |
| Готово | [ICO](../assets/windows/tray/light/ready.ico) | [ICO](../assets/windows/tray/dark/ready.ico) |
| Запись | [ICO](../assets/windows/tray/light/recording.ico) | [ICO](../assets/windows/tray/dark/recording.ico) |
| Пауза | [ICO](../assets/windows/tray/light/paused.ico) | [ICO](../assets/windows/tray/dark/paused.ico) |
| Сохранение | [ICO](../assets/windows/tray/light/saving.ico) | [ICO](../assets/windows/tray/dark/saving.ico) |
| Требует внимания | [ICO](../assets/windows/tray/light/attention.ico) | [ICO](../assets/windows/tray/dark/attention.ico) |
