#include "support.h"

#include <mutex>
#include <system_error>
#include <tuple>
#include <map>

#include "../platform/shell.h"
#include "recorder_hooks.h"

namespace sk::record {

std::optional<std::uint64_t> diskFree(const std::filesystem::path& folder) noexcept {
    try {
        if (const auto& hook = recorderHooks().freeSpace) return hook(folder);
        const auto result = freeSpace(folder);
        if (!result) return std::nullopt;
        return result.value();
    } catch (...) {
        return std::nullopt;
    }
}

std::filesystem::path existingAncestor(const std::filesystem::path& folder) noexcept {
    try {
        std::filesystem::path current = folder;
        std::error_code ec;
        while (!current.empty() && !std::filesystem::exists(current, ec)) {
            const auto parent = current.parent_path();
            if (parent == current) break;
            current = parent;
        }
        return current;
    } catch (...) {
        return folder;
    }
}

EncodeProfile encodeProfile(SizeI frame, const VideoSettings& video) {
    EncodeProfile profile;
    profile.frame = frame;
    profile.fps = video.fps;
    profile.videoBitrate = videoBitrate(frame, video.fps, video.quality);
    return profile;
}

Result<EncoderCheck> cachedEncoderCheck(const EncodeProfile& profile, std::optional<EncoderKind> only) {
    using Key = std::tuple<int, int, int, int, int>;
    static std::mutex mutex;
    static std::map<Key, EncoderCheck> cache;
    const Key key{profile.frame.w, profile.frame.h, profile.fps, profile.videoBitrate,
                  only ? static_cast<int>(*only) : -1};
    {
        const std::lock_guard lock(mutex);
        if (const auto found = cache.find(key); found != cache.end()) return found->second;
    }
    auto checked = checkEncoder(profile, only);
    // Программный кодировщик запоминается, только когда аппаратных больше нет: занятый на минуту вернётся.
    if (checked && checked.value().settled) {
        const std::lock_guard lock(mutex);
        // Аппаратный заработал: профили, для которых он раньше отказал, проверяются заново.
        if (checked.value().kind == EncoderKind::Hardware)
            std::erase_if(cache, [](const auto& entry) {
                return entry.second.kind == EncoderKind::Software && std::get<4>(entry.first) < 0;
            });
        cache.insert_or_assign(key, checked.value());
    }
    return checked;
}

}  // namespace sk::record
