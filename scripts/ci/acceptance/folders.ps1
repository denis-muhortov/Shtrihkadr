# Приёмка A19, A20: стандартные, общая и раздельные папки, недоступный диск. Подключается из ui-acceptance.ps1.
. "$PSScriptRoot\settings-lib.ps1"
. "$PSScriptRoot\..\small-disk.ps1"

function St-Shell { @((New-Object -ComObject Shell.Application).Windows()) | Where-Object { $_ } }
function St-CloseExplorer { St-Shell | ForEach-Object { $_.Quit() } }
function St-Explorer([string]$path) {
    Start-Process explorer.exe "/select,`"$path`""
    $seen = [bool](WaitFor { St-Shell | Where-Object { try { @($_.Document.SelectedItems() | Where-Object { $_.Path -eq $path }).Count } catch { $false } } } 15)
    if (-not $seen) {
        Shot "A19-проводник-$([IO.Path]::GetExtension($path).Trim('.'))"
        Write-Host "Окна Проводника: $(@(St-Shell | ForEach-Object { try { "$($_.LocationURL) [$(@($_.Document.SelectedItems() | ForEach-Object Path) -join ';')]" } catch { "$_" } }) -join ' | ')"
    }
    $seen
}
function St-PickFolder([string]$id, [string]$dir) {
    $button = ById $id 8; if (-not $button) { Check "Кнопка $id есть" $false; return }
    St-Click $button  # щелчок мышью: диалог модальный, вызов через UI Automation ждал бы его закрытия
    $edit = ById '1152' 10; if (-not $edit) { Tree 'A20-диалог'; Check "Открылся выбор папки ($id)" $false; return }
    # Поле системного диалога не даёт задать текст через UI Automation: путь вставляется из буфера, как в A14.
    [System.Windows.Forms.Clipboard]::SetText($dir); St-Click $edit; Keys '^a'; Keys '^v'
    # У строк списка в диалоге идентификаторы тоже числа, поэтому «1» ищется вместе с подписью кнопки.
    $ok = New-Object System.Windows.Automation.AndCondition (St-Condition $UIA::AutomationIdProperty '1'), (St-Condition $UIA::NameProperty 'Выбрать')
    for ($i = 0; $i -lt 3 -and (ById '1152' 1); $i++) { $accept = WaitFor { Search $ok } 2; if ($accept) { St-Click $accept }; Start-Sleep 1 }
    Check "Диалог выбора папки закрылся ($id)" (-not (ById '1152' 1))
}
# Отключить и вернуть том из small-disk.ps1, как выдернутый и подключённый диск.
function St-Disk([string]$verb) {
    [IO.File]::WriteAllLines($diskScript, [string[]]@("select vdisk file=`"$diskFile`"", "$verb vdisk"), [Text.Encoding]::ASCII)
    $said = & diskpart.exe /s $diskScript; Write-Host "diskpart ${verb}: $(($said | Where-Object { $_ }) -join ' ')"; Start-Sleep 2
}

# Сеть закрывается только для самой программы: без неё машина CI потеряла бы связь с GitHub.
function St-Offline {
    $script:stWall = @(Get-NetFirewallProfile | Where-Object { "$($_.Enabled)" -ne 'True' } | ForEach-Object Name)
    if ($script:stWall) { Set-NetFirewallProfile -Name $script:stWall -Enabled True }
    foreach ($way in 'Outbound', 'Inbound') { [void](New-NetFirewallRule -Name "sk-offline-$way" -DisplayName "sk-offline-$way" -Direction $way -Program $stExe -Action Block) }
    @(Get-NetFirewallRule -Name 'sk-offline-*' | Where-Object { "$($_.Enabled)" -eq 'True' }).Count -eq 2 -and -not @(Get-NetFirewallProfile | Where-Object { "$($_.Enabled)" -ne 'True' })
}
function St-Online {
    Remove-NetFirewallRule -Name 'sk-offline-*' -ErrorAction SilentlyContinue
    if ($script:stWall) { Set-NetFirewallProfile -Name $script:stWall -Enabled False }
}

