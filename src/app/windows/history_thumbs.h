#pragma once
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../../core/files/history.h"

namespace sk::recent {

// Миниатюры из готовых файлов: по одной в фоне, кэш в памяти только пока окно открыто.
class Thumbnails : public std::enable_shared_from_this<Thumbnails> {
public:
    using Picture = winrt::Microsoft::UI::Xaml::Media::ImageSource;
    using Done = std::function<void(Picture const&)>;  // пустая картинка — файл не прочитан

    void request(const HistoryItem& item, Done done);
    void keep(const std::vector<HistoryItem>& items);  // картинки остальных файлов освобождаются
    void clear();  // очередь и кэш пусты, результат прежней работы отбрасывается

private:
    struct Job {
        HistoryItem item;
        Done done;
    };
    void next();

    std::deque<Job> queue_;
    std::map<std::string, Picture> cache_;
    bool busy_ = false;
    int generation_ = 0;
};

}  // namespace sk::recent
