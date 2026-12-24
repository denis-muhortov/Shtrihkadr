#include "pch.h"
#include "history_thumbs.h"

#include <algorithm>

#include "../../core/base/text.h"
#include "../../core/base/time.h"
#include "../../engine/encode/media_reader.h"
#include "../../engine/shot/image_file.h"
#include "../controls/ui_kit.h"
#include "../model/app_controller.h"

namespace sk::recent {
namespace {

constexpr int kSide = 256;  // карточка 96 логических точек при масштабе 200 %

// Среднее по клетке, в фоне: кадр 4K незачем держать и уменьшать в потоке интерфейса.
Image shrink(const Image& source) {
    const int longest = std::max(source.size.w, source.size.h);
    const int step = std::max(1, longest / kSide);
    Image out(SizeI{std::max(1, source.size.w / step), std::max(1, source.size.h / step)});
    const int cellW = std::min(step, source.size.w), cellH = std::min(step, source.size.h);
    const auto count = static_cast<unsigned>(cellW * cellH);
    for (int y = 0; y < out.size.h; ++y) {
        std::uint8_t* pixel = out.row(y);
        for (int x = 0; x < out.size.w; ++x, pixel += 4) {
            unsigned sum[3]{};
            for (int dy = 0; dy < cellH; ++dy) {
                const std::uint8_t* in = source.row(y * step + dy) + static_cast<std::size_t>(x * step) * 4;
                for (int dx = 0; dx < cellW; ++dx, in += 4)
                    for (int c = 0; c < 3; ++c) sum[c] += in[c];
            }
            for (int c = 0; c < 3; ++c) pixel[c] = static_cast<std::uint8_t>(sum[c] / count);
            pixel[3] = 255;
        }
    }
    return out;
}

// Фоновый поток.
Image load(const HistoryItem& item) {
    const auto file = pathFromUtf8(item.path);
    Result<Image> frame = item.kind == MediaKind::Video
                              // Первая секунда ролика; у короткого — его середина.
                              ? readFrameAt(file, std::min<Ticks>(item.durationMs / 2, 1000) * kTicksPerMs)
                              : loadImage(file);
    if (!frame || frame->empty()) return {};
    return shrink(*frame);
}

}  // namespace

void Thumbnails::request(const HistoryItem& item, Done done) {
    if (const auto found = cache_.find(item.path); found != cache_.end()) {
        done(found->second);
        return;
    }
    queue_.push_back({item, std::move(done)});
    next();
}

void Thumbnails::keep(const std::vector<HistoryItem>& items) {
    std::erase_if(cache_, [&](const auto& entry) {
        return std::none_of(items.begin(), items.end(), [&](const HistoryItem& i) { return i.path == entry.first; });
    });
}

void Thumbnails::clear() {
    ++generation_;
    queue_.clear();
    cache_.clear();
}

void Thumbnails::next() {
    if (busy_) return;
    // Тот же файл мог встать в очередь повторно, пока карточки перестраивались.
    while (!queue_.empty()) {
        const auto found = cache_.find(queue_.front().item.path);
        if (found == cache_.end()) break;
        queue_.front().done(found->second);
        queue_.pop_front();
    }
    if (queue_.empty()) return;
    busy_ = true;
    Job job = std::move(queue_.front());
    queue_.pop_front();
    const auto image = std::make_shared<Image>();
    app().backgroundFiles([image, item = job.item] { *image = load(item); },
                          [weak = weak_from_this(), image, job, generation = generation_] {
                              const auto self = weak.lock();
                              if (!self) return;
                              self->busy_ = false;
                              if (generation == self->generation_) {
                                  const Picture picture = ui::toBitmap(*image);
                                  self->cache_.insert_or_assign(job.item.path, picture);
                                  job.done(picture);
                              }
                              self->next();
                          });
}

}  // namespace sk::recent
