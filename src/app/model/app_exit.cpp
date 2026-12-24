#include "app_core.h"

#undef GetCurrentTime  // макрос winbase.h мешает Storyboard::GetCurrentTime
#include <winrt/Microsoft.UI.Xaml.h>

#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "messages.h"

// Завершение программы. Ничего несохранённого не пропадает без вопроса.
namespace sk {

std::size_t AppCore::heldShots() const {
    return reviews_.size() + unsaved_.size() + (windows_ ? windows_->unsavedShots() : 0);
}

void AppCore::requestExit() {
    if (!active()) {
        leave();
        return;
    }
    if (state_.mode == PanelMode::Countdown) {
        quitting_ = true;
        recorder_->cancel();
        return;
    }
    if (state_.mode == PanelMode::Saving) {
        quitting_ = true;  // выйти сразу после сохранения
        return;
    }
    execute(Command::ShowPanel);
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "exit";
    card.title = L"Идёт запись";
    card.text = L"Сначала сохраним ролик, затем программа закроется.";
    card.actions.push_back({L"Остановить и сохранить", Icon::Stop, [this] {
                                quitting_ = true;
                                recorder_->stop(StopReason::AppExit);
                            }, true});
    card.actions.push_back({L"Отмена", Icon::Close, {}});
    windows_->showCard(std::move(card));
}

// Записи уже нет. Осталось дождаться файлов и спросить о снимках, которые есть только в памяти.
void AppCore::leave() {
    quitting_ = false;
    if (saving_ == 0 && recovering_ == 0 && heldShots() == 0) {
        quit();
        return;
    }
    execute(Command::ShowPanel);
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "exit";
    if (saving_ > 0 || recovering_ > 0) {
        exitWhenDone_ = true;
        card.title = recovering_ > 0 ? L"Ролик ещё собирается" : L"Снимок ещё сохраняется";
        card.text = L"Программа закроется, как только закончит.";
        card.actions.push_back({L"Не выходить", Icon::Close, [this] { exitWhenDone_ = false; }, true});
        // Крестик означает то же, что «Не выходить», поэтому ответ только кнопкой.
        card.holds = true;
    } else {
        card.title = L"Есть несохранённые снимки";
        card.text = L"Они хранятся только в памяти и при выходе пропадут.";
        card.actions.push_back({L"Вернуться к снимкам", Icon::FileImage, [this] {
                                    windows_->raiseShotEditors();
                                    if (windows_->unsavedShots() == 0) openReview();
                                }, true});
        card.actions.push_back({L"Выйти без сохранения", Icon::Exit, [this] { quit(); }});
    }
    windows_->showCard(std::move(card));
}

void AppCore::workDone() {
    if (!exitWhenDone_ || saving_ > 0 || recovering_ > 0) return;
    exitWhenDone_ = false;
    windows_->closeCard("exit");
    if (!active()) leave();
}

void AppCore::endSession() {
    if (active()) {
        recorder_->stop(StopReason::AppExit);
        recorder_->waitFinished();
        // Очередь интерфейса до конца сеанса уже не выполнится: результат забирается напрямую.
        std::shared_ptr<RecordResult> result;
        {
            const std::lock_guard lock(finishedMutex_);
            result = std::exchange(finished_, nullptr);
        }
        if (result && !result->error) rememberVideo(*result);
    }
    flush();
}

void AppCore::quit() {
    // Команда могла прийти из обработчика объекта, который сейчас будет уничтожен.
    post([this] {
        journal("app.exit");
        flush();
        stopped_ = true;
        tick_.Stop();
        saveTimer_.Stop();
        if (restoreTimer_) restoreTimer_.Stop();
        listeners_.clear();
        hotkeys_.reset();
        tray_.reset();
        windows_->hidePanel();  // дальше ожидание потоков: видимая панель уже не отвечала бы
        // Потоки завершаются первыми: их задачи обращаются к рекордеру и сервису снимков.
        recoverWork_.reset();
        viewWork_.reset();
        fileWork_.reset();
        longWork_.reset();
        shotWork_.reset();
        diskWork_.reset();
        shotsReady_ = nullptr;
        shots_.reset();
        ink_.reset();
        windows_.reset();
        recorder_.reset();
        recordingFlag_.set(false);
        events_.reset();
        winrt::Microsoft::UI::Xaml::Application::Current().Exit();
    });
}

}  // namespace sk
