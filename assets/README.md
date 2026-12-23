# Штрихкадр · графические ресурсы

[Спецификация продукта](../docs/PRODUCT.md) · [Исходный эскиз](../docs/assets/shtrihkadr.svg) · [Каталог в полном размере](catalog.png)

![Логотип Штрихкадра, пять состояний трея на двух фонах и 87 пиктограмм по группам](catalog.png)

## Логотипы

Все исходники в папке `brand` векторные. Название нарисовано кривыми, установка шрифта не требуется. Суффикс `light` означает светлый фон, `dark` — тёмный. Фон вокруг знака и текста прозрачный. Оставляйте вокруг знака свободное поле от четверти его ширины.

| Назначение | Векторный оригинал | PNG |
| --- | --- | --- |
| Значок приложения | [Основной](brand/mark.svg) · [Для 16–24 пикселей](brand/mark-small.svg) | [256 × 256](png/mark-256.png) · [1024 × 1024](png/mark-1024.png) |
| Горизонтальная подпись | [Светлый фон](brand/logo-light.svg) · [Тёмный фон](brand/logo-dark.svg) | [Светлый](png/logo-light.png) · [Тёмный](png/logo-dark.png) |
| Вертикальная подпись | [Светлый фон](brand/stacked-light.svg) · [Тёмный фон](brand/stacked-dark.svg) | [Светлый](png/stacked-light.png) · [Тёмный](png/stacked-dark.png) |
| Одноцветные версии | [Знак](brand/mark-mono.svg) · [Название](brand/wordmark.svg) · [Логотип](brand/logo-mono.svg) | Цвет задаёт интерфейс |

В цветном знаке используется переход от `#196457` до `#0A3738`, рамка `#F4FFF5`, росчерк `#87EDD1` и точка записи `#FF8974`. В малом варианте утолщены линии, увеличена точка и упрощён росчерк.

## Windows

[shtrihkadr.ico](windows/shtrihkadr.ico) подходит для EXE, установщика, ярлыка и окна приложения. Один ICO содержит 16 квадратных изображений со сторонами 16, 20, 24, 28, 30, 32, 36, 40, 48, 60, 64, 72, 80, 96, 128 и 256 пикселей. Варианты до 24 пикселей включительно берутся из малого знака.

В области уведомлений используйте вариант для текущего фона панели задач. При смене темы Windows обновляйте значок, сохраняя текущее состояние записи. У каждого ICO в трее есть размеры 16, 20, 24, 28, 32, 36, 40, 48 и 64 пикселя. К сообщению состояния добавляйте длительность, если идёт запись.

| Состояние | Светлая панель задач | Тёмная панель задач |
| --- | --- | --- |
| Готово | [SVG](tray/light/ready.svg) · [ICO](windows/tray/light/ready.ico) | [SVG](tray/dark/ready.svg) · [ICO](windows/tray/dark/ready.ico) |
| Запись | [SVG](tray/light/recording.svg) · [ICO](windows/tray/light/recording.ico) | [SVG](tray/dark/recording.svg) · [ICO](windows/tray/dark/recording.ico) |
| Пауза | [SVG](tray/light/paused.svg) · [ICO](windows/tray/light/paused.ico) | [SVG](tray/dark/paused.svg) · [ICO](windows/tray/dark/paused.ico) |
| Сохранение | [SVG](tray/light/saving.svg) · [ICO](windows/tray/light/saving.ico) | [SVG](tray/dark/saving.svg) · [ICO](windows/tray/dark/saving.ico) |
| Требует внимания | [SVG](tray/light/attention.svg) · [ICO](windows/tray/light/attention.ico) | [SVG](tray/dark/attention.svg) · [ICO](windows/tray/dark/attention.ico) |

## Команды интерфейса

В папке `ui` находятся 87 отдельных SVG. Порядок в таблицах совпадает с порядком в каталоге слева направо. Размер холста 24 × 24, базовая толщина линии 2, окончания и углы скруглены. Сохраняйте размер области нажатия не менее 36 × 36 логических пикселей даже при меньшем значке.

Для одноцветных SVG используется `currentColor`. При встраивании задавайте цвет явно или используйте изображение как маску с кистью темы. Самостоятельный просмотр SVG может показывать чёрный контур. Базовые цвета интерфейса — `#18332F` на светлом фоне и `#EFF9F4` на тёмном. Состояние кнопки также передаётся подписью или формой. Для экранного диктора указывайте название действия.

В расширенном ZIP дополнительно есть прозрачные PNG. Путь `png/ui/{light,dark}/{16,20,24,32,48}/` содержит варианты каждой команды с тем же именем. В `png/tray/{light,dark}/<состояние>/` лежат предпросмотры трея, в `png/` — варианты знака от 16 до 1024 пикселей. В рабочей папке проекта основными источниками остаются SVG.

### Захват

| Команда | SVG |
| --- | --- |
| Выбрать экран | [monitor](ui/monitor.svg) |
| Выбрать окно | [window](ui/window.svg) |
| Выделить область | [region](ui/region.svg) |
| Показать номера экранов | [identify](ui/identify.svg) |
| Повторить область | [last-region](ui/last-region.svg) |
| Сделать снимок | [screenshot](ui/screenshot.svg) |
| Снять текущий кадр | [snapshot](ui/snapshot.svg) |
| Режим видеозаписи | [video](ui/video.svg) |
| Отсчёт | [countdown](ui/countdown.svg) |

