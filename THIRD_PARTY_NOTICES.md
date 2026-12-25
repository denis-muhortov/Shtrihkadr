# Сторонние компоненты Штрихкадра

Лицензия [GPL-3.0-only](LICENSE) охватывает собственные материалы проекта. Сторонние пакеты загружаются при сборке и сохраняют условия соответствующих правообладателей. Версии прямых зависимостей NuGet заданы в [Versions.props](msbuild/Versions.props), подключения — в [проекте приложения](src/app/Shtrihkadr.vcxproj) и [проекте движка](src/engine/engine.vcxproj).

| Компонент | Для чего используется | Где искать условия |
| --- | --- | --- |
| [Microsoft.WindowsAppSDK.WinUI](https://www.nuget.org/packages/Microsoft.WindowsAppSDK.WinUI) и его зависимости | WinUI 3, XAML и среда выполнения | Microsoft Software License Terms и уведомления в файлах `license.txt` и `NOTICE.txt` соответствующих пакетов |
| [Microsoft.Windows.CppWinRT](https://www.nuget.org/packages/Microsoft.Windows.CppWinRT) | Проекция Windows Runtime для C++ | MIT, файл `LICENSE` в пакете |
| [Microsoft.Web.WebView2](https://www.nuget.org/packages/Microsoft.Web.WebView2) | Компоненты WinUI, включая Microsoft.Web.WebView2.Core.dll | Условия SDK в `LICENSE.txt` и уведомления в `NOTICE.txt` |
| [Windows SDK BuildTools](https://www.nuget.org/packages/Microsoft.Windows.SDK.BuildTools) и [BuildTools.MSIX](https://www.nuget.org/packages/Microsoft.Windows.SDK.BuildTools.MSIX) | Сборка, ресурсы и упаковка MSIX | Лицензии инструментов в соответствующих пакетах |
| [Inno Setup](https://jrsoftware.org/files/is/license.txt) | Установщик EXE | Лицензия Inno Setup |

Приложение использует системные Windows.Graphics.Capture, WASAPI, Direct3D и Media Foundation. Среда выполнения Windows App SDK включается в самодостаточную сборку. Пакеты VCLibs для Store могут предоставляться средствами Windows. Отдельные файлы шрифтов Windows в репозитории не распространяются.

## Лицензии в поставке для Windows

Полные тексты лицензий и уведомлений находятся в папке `licenses`. После установки через EXE она расположена в каталоге Штрихкадра, в MSIX — в корне пакета. Файл `LICENSE` содержит GPLv3. Подпапки содержат документы из пакетов, которые использовались при сборке. Компоненты Microsoft распространяются отдельно от исходного кода Штрихкадра на условиях соответствующих поставщиков. Для версии 1.1.1 доступны [исходники, сценарии и инструкции сборки](https://github.com/denis-muhortov/Shtrihkadr/tree/v1.1.1). Для остальных версий выберите соответствующий тег на [странице выпусков](https://github.com/denis-muhortov/Shtrihkadr/releases).

## Перед распространением бинарных сборок

1. Сверьте фактический состав поставки с версиями восстановленных пакетов. Условия для распространяемых двоичных компонентов Microsoft могут отличаться от лицензий на исходный код их проектов.
2. Включите в комплект полный текст GPLv3 и применимые тексты лицензий, уведомления об авторских правах и сторонних компонентах из соответствующих версий зависимостей. Эта страница не заменяет оригинальные уведомления.
3. Для каждого выпуска укажите, где получить соответствующий исходный код, включая скрипты сборки и установки. Привязывайте ссылку к точному коммиту или тегу выпуска.
