#include "pch.h"
#include "PanelWindow.xaml.h"
#if __has_include("PanelWindow.g.cpp")
#include "PanelWindow.g.cpp"
#endif

#include <algorithm>
#include <cmath>

#include "../controls/ui_kit.h"
#include "../model/messages.h"
#include "panel_menus.h"

namespace winrt::Shtrihkadr::implementation {
namespace {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using sk::Command;
using sk::PanelMode;

constexpr double kMeterWidth = 20;
// Сколько места отдаётся надписям при обычном размере текста.
constexpr double kNameWidth = 160, kCountNameWidth = 140, kAttentionWidth = 200;
constexpr std::wstring_view kRecordBlocked = L"Запись недоступна. Подробности в сообщении у панели";

void display(UIElement const& element, bool visible) {
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

void setGlyph(Shtrihkadr::SkIcon const& icon, sk::Icon value) {
    const auto name = to_hstring(sk::iconInfo(value).file);
    if (icon.Glyph() != name) icon.Glyph(name);
}

void setText(TextBlock const& block, std::wstring_view value) {
    if (std::wstring_view{block.Text()} != value) block.Text(hstring{value});
}

// Подсказка и имя для того, что само не получает фокус; пустая строка убирает их.
void explain(FrameworkElement const& element, std::wstring_view text) {
    if (std::wstring_view{Automation::AutomationProperties::GetName(element)} == text) return;
    Automation::AutomationProperties::SetName(element, hstring{text});
    sk::ui::setTip(element, text);
}

void identify(DependencyObject const& element, std::wstring_view id) {
    Automation::AutomationProperties::SetAutomationId(element.as<UIElement>(), hstring{id});
}

// Главное действие в состоянии «Требует внимания».
Command attentionCommand() {
    if (sk::app().state().recorder.resumeBlocker == sk::RejectReason::MasksNotVerified) return Command::EditMasks;
    return sk::app().canExecute(Command::RestoreSource) ? Command::RestoreSource : Command::TogglePause;
}

}  // namespace

void PanelWindow::wire(HWND owner) {
    using sk::ui::bindCommand;
    bindCommand(SourceButton(), Command::ChooseSource, L"Source");
    bindCommand(SkipButton(), Command::SkipCountdown, L"CountdownSkip");
    bindCommand(RestartButton(), Command::RestartCountdown, L"CountdownRestart");
    bindCommand(CancelButton(), Command::CancelCountdown, L"CountdownCancel");
    bindCommand(PauseButton(), Command::TogglePause, L"Pause");
    bindCommand(ResumeButton(), Command::TogglePause, L"Resume");
    bindCommand(CheckButton(), Command::CheckFrame, L"CheckFrame");
    bindCommand(StopButton(), Command::StopRecording, L"Stop");
    bindCommand(MicButton(), Command::ToggleMicrophone, L"Microphone");
    bindCommand(SpeakerButton(), Command::ToggleSpeaker, L"Speaker");
    bindCommand(RecordButton(), Command::StartRecording, L"Record");
    bindCommand(PenButton(), Command::ToggleDrawing, L"Draw");
    bindCommand(ShieldButton(), Command::EditMasks, L"Masks");
    bindCommand(CameraButton(), Command::ShotDefault, L"Camera");
    bindCommand(ExpandButton(), Command::ToggleCompact, L"Expand");
    // Переключатель меняет отметку сам, а рисование может и не начаться: показываем фактическое состояние.
    PenButton().Click([this](auto&&, auto&&) { PenButton().IsChecked(sk::app().state().drawing); });
    PrimaryButton().Click([](auto&&, auto&&) { sk::app().execute(attentionCommand()); });

    identify(CameraMenuButton(), L"CameraModes");
    sk::ui::describeElement(CameraMenuButton(), L"Режимы снимка");
    CameraMenuButton().Click([this, owner](auto&&, auto&&) { sk::panel::showCameraMenu(CameraMenuButton(), owner); });
    identify(MoreButton(), L"More");
    sk::ui::describeElement(MoreButton(), L"Дополнительные действия");
    MoreButton().Click([this, owner](auto&&, auto&&) { sk::panel::showMoreMenu(MoreButton(), owner, overflow_); });

    const auto audioMenu = [owner](Button const& button, sk::AudioFlow flow) {
        button.ContextRequested([owner, flow](UIElement const& sender, Input::ContextRequestedEventArgs const& args) {
            args.Handled(true);
            sk::panel::showAudioMenu(sender.as<FrameworkElement>(), owner, flow);
        });
    };
    audioMenu(MicButton(), sk::AudioFlow::Input);
    audioMenu(SpeakerButton(), sk::AudioFlow::Output);
}

bool PanelWindow::apply(sk::AppChange change) {
    if (change != sk::AppChange::Tick) applyState();
    applyLive();
    const std::wstring size = std::to_wstring(TimerText().Text().size()) + L":" +
                              std::to_wstring(CountDigit().Text().size());
    const bool resized = size != liveSize_;
    liveSize_ = size;
    return resized || change != sk::AppChange::Tick;
}

void PanelWindow::applyState() {
    using sk::ui::refreshCommand;
    const auto& state = sk::app().state();
    for (const auto& [button, command] : {std::pair<Primitives::ButtonBase, Command>{SourceButton(), Command::ChooseSource},
                                          {SkipButton(), Command::SkipCountdown},
                                          {RestartButton(), Command::RestartCountdown},
                                          {CancelButton(), Command::CancelCountdown},
                                          {PauseButton(), Command::TogglePause},
                                          {ResumeButton(), Command::TogglePause},
                                          {CheckButton(), Command::CheckFrame},
                                          {StopButton(), Command::StopRecording},
                                          {RecordButton(), Command::StartRecording},
                                          {ShieldButton(), Command::EditMasks},
                                          {CameraButton(), Command::ShotDefault},
                                          {ExpandButton(), Command::ToggleCompact}})
        refreshCommand(button, command);

    const std::wstring source = state.source ? state.source->title : L"Выбрать источник";
    setText(SourceTitle(), source);
    setGlyph(SourceIcon(), state.source ? state.source->icon : sk::Icon::Monitor);
    const std::wstring sourceName = state.source ? L"Источник: " + source : source;
    sk::ui::describeElement(SourceButton(), sourceName);
    setText(CountName(), state.source ? source : L"");

    setText(RecordText(), state.preparing ? L"Проверяем…" : L"Запись");
    if (state.preparing) sk::ui::describeElement(RecordButton(), L"Проверяем…");
    // Рекордер не создан: кнопка неактивна, а причина уже показана карточкой.
    const bool blocked = state.mode == PanelMode::Ready && !state.preparing &&
                         !sk::app().canExecute(Command::StartRecording);
    if (blocked) sk::ui::describeElement(RecordButton(), kRecordBlocked);
    explain(RecordHost(), blocked ? kRecordBlocked : std::wstring_view{});

    applyAudio(sk::AudioFlow::Input);
    applyAudio(sk::AudioFlow::Output);

    const auto pen = sk::describe(Command::ToggleDrawing, state);
    sk::ui::describeElement(PenButton(), pen.title, sk::ui::hotkeyOf(Command::ToggleDrawing));
    PenButton().IsEnabled(sk::app().canExecute(Command::ToggleDrawing));
    PenButton().IsChecked(state.drawing);

    display(ShieldBadge(), state.maskCount > 0);
    setText(ShieldCount(), std::to_wstring(state.maskCount));
    if (state.maskCount > 0)
        sk::ui::describeElement(ShieldButton(), L"Скрыть участок. Масок: " + std::to_wstring(state.maskCount));

    const std::wstring_view pause = state.attention.empty() ? L"Пауза" : std::wstring_view{state.attention};
    setText(PauseLabel(), pause);
    explain(PauseGroup(), pause);  // в компактном виде подпись скрыта
    applyAttention();
}

void PanelWindow::applyAttention() {
    const auto& state = sk::app().state();
    const bool attention = state.mode == PanelMode::Attention;
    setText(AttentionText(), state.attention);
    explain(AttentionGroup(), state.attention);
    const Command command = attentionCommand();
    // Пока запись ждёт проверки масок, продолжать нечего: её только завершают.
    const std::wstring_view stop = command == Command::EditMasks ? L"Завершить запись" : L"Сохранить уже снятое";
    setText(StopText(), stop);
    if (attention) sk::ui::describeElement(StopButton(), stop, sk::ui::hotkeyOf(Command::StopRecording));

    std::wstring_view title = L"Продолжить";
    sk::Icon icon = sk::Icon::Resume;
    if (command == Command::EditMasks) {
        title = L"Проверить маски";
        icon = sk::Icon::Shield;
    } else if (command == Command::RestoreSource) {
        const auto info = sk::describe(command, state);
        title = info.title;
        icon = info.icon;
    }
    setGlyph(PrimaryIcon(), icon);
    setText(PrimaryText(), title);
    sk::ui::describeElement(PrimaryButton(), title);
    PrimaryButton().IsEnabled(sk::app().canExecute(command));
}

void PanelWindow::applyAudio(sk::AudioFlow flow) {
    const bool input = flow == sk::AudioFlow::Input;
    const auto& state = sk::app().state();
    const Command command = input ? Command::ToggleMicrophone : Command::ToggleSpeaker;
    const Button button = input ? MicButton() : SpeakerButton();
    const auto info = sk::describe(command, state);
    setGlyph(input ? MicIcon() : SpeakerIcon(), info.icon);
    const bool failed = input ? state.recorder.microphoneFailed : state.recorder.speakerFailed;
    display(input ? MicWarn() : SpeakerWarn(), failed);
    std::wstring name(info.title);
    if (failed) name = (input ? L"Микрофон не отвечает. " : L"Звук компьютера не отвечает. ") + name;
    sk::ui::describeElement(button, name, sk::ui::hotkeyOf(command));
    button.IsEnabled(sk::app().canExecute(command));
}

void PanelWindow::applyLive() {
    const auto& state = sk::app().state();
    const auto& recorder = state.recorder;
    const std::wstring time = sk::durationText(recorder.duration);
    setText(TimerText(), time);
    setText(PauseTimer(), time);
    setText(CountDigit(), recorder.countdownLeft > 0 ? std::to_wstring(recorder.countdownLeft) : L"…");
    applyMeter(sk::AudioFlow::Input);
    applyMeter(sk::AudioFlow::Output);
    if (state.mode != PanelMode::Saving) return;
    const double progress = std::clamp(static_cast<double>(recorder.savingProgress), 0.0, 1.0);
    const bool known = progress > 0;
    display(SavingBar(), known || !state.reducedMotion);
    SavingBar().IsIndeterminate(!known && !state.reducedMotion);
    SavingBar().Value(progress * 100);
}

void PanelWindow::applyMeter(sk::AudioFlow flow) {
    const bool input = flow == sk::AudioFlow::Input;
    const auto& state = sk::app().state();
    // На паузе уровень не измеряется: пустая шкала читалась бы как тишина.
    const bool shown = state.mode == PanelMode::Recording && (input ? state.microphone : state.speaker);
    display(input ? MicMeter() : SpeakerMeter(), shown);
    // Шкала занимает низ кнопки. Без неё значок стоит вровень с остальными.
    (input ? MicIcon() : SpeakerIcon()).VerticalAlignment(shown ? VerticalAlignment::Top : VerticalAlignment::Center);
    if (!shown) return;
    const sk::AudioLevel level = input ? state.recorder.microphoneLevel : state.recorder.speakerLevel;
    // Шкала в децибелах от -60: в линейной тихая речь почти не видна.
    const double db = 20 * std::log10(std::max(static_cast<double>(level.rms), 0.001));
    const Border bar = input ? MicLevel() : SpeakerLevel();
    bar.Width(kMeterWidth * std::clamp((db + 60) / 60, 0.0, 1.0));
    const bool peak = level.clipped || level.peak > 0.95f;
    bar.Background(sk::ui::brush(Root(), peak ? L"SkMeterPeakBrush" : L"SkMeterFillBrush"));
    // Перегрузка видна и без цвета: полоса становится выше.
    (input ? MicMeter() : SpeakerMeter()).Height(peak ? 5 : 3);
}

// Сокращаются только названия окон и устройств: их длина любая, целиком они есть в подсказке и для Диктора. Готовые
// надписи программы видны полностью; предел у них появляется, лишь когда панель иначе не поместится на экране.
void PanelWindow::limitTexts(int overflow, double textScale) {
    const double scale = overflow < 2 ? textScale : 1;
    const bool tight = overflow > 1;
    SourceTitle().MaxWidth(sk::app().state().source || tight ? kNameWidth * scale : INFINITY);
    CountName().MaxWidth(kCountNameWidth * scale);
    PauseLabel().MaxWidth(tight ? kNameWidth : INFINITY);
    AttentionText().MaxWidth(kAttentionWidth * scale);
}

void PanelWindow::arrange(int overflow, double textScale) {
    overflow_ = overflow;
    limitTexts(overflow, textScale);
    const auto& state = sk::app().state();
    const bool compact = state.compact, full = !compact;
    const bool ready = state.mode == PanelMode::Ready, count = state.mode == PanelMode::Countdown;
    const bool recording = state.mode == PanelMode::Recording, paused = state.mode == PanelMode::Paused;
    const bool attention = state.mode == PanelMode::Attention, saving = state.mode == PanelMode::Saving;
    const bool session = recording || paused;
    const Command primary = attentionCommand();
    const sk::PauseReason pause = state.recorder.pause;
    const bool interrupted = paused && pause != sk::PauseReason::None && pause != sk::PauseReason::Manual &&
                             pause != sk::PauseReason::MaskEdit;

    display(SourceButton(), ready && full);
    display(CountGroup(), count);
    display(CountName(), full);
    display(LiveGroup(), recording);
    display(PauseGroup(), paused);
    display(PauseLabel(), full);
    display(AttentionGroup(), attention);
    display(AttentionText(), full);
    display(SavingGroup(), saving);
    display(SkipButton(), count && full);
    display(RestartButton(), count && full);
    display(CancelButton(), count);
    // Маски проверяют и тогда, когда редактор пока открыть нельзя: кнопка на месте, но неактивна.
    display(PrimaryButton(), attention && (primary == Command::EditMasks || sk::app().canExecute(primary)));
    display(PauseButton(), recording);
    display(ResumeButton(), paused);
    display(ResumeText(), full);
    display(CheckButton(), (attention || interrupted) && sk::app().canExecute(Command::CheckFrame));
    display(StopButton(), recording || paused || attention);
    display(StopText(), attention && full && overflow < 1);

    const bool audio = (ready && full) || session || (attention && full && overflow < 2);
    display(MicButton(), audio);
    display(SpeakerButton(), audio);
    display(RecordHost(), ready);
    const bool pen = session && full && overflow < 1;
    // Без пера щит остаётся там, где по счётчику видно, что участки скрыты: в «Готово» и в компактном виде.
    const bool counted = state.maskCount > 0 && (ready || (compact && (session || attention)));
    const bool shield = overflow < 1 && (pen || counted);
    display(PenButton(), pen);
    display(ShieldButton(), shield);
    const bool camera = (ready || (session && full)) && overflow < 2;
    display(CameraButton(), camera);
    display(CameraMenuButton(), camera && full);
    display(MoreButton(), full && !saving && !count);
    display(ExpandButton(), compact);

    display(DividerA(), full && audio);
    display(DividerB(), full && (shield || camera));
    display(DividerC(), full && shield && camera);
    Card().MinWidth(compact ? 240 : 0);
}

void PanelWindow::focusMain() {
    const auto& state = sk::app().state();
    Control target = Grip();
    switch (state.mode) {
    case PanelMode::Ready: target = state.compact ? Control(RecordButton()) : Control(SourceButton()); break;
    case PanelMode::Countdown: target = CancelButton(); break;  // повторный Enter не должен начать запись раньше срока
    case PanelMode::Recording: target = PauseButton(); break;
    case PanelMode::Paused: target = ResumeButton(); break;
    case PanelMode::Attention:
        target = PrimaryButton().Visibility() == Visibility::Visible ? Control(PrimaryButton()) : Control(StopButton());
        break;
    case PanelMode::Saving: break;
    }
    if (!target.IsEnabled()) target = Grip();
    target.Focus(FocusState::Programmatic);
}

void PanelWindow::focusCompact() {
    const Control target = sk::app().state().compact ? Control(ExpandButton()) : Control(MoreButton());
    Card().UpdateLayout();  // кнопку только что показали, без раскладки фокус она не примет
    if (target.Visibility() != Visibility::Visible || !target.Focus(FocusState::Programmatic)) focusMain();
}

}  // namespace winrt::Shtrihkadr::implementation
