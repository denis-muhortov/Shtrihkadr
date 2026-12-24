#pragma once
// Запись готовых фрагментов на диск в своём потоке. Закрытие MP4 состоит из десятков переходов между потоками
// Media Foundation и на занятом процессоре длится секунды: в потоке кодирования за это время терялись кадры и звук.
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "mf_util.h"
#include "segments.h"

namespace sk {

struct SegmentJob {
    SegmentInfo info;  // bytes станет известен после записи
    VideoFormat format;
    std::vector<VideoPacket> video;
    std::vector<AudioPacket> sound;
    std::uint64_t bytes = 0;  // сколько пакеты занимают в памяти
};

class SegmentSaver {
public:
    // Ждут записи, не считая той, что идёт. Больше копить нельзя: после сбоя всё незаписанное пропадёт.
    static constexpr std::size_t kMaxWaiting = 3;

    SegmentSaver(std::filesystem::path folder, RecoveryManifest manifest, AudioFormat audio);
    ~SegmentSaver();  // без finish() ещё не начатые фрагменты не пишутся
    SegmentSaver(const SegmentSaver&) = delete;
    SegmentSaver& operator=(const SegmentSaver&) = delete;

    Error start();
    // Возвращается сразу, пока очередь не полна. Ошибка прежней записи видна здесь и в error().
    Error push(SegmentJob job);
    Error finish();  // дописать очередь и остановить поток
    Error error() const;
    std::uint64_t bytes() const;  // записанные и ждущие записи
    RecoveryManifest manifest() const;

private:
    void run();
    Error save(SegmentJob& job);

    const MfPriority priority_;
    const std::filesystem::path folder_;
    const AudioFormat audio_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::unique_ptr<SegmentJob>> waiting_;
    RecoveryManifest manifest_;
    std::uint64_t saved_ = 0;
    std::uint64_t pending_ = 0;
    Error error_;
    bool closing_ = false;    // новых фрагментов не будет
    bool abandoned_ = false;  // и ждущие не нужны
    std::thread thread_;
};

}  // namespace sk
