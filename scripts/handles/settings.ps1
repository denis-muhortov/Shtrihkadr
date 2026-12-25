# Серия settings: в 1.1.0 окно настроек открывалось чёрным, и через несколько секунд программа закрывалась с ошибкой.
# Сценарий открывает настройки и обходит все разделы в двух темах и в узком окне. Подключается точкой из
# check-handles.ps1. Автозапуск и другие общие с Windows параметры не меняет: только читает разделы и щёлкает тему.
$settingsPages = [ordered]@{
    General = 'SettingsTopmost'; Storage = 'SettingsFolderMode'; Recording = 'SettingsFps.30'; Audio = 'SettingsSpeakerRecord'; Shots = 'SettingsShotAction'
    Look = 'SettingsHalo'; Keys = 'SettingsHotkeystartRecordingChange'; Data = 'SettingsHistory'
}

# Начало текста ошибки одной строкой и без путей: сообщение XAML бывает длинным, а суть в первых словах.
function Error-Text {
    $path = "$($script:Data)\logs\errors.txt"; if (-not (Test-Path $path)) { return }
    $text = ([IO.File]::ReadAllText($path) -replace '(\b[A-Za-z]:[\\/]|\\\\)[^\r\n"]*', '<путь>' -replace '\s+', ' ').Trim()
    $text.Substring(0, [Math]::Min(600, $text.Length))
}
function Assert-Alive([string]$step) {
    if (-not $script:App.HasExited) {
        if ([Native]::Send($script:Host_, 0, [IntPtr]::Zero, [IntPtr]::Zero) -ne -1) { return }
        # Молчит и зависшая программа, и та, что уже закрывается: пока Windows собирает дамп, процесс ещё жив.
        if (-not $script:App.WaitForExit(60000)) { throw "Программа не отвечает: $step" }
    }
    $lines = @(Journal-Lines | Where-Object { $_ -match 'app\.unhandled|settings\.' } | Select-Object -Last 4 | ForEach-Object { ($_ -replace '^\S+ \S+ ').Trim() })
    $text = Error-Text; if ($text) { $lines += $text }
    throw "Программа закрылась: $step. Код выхода 0x$('{0:X8}' -f $script:App.ExitCode). Журнал: $(if ($lines) { $lines -join ' | ' } else { 'пусто' })"
}
# Раздел построен, когда его заголовок и первая строка получили размер на экране. Чёрное окно так не поймать:
# картинку смотрят глазами.
function Page-Shown([string]$id) {
    foreach ($part in @('SettingsTitle', $id) | Where-Object { $_ }) {
        $element = ById $part 0; if (-not $element) { return $false }
        $box = $element.Current.BoundingRectangle; if ($box.IsEmpty -or $box.Width -lt 1 -or $box.Height -lt 1) { return $false }
    }
    $true
}
function Walk-Pages([string]$where, [bool]$narrow) {
    $bad = @(); $slow = 0
    foreach ($page in $settingsPages.psbase.Keys) {  # просто .Keys вернул бы запись «Keys», а не список разделов
        if ($narrow) { [void](Use-Element (ById 'SettingsBack' 3)) }
        $timer = [Diagnostics.Stopwatch]::StartNew()
        if (-not (Use-Element (ById "SettingsNav$page" 5))) { Assert-Alive "$where, раздел $page"; $bad += "$page не нажимается"; continue }
        $shown = WaitFor { $script:App.HasExited -or (Page-Shown $settingsPages[$page]) } 6
        Assert-Alive "$where, раздел $page"
        if (-not $shown) { $bad += "$page без содержимого" }
        $slow = [Math]::Max($slow, $timer.ElapsedMilliseconds); Start-Sleep -Milliseconds 700; Assert-Alive "$where, раздел $page"
    }
    Check "Настройки, ${where}: все разделы открываются" ($bad.Count -eq 0) "$(if ($bad) { $bad -join ', ' } else { "дольше всего $slow мс" })"
}

