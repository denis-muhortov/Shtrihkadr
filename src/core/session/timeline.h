#pragma once
#include <optional>
#include <string>
#include <vector>

#include "../base/time.h"

namespace sk {

// Соответствие монотонных часов и шкалы ролика. Интервалы паузы из ролика вырезаны.
// Не потокобезопасен: владелец защищает его своим мьютексом либо раздаёт копии.
class Timeline {
public:
    void start(Ticks now);   // первый принятый кадр
    void pause(Ticks now);   // повторный вызов игнорируется
    void resume(Ticks now);
    void stop(Ticks now);

    bool started() const { return !spans_.empty(); }
    bool running() const { return started() && !spans_.back().closed; }

    // Время ролика для метки часов. nullopt до старта, внутри паузы и после остановки:
    // такие кадры и аудиобуферы отбрасываются, даже если пришли с опозданием.
    std::optional<Ticks> toMedia(Ticks clock) const;

    // Длительность на момент now: на паузе неподвижна.
    Ticks duration(Ticks now) const;

    struct Span {
        Ticks clockBegin = 0;
        Ticks clockEnd = 0;    // действительно при closed
        Ticks mediaBegin = 0;
        bool closed = false;
    };
    const std::vector<Span>& spans() const { return spans_; }

private:
    std::vector<Span> spans_;
    bool stopped_ = false;  // после stop() продолжить ролик нельзя
};

// Равномерная выдача кадров. Номер кадра растёт на 1, пропущенные из-за нагрузки считаются.
class FramePacer {
public:
    explicit FramePacer(int fps) : fps_(fps) {}

    struct Due {
        std::int64_t frame = 0;    // номер кадра для кодирования
        std::int64_t skipped = 0;  // сколько номеров пропущено перед ним
    };
    // Кадр, который пора выдать к моменту media; nullopt, если рано.
    std::optional<Due> poll(Ticks media);
    Ticks nextDue() const { return frameToTicks(next_, fps_); }
    std::int64_t produced() const { return produced_; }
    std::int64_t skipped() const { return skipped_; }

private:
    int fps_;
    std::int64_t next_ = 0;
    std::int64_t produced_ = 0;
    std::int64_t skipped_ = 0;
};

// «мм:сс», после часа «ч:мм:сс».
std::string formatDuration(Ticks duration);

}  // namespace sk
