// Отказ диска при записи MP4: ошибка возвращается сразу и названа своим именем, ожидания без конца нет.
// Отказ настоящий: другой дескриптор запирает файл, и Windows отвергает каждую запись в него.
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/encode/mp4_writer.h"
#include "../../src/engine/platform/clock.h"
#include "media_scene.h"

namespace {

using namespace sktest::media;

constexpr HRESULT kLocked = __HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION);
constexpr sk::Ticks kSoon = 10 * sk::kTicksPerSecond;  // сама запись занимает доли секунды

class FileLock {
public:
    bool take(const std::filesystem::path& file) {
        file_.reset(::CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, 0, nullptr));
        OVERLAPPED whole{};
        return file_ && ::LockFileEx(file_.get(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD,
                                     MAXLONG, &whole);
    }
    bool taken() const { return static_cast<bool>(file_); }
    void release() { file_.reset(); }

private:
    sk::UniqueFile file_;
};

struct Clip {
    std::vector<sk::VideoPacket> packets;
    winrt::com_ptr<IMFMediaType> type;

    Clip() {
        auto video = sk::VideoEncoder::create(profile(), sk::EncoderKind::Software);
        REQUIRE(video.ok());
        for (std::int64_t i = 0; i < 60; ++i) REQUIRE(!video.value()->encode(scene(i), i, i == 0, packets));
        REQUIRE(!video.value()->drain(packets));
        REQUIRE(SUCCEEDED(sk::makeH264Type(video.value()->format(), type)));
    }

    // Кадр с любым номером: после последнего ролик повторяется.
    HRESULT write(sk::Mp4Writer& writer, std::size_t number) const {
        const auto& data = packets[number % packets.size()].data;
        winrt::com_ptr<IMFSample> sample;
        const HRESULT hr = sk::makeSample(data.data(), data.size(), sk::frameToTicks(static_cast<std::int64_t>(number), kFps),
                                          sk::frameToTicks(1, kFps), sample);
        return SUCCEEDED(hr) ? writer.writeVideo(sample.get()) : hr;
    }
    HRESULT write(sk::Mp4Writer& writer, std::size_t from, std::size_t to) const {
        HRESULT hr = S_OK;
        for (std::size_t i = from; i < to && SUCCEEDED(hr); ++i) hr = write(writer, i);
        return hr;
    }
};

}  // namespace

TEST(disk_failure_target_cannot_be_created) {
    if (!available()) return;
    const sk::MfEnv env;
    const TempFolder temp("disk-open");
    std::filesystem::create_directory(temp.path / "taken.mp4");
    const Clip clip;
    sk::Mp4Writer writer;
    CHECK_EQ(writer.open(temp.path / "taken.mp4", clip.type.get(), nullptr), E_ACCESSDENIED);
    CHECK_EQ(writer.open(temp.path / "no" / "folder.mp4", clip.type.get(), nullptr),
             HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
}

TEST(disk_failure_in_the_middle_of_a_file) {
    if (!available()) return;
    const sk::MfEnv env;
    const TempFolder temp("disk-write");
    const auto file = temp.path / "clip.mp4";
    const Clip clip;
    REQUIRE(clip.packets.size() == 60);
    FileLock lock;
    sk::Mp4Writer writer;
    REQUIRE(SUCCEEDED(writer.open(file, clip.type.get(), nullptr)));
    REQUIRE(SUCCEEDED(clip.write(writer, 0, 20)));
    REQUIRE(lock.take(file));
    const sk::Ticks began = sk::now();
    // Пишут рабочие потоки Media Foundation, поэтому отказ виден не на том же кадре, но ещё до конца ролика.
    HRESULT written = S_OK;
    std::size_t number = 20;
    for (; SUCCEEDED(written) && number < 20'000 && sk::now() - began < kSoon; ++number) {
        written = clip.write(writer, number);
        if (number % 30 == 0) ::Sleep(1);
    }
    std::printf("      отказ виден через %zu кадров\n", number - 20);
    CHECK_EQ(written, kLocked);
    CHECK_EQ(writer.finalize(), kLocked);
    CHECK(sk::now() - began < kSoon);

    // Файл отпущен, и то же имя годится для новой записи.
    lock.release();
    CHECK(std::filesystem::remove(file));
    sk::Mp4Writer again;
    REQUIRE(SUCCEEDED(again.open(file, clip.type.get(), nullptr)));
    CHECK(SUCCEEDED(clip.write(again, 0, 60)));
    CHECK(SUCCEEDED(again.finalize()));
    const auto info = sk::readMediaInfo(file);
    REQUIRE(info.ok());
    CHECK_NEAR(info->duration, 2 * sk::kTicksPerSecond, sk::kTicksPerSecond / 4);
}

TEST(disk_failure_keeps_its_real_name) {
    const auto name = [](DWORD code) { return sk::mfError(sk::ErrorCode::MuxFailed, HRESULT_FROM_WIN32(code)).code; };
    CHECK_EQ(name(ERROR_DISK_FULL), sk::ErrorCode::DiskFull);
    CHECK_EQ(name(ERROR_DISK_QUOTA_EXCEEDED), sk::ErrorCode::DiskFull);
    CHECK_EQ(name(ERROR_ACCESS_DENIED), sk::ErrorCode::AccessDenied);
    CHECK_EQ(name(ERROR_WRITE_PROTECT), sk::ErrorCode::AccessDenied);
    CHECK_EQ(name(ERROR_DEVICE_NOT_CONNECTED), sk::ErrorCode::FolderUnavailable);
    CHECK_EQ(name(ERROR_LOCK_VIOLATION), sk::ErrorCode::Busy);
    CHECK_EQ(name(ERROR_CRC), sk::ErrorCode::MuxFailed);
    CHECK_EQ(sk::mfError(sk::ErrorCode::MuxFailed, MF_E_INVALIDREQUEST).code, sk::ErrorCode::MuxFailed);
}

TEST(disk_failure_while_assembling_keeps_the_parts) {
    if (!available()) return;
    const TempFolder temp("disk-assemble");
    const auto manifest = record(temp.path, sequence(0, 390));
    REQUIRE(manifest.segments.size() >= 3);
    const auto output = temp.path / "full.mp4";
    FileLock lock;
    const sk::Ticks began = sk::now();
    const auto failed = sk::assemble(temp.path, manifest, output, [&](float) {
        if (!lock.taken()) CHECK(lock.take(output));
    });
    CHECK(lock.taken());
    CHECK(!failed.ok());
    CHECK_EQ(failed.error().code, sk::ErrorCode::Busy);
    CHECK(sk::now() - began < kSoon);
    lock.release();
    CHECK(!std::filesystem::exists(output));  // негодный ролик не остаётся

    const auto again = sk::assemble(temp.path, manifest, output);
    REQUIRE(again.ok());
    CHECK(!again->partial);
    CHECK(!sk::verifyMp4(output, again->duration, kFrame));
}
