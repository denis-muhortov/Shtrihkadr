#pragma once
// Общие мелочи рекордера: перевод исключений в Error, место на диске с учётом тестовой подмены,
// профиль кодирования и кеш проверки кодировщика.
#include <filesystem>
#include <new>
#include <optional>

#include "../../core/files/disk_budget.h"
#include "../../core/settings/settings.h"
#include "../encode/encoders.h"
#include "../platform/win.h"

namespace sk::record {

// Исключения C++/WinRT и стандартной библиотеки не выходят за границы рекордера.
template <class F>
Error guarded(ErrorCode code, F&& body) noexcept {
    try {
        return body();
    } catch (const winrt::hresult_error& e) {
        return Error{code, static_cast<std::int32_t>(e.code().value)};
    } catch (const std::bad_alloc&) {
        return Error{code, static_cast<std::int32_t>(E_OUTOFMEMORY)};
    } catch (...) {
        return Error{code, static_cast<std::int32_t>(E_FAIL)};
    }
}

// Свободное место; nullopt — диск недоступен.
std::optional<std::uint64_t> diskFree(const std::filesystem::path& folder) noexcept;
// Ближайшая существующая папка: место можно узнать, ничего не создавая.
std::filesystem::path existingAncestor(const std::filesystem::path& folder) noexcept;

EncodeProfile encodeProfile(SizeI frame, const VideoSettings& video);
// Проверка кодировщика стоит сотни миллисекунд, поэтому удачный результат запоминается на профиль.
Result<EncoderCheck> cachedEncoderCheck(const EncodeProfile& profile, std::optional<EncoderKind> only);

}  // namespace sk::record