# «ОК» только после полного обхода: на 1.1.0 и после раннего закрытия программы судить о раскладке не по чему.
function Report-Layout([bool]$whole) {
    $title = 'Раскладка строк сходится сама'; $lines = @(Journal-Lines)
    $stopped = @($lines | Where-Object { $_ -match 'settings\.layout' }).Count
    $drawn = @($lines | ForEach-Object { if ($_ -match 'settings\.ready (\w+)') { $Matches[1] } } | Select-Object -Unique).Count
    if ($stopped) { Check $title $false "остановок: $stopped" }
    elseif (-not @($lines | Where-Object { $_ -match 'settings\.open' }).Count) { Unchecked $title 'в журнале нет settings.open: настройки не открывались или версия до 1.1.1' }
    elseif (-not $whole -or $drawn -lt $settingsPages.psbase.Count) { Unchecked $title "обход настроек не закончен, показано разделов: $drawn" }
    else { Check $title $true }
}
function Run-Settings([string]$name) {
    $whole = $false
    try { Walk-Settings; $whole = $true }
    catch {
        # Программа могла закрываться прямо во время нажатия: ждём её конца, чтобы назвать код выхода и строку журнала.
        $failure = $_
        if ($failure.Exception.Message -notmatch '^Программа (закрылась|не отвечает)') { [void]$script:App.WaitForExit(10000); Assert-Alive "во время действия: $($failure.Exception.Message)" }
        throw $failure
    } finally { Report-Layout $whole }
}
function Walk-Settings {
    [void](Use-Element (ById 'More')); if (-not (Use-Element (ById 'MoreSettings' 5))) { throw 'В меню «Ещё» нет пункта «Настройки»' }
    $shown = WaitFor { $script:App.HasExited -or (Page-Shown 'SettingsTopmost') } 15; Assert-Alive 'открытие настроек'
    Check 'Настройки открываются, содержимое построено' ([bool]$shown)
    Start-Sleep -Seconds 8; Assert-Alive 'настройки открыты и никто их не трогает'  # 1.1.0 закрывалась через несколько секунд
    Check 'Настройки не закрывают программу за 8 секунд' $true

    Walk-Pages 'тёмная тема' $false
    [void](Use-Element (ById 'SettingsNavGeneral')); [void](Use-Element (ById 'SettingsTheme.Light' 5)); Start-Sleep -Seconds 1; Assert-Alive 'смена темы'
    Walk-Pages 'светлая тема' $false

    $id = New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, 'SettingsTitle'
    $window = Roots | Where-Object { $_.FindFirst($Descendants, $id) } | Select-Object -First 1
    if (-not $window) { throw 'Окно настроек не найдено' }
    $box = $window.Current.BoundingRectangle; $size = $window.GetCurrentPattern([System.Windows.Automation.TransformPattern]::Pattern)
    # Ширину плавно проводим через все переломы раскладки: подпись и элемент встают то рядом, то друг под другом.
    for ($width = $box.Width; $width -ge 300; $width -= 60) { $size.Resize($width, $box.Height); Start-Sleep -Milliseconds 120; Assert-Alive "ширина $width" }
    Start-Sleep -Milliseconds 500; Walk-Pages 'узкое окно' $true
    $size.Resize($box.Width, $box.Height); Start-Sleep -Milliseconds 700; Assert-Alive 'возврат ширины'

    foreach ($k in 1..3) {
        $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close(); Start-Sleep -Milliseconds 500
        [void](Use-Element (ById 'More')); [void](Use-Element (ById 'MoreSettings' 5)); [void](ById 'SettingsNavGeneral' 8); Start-Sleep -Seconds 1; Assert-Alive "повторное открытие $k"
    }
    Check 'Настройки закрываются и открываются снова' ([bool](ById 'SettingsNavGeneral' 2))
    $errors = @(Journal-Lines | Where-Object { $_ -match 'app\.unhandled' }).Count
    Check 'В журнале нет необработанных ошибок' ($errors -eq 0) "строк: $errors"
}