Section 'A19 · Стандартные папки' {
    $videos = [Environment]::GetFolderPath('MyVideos', 'DoNotVerify'); $pictures = [Environment]::GetFolderPath('MyPictures', 'DoNotVerify')
    $moved = 'D:\sk-a19-video'; $done = $false
    try {
        Check 'Сеть для программы закрыта брандмауэром' (St-Offline)
        St-Quit; [void](WaitFor { -not (Get-Process Shtrihkadr -ErrorAction SilentlyContinue) } 5)
        Remove-Item "$env:TEMP\sk-ui-light-True-0-st-a19n" -Recurse -Force -ErrorAction SilentlyContinue
        Start-App 'light' $true '' @{} '-st-a19n' -Keep  # без settings.json: настоящий первый запуск
        Check 'Показана подсказка первого запуска' ((Card-Title 'welcome' 15) -like '*Выберите, что записать'); Press-Id 'CardAction-welcome-0'  # папки не выбираются
        Pick-Scene; Check 'Без выбора папок ролик в «Видео»' ([bool](St-Record (Join-Path $videos 'Штрихкадр')))
        Check 'Без выбора папок снимок в «Изображения»' ([bool](St-Take (Join-Path $pictures 'Штрихкадр'))); Stop-App
        St-Start 'a19' @{ folders = @{ mode = 'standard' } }; Pick-Scene; $video = St-Record (Join-Path $videos 'Штрихкадр')
        Check 'Ролик в «Видео\Штрихкадр»' ([bool]$video) "$($video.FullName)"; $dir = Join-Path $pictures 'Штрихкадр'; $shot = St-Take $dir
        Check 'Снимок в «Изображения\Штрихкадр»' ([bool]$shot) "$($shot.FullName)"
        Check 'Проводник показывает ролик' (St-Explorer $video.FullName); Check 'Проводник показывает снимок' (St-Explorer $shot.FullName)
        St-CloseExplorer
        $stray = @(Get-ChildItem $script:Data -Recurse -File -Include *.mp4, *.png, *.jpg, *.bmp -ErrorAction SilentlyContinue)
        Check 'В папку данных программы ничего не легло' ($stray.Count -eq 0) ($stray.FullName -join ', '); Shot 'A19-сохранено'; Stop-App
        New-Item -ItemType Directory -Force $moved | Out-Null; $code = [SkAcceptSettings]::MoveVideos($moved)
        Check 'Системная папка «Видео» переназначена' ($code -eq 0) ('HRESULT {0:X8}' -f $code); St-Again; Pick-Scene
        $video = St-Record (Join-Path $moved 'Штрихкадр'); Check 'Ролик пошёл в переназначенную «Видео»' ([bool]$video) "$($video.FullName)"
        Check '«Видео» на другом локальном диске' ($video -and $video.FullName[0] -ne $videos[0] -and (New-Object IO.DriveInfo 'D').DriveType -eq 'Fixed') "$($video.FullName)"
        Stop-App; $done = $true
    } finally {
        St-Online; St-Clean $done 'A19'; St-CloseExplorer; [void][SkAcceptSettings]::MoveVideos($videos); Remove-Item $moved -Recurse -Force -ErrorAction SilentlyContinue
    }
}

