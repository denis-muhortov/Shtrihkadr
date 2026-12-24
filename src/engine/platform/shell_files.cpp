#include "shell.h"

#include <algorithm>
#include <atomic>
#include <string>

#include "file_io.h"

namespace sk {
namespace {

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

bool fileSize(const std::filesystem::path& path, std::uint64_t& size) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return false;
    size = (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    return true;
}

Error flushFile(const std::filesystem::path& path) {
    const UniqueFile file(::CreateFileW(path.c_str(), GENERIC_WRITE, kShareAll, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file || !::FlushFileBuffers(file.get())) return fileError(::GetLastError());
    return {};
}

// Между дисками: копия под временным именем, проверка размера, только потом настоящее имя.
Error moveAcrossVolumes(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (::GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES) {
        return Error{ErrorCode::FileExists, ERROR_ALREADY_EXISTS};
    }
    const std::filesystem::path temp = tempSibling(to);
    const auto fail = [&temp](Error error) {
        ::DeleteFileW(temp.c_str());
        return error;
    };
    if (!::CopyFileW(from.c_str(), temp.c_str(), TRUE)) return fail(fileError(::GetLastError()));
    if (const Error error = flushFile(temp)) return fail(error);
    std::uint64_t expected = 0, actual = 0;
    if (!fileSize(from, expected) || !fileSize(temp, actual) || expected != actual) {
        return fail(Error{ErrorCode::FileFailed, ERROR_WRITE_FAULT});
    }
    if (!::MoveFileExW(temp.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) return fail(fileError(::GetLastError()));
    if (!::DeleteFileW(from.c_str())) {
        // Две копии означали бы «перенос» с мусором: убираем новую, исходник цел.
        const DWORD code = ::GetLastError();
        ::DeleteFileW(to.c_str());
        return fileError(code);
    }
    return {};
}

}  // namespace

Error fileError(DWORD code) {
    ErrorCode kind = ErrorCode::FileFailed;
    switch (code) {
        case ERROR_ACCESS_DENIED:
        case ERROR_WRITE_PROTECT: kind = ErrorCode::AccessDenied; break;
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
        case ERROR_DISK_QUOTA_EXCEEDED: kind = ErrorCode::DiskFull; break;
        case ERROR_FILE_EXISTS:
        case ERROR_ALREADY_EXISTS: kind = ErrorCode::FileExists; break;
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_DRIVE:
        case ERROR_BAD_NETPATH:
        case ERROR_BAD_NET_NAME:
        case ERROR_NETNAME_DELETED:
        case ERROR_DEV_NOT_EXIST:
        case ERROR_UNEXP_NET_ERR:
        case ERROR_NO_SUCH_DEVICE:       // следующие пять — так отвечает выдернутый диск
        case ERROR_DEVICE_NOT_CONNECTED:
        case ERROR_DEVICE_REMOVED:
        case ERROR_FILE_INVALID:
        case ERROR_NO_MEDIA_IN_DRIVE:
        case ERROR_NOT_READY: kind = ErrorCode::FolderUnavailable; break;
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION: kind = ErrorCode::Busy; break;
        default: break;
    }
    return Error{kind, static_cast<std::int32_t>(code)};
}

std::filesystem::path tempSibling(const std::filesystem::path& path) {
    static std::atomic<unsigned> counter{0};
    const std::wstring name = L".sk-" + std::to_wstring(::GetCurrentProcessId()) + L"-" +
                              std::to_wstring(::GetTickCount64()) + L"-" + std::to_wstring(++counter) + L".tmp";
    return path.parent_path() / name;
}

Error writeNewFile(const std::filesystem::path& path, const void* data, std::size_t size) {
    UniqueFile file(::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) return fileError(::GetLastError());
    const auto fail = [&file, &path](DWORD code) {
        file.reset();
        ::DeleteFileW(path.c_str());
        return fileError(code);
    };
    const auto* bytes = static_cast<const BYTE*>(data);
    while (size > 0) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(size, 1u << 20));
        DWORD written = 0;
        if (!::WriteFile(file.get(), bytes, chunk, &written, nullptr)) return fail(::GetLastError());
        if (written == 0) return fail(ERROR_WRITE_FAULT);
        bytes += written;
        size -= written;
    }
    if (!::FlushFileBuffers(file.get())) return fail(::GetLastError());
    return {};
}

Error probeFolder(const std::filesystem::path& folder) {
    // Относительный путь получается, когда системную папку узнать не удалось: писать в cwd нельзя.
    if (folder.empty() || !folder.is_absolute()) return Error{ErrorCode::FolderUnavailable, ERROR_PATH_NOT_FOUND};
    const auto classify = [](DWORD code) {
        const Error error = fileError(code);
        if (error.code == ErrorCode::AccessDenied || error.code == ErrorCode::DiskFull) return error;
        return Error{ErrorCode::FolderUnavailable, error.native};
    };
    std::error_code failure;
    std::filesystem::create_directories(folder, failure);
    if (failure) return classify(static_cast<DWORD>(failure.value()));
    if (!std::filesystem::is_directory(folder, failure)) {
        return Error{ErrorCode::FolderUnavailable, ERROR_DIRECTORY};
    }
    const std::filesystem::path probe = tempSibling(folder / L"probe");
    const UniqueFile file(::CreateFileW(probe.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
    if (!file) return classify(::GetLastError());
    DWORD written = 0;
    if (!::WriteFile(file.get(), "x", 1, &written, nullptr) || written != 1) return classify(::GetLastError());
    return {};
}

Result<std::uint64_t> freeSpace(const std::filesystem::path& folder) {
    std::filesystem::path current = folder;
    // Папки может ещё не быть: спрашиваем ближайшего существующего предка на том же диске.
    while (!current.empty()) {
        ULARGE_INTEGER available{};
        if (::GetDiskFreeSpaceExW(current.c_str(), &available, nullptr, nullptr)) {
            return Result<std::uint64_t>(static_cast<std::uint64_t>(available.QuadPart));
        }
        const DWORD code = ::GetLastError();
        const std::filesystem::path parent = current.parent_path();
        if ((code != ERROR_PATH_NOT_FOUND && code != ERROR_FILE_NOT_FOUND) || parent == current) {
            return Result<std::uint64_t>(ErrorCode::FolderUnavailable, static_cast<std::int32_t>(code));
        }
        current = parent;
    }
    return Result<std::uint64_t>(ErrorCode::FolderUnavailable, ERROR_PATH_NOT_FOUND);
}

Error writeFileAtomic(const std::filesystem::path& path, const std::string& data) {
    const std::filesystem::path temp = tempSibling(path);
    if (const Error error = writeNewFile(temp, data.data(), data.size())) return error;
    DWORD code = ERROR_SUCCESS;
    // Антивирус и индексатор ненадолго открывают цель без права замены.
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (::MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return {};
        code = ::GetLastError();
        if (code != ERROR_SHARING_VIOLATION && code != ERROR_ACCESS_DENIED) break;
        ::Sleep(40);
    }
    ::DeleteFileW(temp.c_str());
    return fileError(code);
}

Result<std::string> readFile(const std::filesystem::path& path, std::size_t limit) {
    const UniqueFile file(::CreateFileW(path.c_str(), GENERIC_READ, kShareAll, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) return Result<std::string>(fileError(::GetLastError()));
    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(file.get(), &size)) return Result<std::string>(fileError(::GetLastError()));
    if (static_cast<std::uint64_t>(size.QuadPart) > limit) {
        return Result<std::string>(ErrorCode::FileFailed, ERROR_FILE_TOO_LARGE);
    }
    std::string data(static_cast<std::size_t>(size.QuadPart), '\0');
    std::size_t done = 0;
    while (done < data.size()) {
        const auto chunk = static_cast<DWORD>(std::min<std::size_t>(data.size() - done, 1u << 20));
        DWORD read = 0;
        if (!::ReadFile(file.get(), data.data() + done, chunk, &read, nullptr)) {
            return Result<std::string>(fileError(::GetLastError()));
        }
        if (read == 0) break;  // файл укоротили во время чтения
        done += read;
    }
    data.resize(done);
    return Result<std::string>(std::move(data));
}

Error moveFileNoReplace(const std::filesystem::path& from, const std::filesystem::path& to) {
    if (::MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) return {};
    const DWORD code = ::GetLastError();
    if (code != ERROR_NOT_SAME_DEVICE) return fileError(code);
    return moveAcrossVolumes(from, to);
}

}  // namespace sk
