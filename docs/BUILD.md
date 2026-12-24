# Сборка, тесты и установщик

## Что нужно

| Инструмент | Версия |
| --- | --- |
| Windows | 10 22H2 или 11, x64 |
| Visual Studio или Build Tools | 2022 (17.x) либо 2026, рабочая нагрузка «Разработка классических приложений на C++» и компонент «Разработка приложений WinUI» |
| Windows SDK | 10.0.26100 |
| Inno Setup | 6.7 или новее, только для установщика |
| Python | 3.10 или новее, только для проверки графики |

Версии пакетов NuGet закреплены в [msbuild/Versions.props](../msbuild/Versions.props): Windows App SDK (WinUI) 2.7.2, C++/WinRT 3.1.261203.4, WebView2 1.0.3719.77, SDK Build Tools 10.0.26100.4654. Набор компилятора выбирает [msbuild/Toolset.props](../msbuild/Toolset.props): v145 в Visual Studio 2026, иначе v143.

## Команды

Выполняйте в PowerShell из корня репозитория.

```powershell
# Восстановление пакетов и сборка решения (Debug или Release)
scripts\build.ps1 -Configuration Release

# Только приложение
scripts\build.ps1 -Configuration Release -Target Shtrihkadr

# Тесты ядра: чистая логика, видеокарта не нужна
build\bin\Release\core_tests\core_tests.exe

# Тесты движка: каждый в отдельном процессе, отчёт в artifacts\engine-tests.txt
scripts\run-engine-tests.ps1
scripts\run-engine-tests.ps1 -Filter recorder

# Покрытие графики и обновление карты docs\ICONS.md
python tools\check-assets.py --write

# Приложение вместе с установщиком
scripts\build-installer.ps1 -Version 1.0.0
```

Результаты появляются в `build\bin\Release\Shtrihkadr\Shtrihkadr.exe` и `build\installer\Shtrihkadr-Setup-<версия>-x64.exe`. Решение `Shtrihkadr.sln` открывается в Visual Studio, запускаемый проект — `Shtrihkadr`.

Тесты движка открывают свои окна с цветными клетками, проигрывают тихий тон и на несколько секунд занимают рабочий стол. Чужие окна, микрофон и файлы пользователя они не записывают на диск. Без звукового устройства или Media Foundation часть тестов печатает `ПРОПУСК`.

Логику ядра можно проверить и в Linux: `tools/test-core.sh` собирает её `g++` с проверкой памяти.

## Переменные окружения для проверок

| Переменная | Что делает |
| --- | --- |
| `SK_DATA_DIR` | Другая папка вместо `%LOCALAPPDATA%\Shtrihkadr`: настройки, история, журнал, фрагменты |
| `SK_UI_SCREENSHOTS=1` | Не исключать окна программы из захвата. Нужна для снимков интерфейса, для записи не подходит |
| `SK_ENCODER=software` или `hardware` | Записывать только этим видом кодировщика, без запасного. Нужна для замеров, при обычной работе не задаётся |
| `SK_TOUCH=1` | Крупные кнопки 44 × 44, как в планшетном режиме Windows |
| `SK_TRACE_ERRORS=1` | Писать текст ошибок запуска в `logs\errors.txt`. В обычном журнале остаётся только код |

## Командная строка приложения

| Ключ | Что делает |
| --- | --- |
| `--login` | Запуск вместе с Windows: панель появляется без перехвата фокуса |
| `--quit` | Закрыть работающую копию. Во время записи не действует |

## Установщик

[installer/shtrihkadr.iss](../installer/shtrihkadr.iss) ставит программу в `%LOCALAPPDATA%\Programs\Shtrihkadr` текущего пользователя. Среда Windows App SDK и библиотеки C++ лежат рядом с программой, отдельно ничего не загружается. Небольшая программа [src/media_check](../src/media_check/main.cpp) до копирования файлов проверяет кодировщики Windows. Свободное место установщик тоже проверяет заранее, а его объём `build-installer.ps1` считает по собранным файлам.

Тихая установка: `Shtrihkadr-Setup-1.0.0-x64.exe /VERYSILENT /SUPPRESSMSGBOXES`. Флажки задаёт `/TASKS="startup,topmost"`, пустое значение снимает оба. Код 7 означает, что компьютер не подходит, не хватает места или идёт запись, причина есть в журнале `/LOG=файл`.

Цифровой подписи у сборок нет: для неё нужен сертификат владельца. Windows SmartScreen может показать предупреждение. Подписывать нужно `Shtrihkadr.exe`, `media_check.exe` и готовый установщик.

## Проверки в GitHub Actions

[Рабочий процесс](../.github/workflows/windows.yml) запускается при отправке в `main` на `windows-2025`. Первое задание собирает ядро и движок и выполняет их тесты с программным кодировщиком и виртуальным звуковым кабелем. Второе собирает приложение и установщик, он лежит в артефакте `installer`. Правки только в документах прогон не запускают.

Быстрая проверка движка без приложения, при желании — только тестов с заданной строкой в имени:

```powershell
gh workflow run windows.yml -f engine=true -f filter=handles
```

[Третье](../.github/workflows/checks.yml) на чистой машине проверяет этот установщик: отказ без Media Foundation, первый запуск, интерфейс, установку, обновление и удаление. Сценарии приёмки A01–A20 после отправки в `main` сами не идут: их запускают вручную на установщике готового прогона.

```powershell
# Интерфейс, установщик и все сценарии приёмки
gh workflow run checks.yml -f run=<номер прогона windows>

# Только сценарии: темы capture, session, settings, keyboard, folders, review, long
gh workflow run checks.yml -f run=<номер> -f basic=false -f topics=session

# Отдельные сценарии по началу названия
gh workflow run checks.yml -f run=<номер> -f basic=false -f only="A11;История"

# A04 при масштабе экрана 150 %
gh workflow run checks.yml -f run=<номер> -f basic=false -f topics=capture -f only=A04 -f scale=150

# Длинная запись: 120 минут вместо трёх, 10 пауз и 30 снимков
gh workflow run checks.yml -f run=<номер> -f basic=false -f topics=long -f minutes=120
```

Темы удобно запускать отдельными прогонами одновременно: каждый получает свою машину. Обновление проверяется установщиком следующей версии, он лежит в артефакте `installer-next` и нужен только для этой проверки.

Отчёт `acceptance\отчёт.txt` и снимки экрана лежат в артефакте `checks`. Пункты, которые на виртуальной машине не наблюдаются, отчёт считает отдельно как «не проверено».

`scripts\ci\*.ps1` рассчитаны на одноразовую машину: они меняют разрешение экрана, автозапуск и устанавливают программу. На рабочем компьютере их не запускайте.
