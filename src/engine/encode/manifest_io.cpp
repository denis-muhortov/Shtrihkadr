#include "../platform/shell.h"
#include "mf_util.h"
#include "segments.h"

namespace sk {

Error saveManifest(const std::filesystem::path& folder, const RecoveryManifest& manifest) {
    return guarded(ErrorCode::FileFailed, [&]() -> Error {
        return writeFileAtomic(folder / RecoveryManifest::kFileName, manifest.toJson().dump());
    });
}

Result<RecoveryManifest> loadManifest(const std::filesystem::path& folder) {
    return guarded(ErrorCode::FileFailed, [&]() -> Result<RecoveryManifest> {
        auto text = readFile(folder / RecoveryManifest::kFileName);
        if (!text) return text.error();
        const auto json = Json::parse(text.value());
        if (!json) return Error{ErrorCode::Corrupted};
        auto manifest = RecoveryManifest::fromJson(*json);
        if (!manifest) return Error{ErrorCode::Corrupted};
        return std::move(*manifest);
    });
}

}  // namespace sk
