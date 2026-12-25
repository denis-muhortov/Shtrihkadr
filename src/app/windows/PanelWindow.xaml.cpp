#include "pch.h"
#include "PanelWindow.xaml.h"
#if __has_include("PanelWindow.g.cpp")
#include "PanelWindow.g.cpp"
#endif

#include <algorithm>
#include <cmath>

#include "../controls/ui_kit.h"
#include "../model/messages.h"

namespace winrt::Shtrihkadr::implementation {
namespace {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using sk::Command;
using sk::PanelMode;

constexpr double kMeterWidth = 20;
// Сколько места отдаётся надписям при обычном размере текста.
constexpr double kNameWidth = 160, kCountNameWidth = 140, kAttentionWidth = 200;
constexpr double kPanelHeight = 60, kPanelRadius = 18;
// Язычок: короткая сторона, наименьшая длина и скругление со стороны экрана.
constexpr double kTabThickness = 28, kTabLength = 64, kTabRadius = 12;
constexpr std::wstring_view kRecordBlocked = L"Запись недоступна. Подробности в сообщении у панели";

// Появившееся проступает плавно, исчезнувшее освобождает место сразу.
void display(UIElement const& element, bool visible) {
    const auto wanted = visible ? Visibility::Visible : Visibility::Collapsed;
    if (element.Visibility() == wanted) return;
    element.Visibility(wanted);
    if (visible) sk::ui::fadeIn(element);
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

// Раскрытое исчезает ещё при нажатии на панель, поэтому запоминается, что было раскрыто в этот момент.
void PanelWindow::watchPress(Button const& button) {
    const Input::PointerEventHandler press{[this](auto&&, auto&&) { pressed_ = sk::app().state().popup; }};
    // Щелчка может и не быть: указатель увели с кнопки. Отложенно, потому что сам щелчок приходит рядом с отпусканием.
    const Input::PointerEventHandler release{[weak = get_weak()](auto&&, auto&&) {
        sk::app().post([weak] {
            if (const auto self = weak.get()) self->pressed_ = sk::PanelPopup::None;
        });
    }};
    button.AddHandler(UIElement::PointerPressedEvent(), box_value(press), true);
    button.AddHandler(UIElement::PointerReleasedEvent(), box_value(release), true);
    button.AddHandler(UIElement::PointerCaptureLostEvent(), box_value(release), true);
}

// Повторное нажатие той же кнопки закрывает раскрытое. У клавиатуры и UI Automation нажатия указателя нет,
// и решает текущее состояние.
bool PanelWindow::closeOpened(sk::PanelPopup popup) {
    const auto before = std::exchange(pressed_, sk::PanelPopup::None);
    if (before != popup && sk::app().state().popup != popup) return false;
    sk::app().windows().closePopups();
    return true;
}

void PanelWindow::wirePopup(Button const& button, sk::PanelPopup popup, std::function<void()> open) {
    watchPress(button);
    button.Click([this, popup, open = std::move(open)](auto&&, auto&&) {
        if (!closeOpened(popup)) open();
    });
}

void PanelWindow::wire(HWND owner, sk::PanelMenus& menus) {
    using sk::ui::bindCommand;
    menus_ = &menus;
    identify(SourceButton(), L"Source");
    wirePopup(SourceButton(), sk::PanelPopup::Sources, [] { sk::app().execute(Command::ChooseSource); });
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
    bindCommand(CollapseButton(), Command::ToggleCompact, L"Collapse");
    identify(TabButton(), L"Expand");  // щелчок — в panel_view.cpp: язычок ещё и переносят
    // Переключатель меняет отметку сам, а рисование может и не начаться: показываем фактическое состояние.
    PenButton().Click([this](auto&&, auto&&) { PenButton().IsChecked(sk::app().state().drawing); });
    PrimaryButton().Click([](auto&&, auto&&) { sk::app().execute(attentionCommand()); });

    identify(CameraMenuButton(), L"CameraModes");
    sk::ui::describeElement(CameraMenuButton(), L"Режимы снимка");
    wirePopup(CameraMenuButton(), sk::PanelPopup::Camera, [this, owner] { menus_->showCamera(CameraMenuButton(), owner); });
    identify(MoreButton(), L"More");
    sk::ui::describeElement(MoreButton(), L"Дополнительные действия");
    wirePopup(MoreButton(), sk::PanelPopup::More, [this, owner] { menus_->showMore(MoreButton(), owner, overflow_); });

    const auto audioMenu = [this, owner](Button const& button, sk::AudioFlow flow) {
        watchPress(button);
        button.ContextRequested([this, owner, flow](UIElement const& sender, Input::ContextRequestedEventArgs const& args) {
            args.Handled(true);
            const auto popup = flow == sk::AudioFlow::Input ? sk::PanelPopup::Microphone : sk::PanelPopup::Speaker;
            if (!closeOpened(popup)) menus_->showAudio(sender.as<FrameworkElement>(), owner, flow);
        });
    };
    audioMenu(MicButton(), sk::AudioFlow::Input);
    audioMenu(SpeakerButton(), sk::AudioFlow::Output);
    // Щелчок по панели закрывает раскрытое и сразу действует. Обработчик кнопки успевает раньше и запоминает pressed_.
    Card().AddHandler(UIElement::PointerPressedEvent(), box_value(Input::PointerEventHandler{[](auto&&, auto&&) {
        if (sk::app().state().popup != sk::PanelPopup::None) sk::app().windows().closePopups();
    }}), true);
}

bool PanelWindow::apply(sk::AppChange change) {
    if (has(change, sk::AppChange::Popup)) applyPopup();
    if (change == sk::AppChange::Popup) return false;
    if (change != sk::AppChange::Tick) applyState();
    applyLive();
    if (change != sk::AppChange::Tick) applyTab();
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
                                          {CollapseButton(), Command::ToggleCompact}})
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
    explain(PauseGroup(), state.attention);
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
    // Включённый канал виден по мятной подложке, а не только по перечёркнутому значку.
    const bool on = input ? state.microphone : state.speaker;
    (input ? MicOn() : SpeakerOn()).Opacity(on ? 1 : 0);
    (input ? MicIcon() : SpeakerIcon()).Foreground(sk::ui::brush(Root(), on ? L"SkActiveForeBrush" : L"SkTextBrush"));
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
    setText(TabText(), state.mode == PanelMode::Countdown ? std::wstring{CountDigit().Text()} : time);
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
    const bool ready = state.mode == PanelMode::Ready, count = state.mode == PanelMode::Countdown;
    const bool recording = state.mode == PanelMode::Recording, paused = state.mode == PanelMode::Paused;
    const bool attention = state.mode == PanelMode::Attention, saving = state.mode == PanelMode::Saving;
    const bool session = recording || paused;
    const Command primary = attentionCommand();
    const sk::PauseReason pause = state.recorder.pause;
    const bool interrupted = paused && pause != sk::PauseReason::None && pause != sk::PauseReason::Manual &&
                             pause != sk::PauseReason::MaskEdit;