Section 'A20 · Общая и раздельные папки' {
    # Не TEMP: он записан коротким именем, а диалог выбора папки возвращает полное.
    $base = Join-Path $env:LOCALAPPDATA 'sk-a20'; Remove-Item $base -Recurse -Force -ErrorAction SilentlyContinue
    $shared, $videos, $shots = 'общая', 'ролики', 'снимки' | ForEach-Object { (New-Item -ItemType Directory -Force "$base\$_").FullName }
    $standard = Join-Path ([Environment]::GetFolderPath('MyPictures', 'DoNotVerify')) 'Штрихкадр'
    function St-Listing { (@(Get-ChildItem $shared -File | Sort-Object Name | ForEach-Object { "$($_.Name):$($_.Length)" })) -join ';' }
    $done = $false
    try {
        St-Start 'a20' @{ folders = @{ mode = 'shared' } }
        St-Settings 'SettingsNavStorage'; St-PickFolder 'SettingsFolderVideoChoose' $shared; St-Close '*Настройки*'
        Check 'Общий каталог выбран командой' ([bool](WaitFor { (St-Json).folders.shared -eq $shared } 5))
        Pick-Scene; Check 'Общая папка принимает ролик' ([bool](St-Record $shared))
        Check 'Общая папка принимает снимок' ([bool](St-Take $shared)); $old = St-Listing; St-Settings 'SettingsNavStorage'; $combo = ById 'SettingsFolderMode'
        $combo.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand()
        $condition = New-Object System.Windows.Automation.AndCondition (St-Condition $UIA::NameProperty 'Отдельные папки'),
            (St-Condition $UIA::ControlTypeProperty ([System.Windows.Automation.ControlType]::ListItem))
        Check 'Режим «Отдельные папки» выбирается в настройках' (Use-Element (WaitFor { Search $condition } 5))
        Check 'Выбор режима записан' ([bool](WaitFor { (St-Json).folders.mode -eq 'separate' } 5))
        $combo.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Collapse(); Start-Sleep -Milliseconds 300
        St-PickFolder 'SettingsFolderVideoChoose' $videos; St-PickFolder 'SettingsFolderShotChoose' $shots
        Check 'Раздельные папки выбраны командой' ([bool](WaitFor { $f = (St-Json).folders; $f.videos -eq $videos -and $f.shots -eq $shots } 5))
        St-Close '*Настройки*'; Pick-Scene; Check 'Ролик в папке видео' ([bool](St-Record $videos))
        Check 'Снимок в папке снимков' ([bool](St-Take $shots)); Check 'Прежние файлы не перенесены' ((St-Listing) -eq $old) "$old"; Stop-App; St-Again
        St-Settings 'SettingsNavStorage'; $v = (ById 'SettingsFolderVideoPath').Current.Name; $s = (ById 'SettingsFolderShotPath').Current.Name
        Check 'Перезапуск сохраняет выбор' ($v -eq $videos -and $s -eq $shots) "$v | $s"; Shot 'A20-раздельные'; Press-Id 'SettingsFolderVideoRestore'
        Check '«Вернуть стандартную» в настройках' ([bool](WaitFor { -not (St-Json).folders.videos } 5)); St-Close '*Настройки*'; Stop-App

        $letter = Disk-Create 200; New-Item -ItemType Directory -Force "${letter}:\снимки", "${letter}:\ролики" | Out-Null
        St-Folders @{ shots = "${letter}:\снимки" }; St-Again
        St-Disk 'detach'; Check 'Диск отключён' (-not (Test-Path "${letter}:\")); $count = @(Get-ChildItem $base, $standard -Recurse -Filter *.png -ErrorAction SilentlyContinue).Count; St-Monitor-Shot
        Check 'О недоступном диске есть сообщение' ((Card-Title 'folder-shot' 10) -like '*Снимок не сохранён'); $text = ById 'CardText-folder-shot' 2
        Check 'В сообщении назван путь' ([bool]($text -and $text.Current.Name -like "*${letter}:\*"))
        $now = @(Get-ChildItem $base, $standard -Recurse -Filter *.png -ErrorAction SilentlyContinue).Count
        Check 'Молча в другое место не сохранено' ($now -eq $count) "было $count, стало $now"; Shot 'A20-диск'; St-Disk 'attach'
        Check 'Диск подключён обратно под той же буквой' ([bool](WaitFor { Test-Path "${letter}:\" } 20))
        Press-Id 'CardAction-folder-shot-0'; Check '«Повторить» сохраняет тот же снимок' ([bool](St-New "${letter}:\снимки" '*.png' @()))
        St-Disk 'detach'; $known = St-Known $standard '*.png'; St-Monitor-Shot; [void](ById 'CardAction-folder-shot-1' 10)
        Press-Id 'CardAction-folder-shot-1'; $file = St-New $standard '*.png' $known
        Check '«Вернуть стандартную» по команде сохраняет снимок' ([bool]$file) "$($file.FullName)"
        Check 'Настройка вернулась к стандартной' ([bool](WaitFor { -not (St-Json).folders.shots } 5)); Stop-App

        St-Folders @{ videos = "${letter}:\ролики" }; St-Again; Pick-Scene; Press-Id 'Record'
        Check 'О недоступной папке видео есть сообщение' ((Card-Title 'folder-video' 10) -like '*Папка для видео недоступна'); $text = ById 'CardText-folder-video' 2
        Check 'В нём назван путь видео' ([bool]($text -and $text.Current.Name -like "*${letter}:\*")); Shot 'A20-диск-видео'
        Check 'Запись сама не ушла в другое место' (-not (ById 'Stop' 1))
        Press-Id 'CardAction-folder-video-1'; Check 'После «Вернуть стандартную» запись идёт' ([bool](ById 'Stop' 10)); Start-Sleep 1
        Check 'Ролик в стандартной «Видео»' ([bool](St-Stop (Join-Path ([Environment]::GetFolderPath('MyVideos', 'DoNotVerify')) 'Штрихкадр')))
        Check 'Настройка видео вернулась к стандартной' ([bool](WaitFor { -not (St-Json).folders.videos } 5)); Stop-App; $done = $true
    } finally {
        St-Clean $done 'A20'; if (Test-Path $diskFile) { Disk-Remove }; Remove-Item $base -Recurse -Force -ErrorAction SilentlyContinue
    }
}
