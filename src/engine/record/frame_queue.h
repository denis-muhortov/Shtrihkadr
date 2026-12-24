#pragma once
// Ограниченная очередь готовых кадров между потоком композитора и потоком кодировщика.
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "../../core/video/image.h"

namespace sk::record {

class FrameQueue {
public:
    // Вместе с кадром у композитора и кадром у кодировщика: больше память не растёт. Запас нужен на
    // время записи фрагмента на диск: раз в 5 с поток кодировщика занят ею и кадры не разбирает.
    static constexpr int kCapacity = 8;
    static constexpr int kLargeCapacity = 4;                    // для кадров крупнее 4K
    static constexpr std::int64_t kLargeFrame = 3840LL * 2160;  // пикселей

    static constexpr int capacity(SizeI size) {
        return static_cast<std::int64_t>(size.w) * size.h > kLargeFrame ? kLargeCapacity : kCapacity;
    }

    struct Item {
        Image image;
        std::int64_t number = 0;
    };

    // Свободный буфер; nullopt — кодировщик не успевает, кадр надо пропустить.
    std::optional<Image> acquire(SizeI size) {
        {
            const std::lock_guard lock(mutex_);
            if (inFlight_ >= capacity(size)) return std::nullopt;
            ++inFlight_;
            if (!free_.empty()) {
                Image image = std::move(free_.back());
                free_.pop_back();
                if (image.size == size) return image;
            }
        }
        return Image(size);
    }

    void push(Image image, std::int64_t number) {
        {
            const std::lock_guard lock(mutex_);
            ready_.push_back({std::move(image), number});
        }
        arrived_.notify_one();
    }

    // Вернуть буфер после кодирования или отказа от кадра.
    void release(Image image) {
        const std::lock_guard lock(mutex_);
        --inFlight_;
        free_.push_back(std::move(image));
    }

    std::optional<Item> pop(std::chrono::milliseconds wait) {
        std::unique_lock lock(mutex_);
        if (ready_.empty() && wait.count() > 0) {
            arrived_.wait_for(lock, wait, [this] { return !ready_.empty() || woken_; });
        }
        woken_ = false;
        if (ready_.empty()) return std::nullopt;
        Item item = std::move(ready_.front());
        ready_.pop_front();
        return item;
    }

    void wake() {
        {
            const std::lock_guard lock(mutex_);
            woken_ = true;
        }
        arrived_.notify_one();
    }

private:
    std::mutex mutex_;
    std::condition_variable arrived_;
    std::deque<Item> ready_;
    std::vector<Image> free_;
    int inFlight_ = 0;
    bool woken_ = false;
};

}  // namespace sk::record