    display(TabButton(), false);
    display(Row(), true);
    Card().MinHeight(kPanelHeight);
    Card().CornerRadius({kPanelRadius, kPanelRadius, kPanelRadius, kPanelRadius});

    display(SourceButton(), ready);
    display(CountGroup(), count);
    display(LiveGroup(), recording);
    display(PauseGroup(), paused);
    display(AttentionGroup(), attention);
    display(SavingGroup(), saving);
    display(SkipButton(), count);
    display(RestartButton(), count);
    display(CancelButton(), count);
    // Маски проверяют и тогда, когда редактор пока открыть нельзя: кнопка на месте, но неактивна.
    display(PrimaryButton(), attention && (primary == Command::EditMasks || sk::app().canExecute(primary)));
    display(PauseButton(), recording);
    display(ResumeButton(), paused);
    display(CheckButton(), (attention || interrupted) && sk::app().canExecute(Command::CheckFrame));
    display(StopButton(), session || attention);
    display(StopText(), attention && overflow < 1);

    const bool audio = ready || session || (attention && overflow < 2);
    display(MicButton(), audio);
    display(SpeakerButton(), audio);
    display(RecordHost(), ready);
    const bool pen = session && overflow < 1;
    // В «Готово» щит появляется вместе с масками: по счётчику видно, что участки скрыты.
    const bool shield = overflow < 1 && (pen || (ready && state.maskCount > 0));
    display(PenButton(), pen);
    display(ShieldButton(), shield);
    const bool camera = (ready || session) && overflow < 2;
    display(CameraButton(), camera);
    display(CameraMenuButton(), camera);
    display(MoreButton(), !saving && !count);

