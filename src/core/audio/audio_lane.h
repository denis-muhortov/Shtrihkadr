#pragma once
#include <cstdint>
#include <mutex>
#include <vector>

#include "../session/timeline.h"

namespace sk {

struct AudioLevel {
    float rms = 0;    // 0..1
    float peak = 0;
    bool clipped = false;
};

// Один источник звука на шкале ролика. Поток устройства кладёт блоки, поток сведения читает.
// Стерео float 48 кГц. Все методы потокобезопасны.
class AudioLane {
public:
    // Расхождение, до которого блок приклеивается к предыдущему без разрыва.
    static constexpr std::int64_t kGlueSamples = 960;      // 20 мс
    static constexpr std::int64_t kFadeSamples = 240;      // 5 мс, против щелчков на границах
    static constexpr std::int64_t kCapacitySamples = 48'000 * 10;  // запас на задержку сведения

    // Копия шкалы на момент события; вызывать при старте, паузе и продолжении.
    void setTimeline(const Timeline& timeline);

    // Включение и выключение с момента at. Звук, снятый после выключения, не попадает в ролик,
    // даже если его буфер пришёл позже команды.
    void setEnabled(bool enabled, Ticks at);
    void setGain(float gain);  // 0..2

    // captureTime — время первого сэмпла блока. Части блока внутри паузы отбрасываются.
    void push(const float* stereo, std::size_t frames, Ticks captureTime);

    // Прибавить звук участка [start, start+frames) к out. Чего нет — тишина. Прочитанное забывается.
    void mixInto(std::int64_t start, float* out, std::size_t frames);

    // Уровень последних ~50 мс после громкости. Тишина при выключении и если блоков нет дольше 300 мс:
    // на паузе и после потери устройства индикатор не должен застыть на последнем звуке.
    AudioLevel level(Ticks now) const;
    // Канал включён, и после включения приходят блоки (в том числе тихие): последний — не старше 500 мс.
    bool receiving(Ticks now) const;
    // Для журнала: ждать первый блок заново открытого устройства и время его начала; 0 — блока ещё не было.
    void awaitBlock();
    Ticks firstBlock() const;
    std::int64_t droppedSamples() const;

private:
    struct Gate { Ticks at; bool on; };
    bool enabledAt(Ticks t) const;
    void place(std::int64_t mediaSample, const float* stereo, std::size_t frames);

    // Непрерывный кусок блока: весь внутри одного участка шкалы и одного включения канала.
    struct Segment {
        std::size_t span = 0;       // номер участка шкалы
        std::size_t gate = 0;       // сколько переключений канала было до куска
        std::int64_t media = 0;     // положение первого сэмпла по метке устройства
        std::int64_t limit = 0;     // граница паузы или выключения, дальше писать нельзя
    };
    struct MeterChunk { double squares = 0; float peak = 0; std::size_t samples = 0; };

    void append(const Segment& segment, const float* stereo, std::size_t frames);
    void meter(const float* stereo, std::size_t frames);
    void cut(std::int64_t mediaSample);  // убрать уже размещённое начиная с этой точки
    void reset();
    void clearRange(std::int64_t from, std::int64_t to);
    std::int64_t mediaSampleOf(Ticks clock) const;  // внутри паузы — точка склейки
    std::int64_t openedAt(const Segment& segment) const;  // граница, с которой кусок имел право звучать
    float fadeAt(std::int64_t sample, const std::vector<std::int64_t>& fadeOut,
                 const std::vector<std::int64_t>& fadeIn) const;

    mutable std::mutex mutex_;
    Timeline timeline_;
    std::vector<Gate> gates_;
    std::vector<float> ring_;           // kCapacitySamples * 2
    std::int64_t readPos_ = 0;          // первый ещё не прочитанный сэмпл
    std::int64_t writePos_ = 0;         // конец последнего размещённого блока
    float gain_ = 1.0f;
    AudioLevel level_{};
    Ticks heardUntil_ = 0;              // конец последнего полученного блока
    Ticks first_ = 0;                   // начало первого блока после awaitBlock
    std::int64_t dropped_ = 0;
    std::size_t lastSpan_ = 0, lastGate_ = 0;  // чьё продолжение можно приклеить
    std::vector<std::int64_t> entrances_;      // где звук начался позже включения или продолжения: нужно нарастание
    bool gluable_ = false;
    double error_ = 0;                 // сглаженное расхождение метки и склейки, сэмплы
    std::vector<float> scratch_;       // кусок после громкости и подгонки длины
    std::vector<MeterChunk> meter_;    // порции по 10 мс для индикатора
};

// Мягкий ограничитель для суммы каналов: ниже порога сигнал не меняется, выше плавно сжимается,
// результат всегда в [-1, 1].
void softLimit(float* stereo, std::size_t frames);
void toPcm16(const float* in, std::int16_t* out, std::size_t samples);

}  // namespace sk