### Запись и звук

| Команда | SVG |
| --- | --- |
| Начать запись | [record](ui/record.svg) |
| Пауза | [pause](ui/pause.svg) |
| Продолжить запись | [resume](ui/resume.svg) |
| Остановить и сохранить | [stop](ui/stop.svg) |
| Начать заново | [restart](ui/restart.svg) |
| Микрофон включён | [microphone](ui/microphone.svg) |
| Микрофон выключен | [microphone-off](ui/microphone-off.svg) |
| Звук компьютера включён | [speaker](ui/speaker.svg) |
| Звук компьютера выключен | [speaker-off](ui/speaker-off.svg) |
| Громкость | [volume](ui/volume.svg) |
| Уровень сигнала | [audio-level](ui/audio-level.svg) |

### Рисование

| Команда | SVG |
| --- | --- |
| Карандаш | [pen](ui/pen.svg) |
| Маркер | [marker](ui/marker.svg) |
| Линия | [line](ui/line.svg) |
| Стрелка | [arrow](ui/arrow.svg) |
| Прямоугольник | [rectangle](ui/rectangle.svg) |
| Эллипс | [ellipse](ui/ellipse.svg) |
| Текст | [text](ui/text.svg) |
| Выделить объект | [select](ui/select.svg) |
| Ластик | [eraser](ui/eraser.svg) |
| Цвет | [color](ui/color.svg) |
| Толщина линии | [stroke-width](ui/stroke-width.svg) |

### Правка и защита

| Команда | SVG |
| --- | --- |
| Отменить | [undo](ui/undo.svg) |
| Повторить | [redo](ui/redo.svg) |
| Очистить рисунки | [clear](ui/clear.svg) |
| Обрезать | [crop](ui/crop.svg) |
| Заливка | [fill](ui/fill.svg) |
| Управление масками | [shield](ui/shield.svg) |
| Непрозрачная плашка | [mask](ui/mask.svg) |
| Размытие | [blur](ui/blur.svg) |
| Мозаика | [pixelate](ui/pixelate.svg) |

### Демонстрация

| Команда | SVG |
| --- | --- |
| Обычный курсор | [cursor](ui/cursor.svg) |
| Подсветка курсора | [halo](ui/halo.svg) |
| Показать клики | [click](ui/click.svg) |
| Показать сочетания | [keyboard](ui/keyboard.svg) |
| Показать | [eye](ui/eye.svg) |
| Скрыть | [eye-off](ui/eye-off.svg) |
| Закрепить поверх окон | [pin](ui/pin.svg) |
| Открепить | [pin-off](ui/pin-off.svg) |

### Файлы

| Команда | SVG |
| --- | --- |
| Выбрать папку | [folder](ui/folder.svg) |
| Показать в Проводнике | [folder-open](ui/folder-open.svg) |
| Видео MP4 | [file-video](ui/file-video.svg) |
| Снимок PNG | [file-image](ui/file-image.svg) |
| Сохранить | [save](ui/save.svg) |
| Копировать | [copy](ui/copy.svg) |
| Буфер обмена | [clipboard](ui/clipboard.svg) |
| Воспроизвести | [play](ui/play.svg) |
| Переименовать | [rename](ui/rename.svg) |
| В корзину | [trash](ui/trash.svg) |

### Навигация

| Команда | SVG |
| --- | --- |
| Последние файлы | [history](ui/history.svg) |
| Поиск | [search](ui/search.svg) |
| Восстановить запись | [restore](ui/restore.svg) |
| Открыть отдельно | [external-link](ui/external-link.svg) |
| Переместить панель | [grip](ui/grip.svg) |
| Дополнительные действия | [more](ui/more.svg) |
| Раскрыть меню | [chevron-down](ui/chevron-down.svg) |
| Перейти к разделу | [chevron-right](ui/chevron-right.svg) |
| Назад | [back](ui/back.svg) |
| Обновить | [refresh](ui/refresh.svg) |

### Окна и оформление

| Команда | SVG |
| --- | --- |
| Закрыть | [close](ui/close.svg) |
| Свернуть | [minimize](ui/minimize.svg) |
| Развернуть | [expand](ui/expand.svg) |
| Компактный режим | [compact](ui/compact.svg) |
| Увеличить | [plus](ui/plus.svg) |
| Уменьшить | [minus](ui/minus.svg) |
| Системная тема | [system-theme](ui/system-theme.svg) |
| Светлая тема | [sun](ui/sun.svg) |
| Тёмная тема | [moon](ui/moon.svg) |
| Выйти | [exit](ui/exit.svg) |

### Настройки и помощь

| Команда | SVG |
| --- | --- |
| Настройки | [settings](ui/settings.svg) |
| Параметры | [sliders](ui/sliders.svg) |
| Автозапуск | [startup](ui/startup.svg) |
| Горячая клавиша | [hotkey](ui/hotkey.svg) |
| Информация | [info](ui/info.svg) |
| Помощь | [help](ui/help.svg) |
| Предупреждение | [warning](ui/warning.svg) |
| Ошибка | [error](ui/error.svg) |
| Подтвердить | [check](ui/check.svg) |
