#pragma once
// Где теряются кадры и сколько занимает каждый шаг: сводка для журнала диагностики.
#include <atomic>
#include <cstdint>
#include <string>

#include "../../core/base/time.h"

namespace sk::record {

enum class SkipCause {
    Late,  // поток видео не успел собрать предыдущий кадр
    Busy,  // кодировщик не освободил место в очереди
};

// Пишут потоки видео и кодирования, читает и обнуляет control.
class PipeMeter {
public:
    void skipped(std::int64_t frames, SkipCause cause) { (cause == SkipCause::Late ? late_ : busy_) += frames; }
    void composed(Ticks spent) { compose_.add(spent); }
    void encoded(Ticks spent) { encode_.add(spent); }

    // «late=40 busy=7 compose=45 encode=20»: кадры и средние миллисекунды с прошлого вызова.
    std::string take() {
        return "late=" + std::to_string(late_.exchange(0)) + " busy=" + std::to_string(busy_.exchange(0)) +
               " compose=" + std::to_string(compose_.take()) + " encode=" + std::to_string(encode_.take());
    }

private:
    class Step {
    public:
        void add(Ticks spent) {
            total_ += spent;
            ++count_;
        }
        std::int64_t take() {
            const std::int64_t count = count_.exchange(0);
            const Ticks total = total_.exchange(0);
            return count > 0 ? total / count / kTicksPerMs : 0;
        }

    private:
        std::atomic<Ticks> total_{0};
        std::atomic<std::int64_t> count_{0};
    };

    std::atomic<std::int64_t> late_{0};
    std::atomic<std::int64_t> busy_{0};
    Step compose_;
    Step encode_;
};

}  // namespace sk::record
