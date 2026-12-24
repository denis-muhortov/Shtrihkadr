#include "shot_export.h"

#include <algorithm>

namespace sk {

std::uint64_t ShotExport::begin() {
    busy_ = true;
    return ++attempt_;
}

ExportNote ShotExport::answer(const Reply& reply, std::uint64_t revision, bool editing) {
    const bool latest = reply.attempt == attempt_;
    if (latest) busy_ = false;  // поздний ответ не снимает блокировку следующего экспорта
    if (reply.ok) {
        done_ = true;
        exported_ = std::max(exported_, reply.revision);
        if (!reply.copy) filed_ = std::max(filed_, reply.revision);
    }
    if (busy_) return ExportNote::None;  // скажет ответ следующего экспорта
    if (!reply.ok) {
        if (!latest) return ExportNote::None;
        return reply.copy ? ExportNote::CopyFailed : ExportNote::SaveFailed;
    }
    if (reply.copy) {
        // В буфере всегда последний ответ, а не самый свежий вариант.
        return reply.revision == revision && !editing ? ExportNote::Copied : ExportNote::CopiedOlder;
    }
    return filed_ == revision && !editing ? ExportNote::Saved : ExportNote::SavedOlder;
}

}  // namespace sk
