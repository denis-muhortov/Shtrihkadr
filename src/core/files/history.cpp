#include "history.h"

#include <algorithm>
#include <limits>

namespace sk {
namespace {

auto findPath(std::vector<HistoryItem>& items, const std::string& path) {
    return std::find_if(items.begin(), items.end(), [&path](const HistoryItem& i) { return i.path == path; });
}

std::int64_t nonNegative(const Json& json) { return std::max<std::int64_t>(0, json.asInt(0)); }

int dimension(const Json& json) {
    return static_cast<int>(std::min<std::int64_t>(nonNegative(json), std::numeric_limits<int>::max()));
}

}  // namespace

void History::add(HistoryItem item) {
    if (item.path.empty()) return;
    remove(item.path);
    items_.insert(items_.begin(), std::move(item));
    if (items_.size() > kLimit) items_.resize(kLimit);
}

bool History::remove(const std::string& path) {
    const auto it = findPath(items_, path);
    if (it == items_.end()) return false;
    items_.erase(it);
    return true;
}

bool History::relocate(const std::string& oldPath, const std::string& newPath) {
    if (newPath.empty() || findPath(items_, oldPath) == items_.end()) return false;
    if (oldPath == newPath) return true;
    remove(newPath);  // прежняя строка с этим путём описывает уже другой файл
    findPath(items_, oldPath)->path = newPath;
    return true;
}

std::vector<HistoryItem> History::list(HistoryFilter filter) const {
    std::vector<HistoryItem> out;
    for (const HistoryItem& item : items_) {
        const bool video = item.kind == MediaKind::Video;
        if (filter == HistoryFilter::All || video == (filter == HistoryFilter::Videos)) out.push_back(item);
    }
    return out;
}

Json History::toJson() const {
    Json rows = Json::array();
    for (const HistoryItem& i : items_) {
        Json row = Json::object();
        row.set("kind", i.kind == MediaKind::Video ? "video" : "shot").set("path", i.path);
        row.set("created", i.createdUnix).set("durationMs", i.durationMs);
        row.set("width", i.width).set("height", i.height).set("bytes", i.bytes);
        rows.push(std::move(row));
    }
    Json json = Json::object();
    json.set("items", std::move(rows));
    return json;
}

History History::fromJson(const Json& json) {
    History history;
    for (const Json& row : json["items"].asArray()) {
        if (history.items_.size() == kLimit) break;
        const std::string kind = row["kind"].asString();
        HistoryItem item;
        item.path = row["path"].asString();
        if ((kind != "video" && kind != "shot") || item.path.empty()) continue;
        if (findPath(history.items_, item.path) != history.items_.end()) continue;
        item.kind = kind == "video" ? MediaKind::Video : MediaKind::Shot;
        item.createdUnix = row["created"].asInt(0);
        item.durationMs = nonNegative(row["durationMs"]);
        item.width = dimension(row["width"]);
        item.height = dimension(row["height"]);
        item.bytes = static_cast<std::uint64_t>(nonNegative(row["bytes"]));
        history.items_.push_back(std::move(item));
    }
    return history;
}

}  // namespace sk
