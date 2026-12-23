#pragma once
#include <optional>
#include <string>
#include <vector>

#include "../base/json.h"
#include "naming.h"

namespace sk {

struct HistoryItem {
    MediaKind kind = MediaKind::Video;
    std::string path;             // UTF-8
    std::int64_t createdUnix = 0;
    std::int64_t durationMs = 0;  // для видео
    int width = 0, height = 0;
    std::uint64_t bytes = 0;
    bool operator==(const HistoryItem&) const = default;
};

enum class HistoryFilter : std::uint8_t { All, Videos, Shots };

// 20 последних результатов, новые первыми. Удаление строки не трогает файл.
class History {
public:
    static constexpr std::size_t kLimit = 20;

    void add(HistoryItem item);  // повтор пути поднимает запись наверх
    bool remove(const std::string& path);
    bool relocate(const std::string& oldPath, const std::string& newPath);
    void clear() { items_.clear(); }
    std::vector<HistoryItem> list(HistoryFilter filter) const;
    std::size_t size() const { return items_.size(); }

    Json toJson() const;
    static History fromJson(const Json& json);  // повреждённые строки пропускаются

private:
    std::vector<HistoryItem> items_;
};

}  // namespace sk