    display(DividerA(), audio);
    display(DividerB(), shield || camera);
    display(DividerC(), shield && camera);
}

void PanelWindow::arrangeTab(sk::DockEdge edge) {
    using sk::DockEdge;
    display(Row(), false);
    display(TabButton(), true);
    const bool side = edge == DockEdge::Left || edge == DockEdge::Right;
    TabRow().Orientation(side ? Orientation::Vertical : Orientation::Horizontal);
    TabButton().MinWidth(side ? kTabThickness : kTabLength);
    TabButton().MinHeight(side ? kTabLength : kTabThickness);
    TabButton().Padding(side ? Thickness{2, 10, 2, 10} : Thickness{10, 2, 10, 2});
    Card().MinHeight(0);
    // К краю экрана язычок прилегает прямой стороной.
    const double r = kTabRadius;
    CornerRadius corners{r, r, r, r};
    if (edge == DockEdge::Top) corners = {0, 0, r, r};
    if (edge == DockEdge::Bottom) corners = {r, r, 0, 0};
    if (edge == DockEdge::Left) corners = {0, r, r, 0};
    if (edge == DockEdge::Right) corners = {r, 0, 0, r};
    Card().CornerRadius(corners);
    TabButton().CornerRadius(corners);
    // Стрелка показывает, куда раскроется панель.
    Media::RotateTransform turn;
    turn.Angle(edge == DockEdge::Bottom ? 180 : edge == DockEdge::Left ? -90 : edge == DockEdge::Right ? 90 : 0);
    TabArrow().RenderTransformOrigin({0.5f, 0.5f});
    TabArrow().RenderTransform(turn);
}

void PanelWindow::applyTab() {
    const auto& state = sk::app().state();
    std::wstring name;
    sk::Icon icon = sk::Icon::Video;
    switch (state.mode) {
    case PanelMode::Ready: break;
    case PanelMode::Countdown: icon = sk::Icon::Countdown; name = L"Отсчёт. "; break;
    case PanelMode::Recording: name = L"Идёт запись. "; break;
    case PanelMode::Paused: icon = sk::Icon::Pause; name = L"Запись на паузе. "; break;
    case PanelMode::Attention: icon = sk::Icon::Warning; name = state.attention + L". "; break;
    case PanelMode::Saving: icon = sk::Icon::Save; name = L"Сохраняем запись. "; break;
    }
    const bool recording = state.mode == PanelMode::Recording;
    const bool amber = state.mode == PanelMode::Paused || state.mode == PanelMode::Attention;
    display(TabDot(), recording);
    display(TabIcon(), !recording);
    display(TabText(), state.mode != PanelMode::Ready && state.mode != PanelMode::Saving);
    setGlyph(TabIcon(), icon);
    const auto fore = sk::ui::brush(Root(), amber ? L"SkPauseForeBrush" : L"SkTextBrush");
    TabIcon().Foreground(fore);
    TabText().Foreground(fore);
    TabButton().Background(amber ? sk::ui::brush(Root(), L"SkPauseBackBrush") : Media::SolidColorBrush(Windows::UI::Color{0, 0, 0, 0}));
    sk::ui::describeElement(TabButton(), name + L"Развернуть панель", sk::ui::hotkeyOf(Command::ToggleCompact));
}

void PanelWindow::applyPopup() {
    const auto now = sk::app().state().popup;
    const auto before = std::exchange(popup_, now);
    if (before == now) return;
    const auto turn = [before, now](Shtrihkadr::SkIcon const& arrow, sk::PanelPopup popup) {
        if (before == popup || now == popup) sk::ui::turnTo(arrow, now == popup ? 180 : 0);
    };
    turn(SourceArrow(), sk::PanelPopup::Sources);
    turn(CameraArrow(), sk::PanelPopup::Camera);
}

void PanelWindow::focusMain() {
    const auto& state = sk::app().state();
    if (state.compact) {
        TabButton().Focus(FocusState::Programmatic);
        return;
    }
    Control target = Grip();
    switch (state.mode) {
    case PanelMode::Ready: target = SourceButton(); break;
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

void PanelWindow::focusFold() {
    const Control target = sk::app().state().compact ? Control(TabButton()) : Control(CollapseButton());
    Card().UpdateLayout();  // кнопку только что показали, без раскладки фокус она не примет
    if (target.Visibility() != Visibility::Visible || !target.Focus(FocusState::Programmatic)) focusMain();
}

}  // namespace winrt::Shtrihkadr::implementation
