// Временный опыт: на каком вызове встаёт запись фрагмента, если на месте файла стоит папка.
#include "../../src/engine/encode/mp4_writer.h"
#include "../../src/engine/platform/clock.h"
#include "media_scene.h"

namespace {
using namespace sktest::media;

struct Steps {
    sk::Ticks from = sk::now();
    void say(const char* name, long hr) const {
        std::printf("  %7.1f мс  %s  0x%08lX\n", static_cast<double>(sk::now() - from) / sk::kTicksPerMs, name,
                    static_cast<unsigned long>(hr));
        std::fflush(stdout);
    }
};

std::vector<sk::VideoPacket> encoded(sk::VideoFormat& format) {
    auto video = sk::VideoEncoder::create(profile(), sk::EncoderKind::Software);
    REQUIRE(video.ok());
    std::vector<sk::VideoPacket> packets;
    for (std::int64_t i = 0; i < 60; ++i) REQUIRE(!video.value()->encode(scene(i), i, i == 0, packets));
    REQUIRE(!video.value()->drain(packets));
    format = video.value()->format();
    return packets;
}

}  // namespace

TEST(diag_folder_target_create_file) {
    const TempFolder temp("diag-a");
    std::filesystem::create_directory(temp.path / "a.mp4");
    const sk::MfEnv env;
    const Steps steps;
    winrt::com_ptr<IMFByteStream> stream;
    steps.say("начало", 0);
    steps.say("MFCreateFile", ::MFCreateFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_DELETE_IF_EXIST, MF_FILEFLAGS_NONE,
                                             (temp.path / "a.mp4").c_str(), stream.put()));
}

TEST(diag_folder_target_writer) {
    const TempFolder temp("diag-b");
    std::filesystem::create_directory(temp.path / "a.mp4");
    const sk::MfEnv env;
    sk::VideoFormat format;
    const auto packets = encoded(format);
    const Steps steps;
    winrt::com_ptr<IMFMediaType> type;
    steps.say("тип", sk::makeH264Type(format, type));
    {
        sk::Mp4Writer writer;
        const HRESULT opened = writer.open(temp.path / "a.mp4", type.get(), nullptr);
        steps.say("open", opened);
        if (SUCCEEDED(opened)) {
            for (std::size_t i = 0; i < packets.size(); ++i) {
                winrt::com_ptr<IMFSample> sample;
                HRESULT hr = sk::makeSample(packets[i].data.data(), packets[i].data.size(),
                                            sk::frameToTicks(packets[i].frame, kFps), sk::kTicksPerSecond / kFps, sample);
                if (SUCCEEDED(hr)) hr = writer.writeVideo(sample.get());
                if (i % 20 == 0 || FAILED(hr)) steps.say("writeVideo", hr);
                if (FAILED(hr)) break;
            }
            steps.say("finalize…", 0);
            steps.say("finalize", writer.finalize());
        }
        steps.say("закрываю", 0);
    }
    steps.say("закрыт", 0);
}

TEST(diag_folder_target_segments) {
    const TempFolder temp("diag-c");
    std::filesystem::create_directory(temp.path / sk::segmentFileName(2));
    auto video = sk::VideoEncoder::create(profile(), sk::EncoderKind::Software);
    REQUIRE(video.ok());
    sk::RecoveryManifest manifest;
    manifest.sessionId = "test";
    manifest.outputName = "test.mp4";
    manifest.frame = kFrame;
    manifest.fps = kFps;
    const Steps steps;
    {
        auto created = sk::SegmentWriter::create(temp.path, manifest, {});
        REQUIRE(created.ok());
        sk::SegmentWriter& writer = *created.value();
        std::vector<sk::VideoPacket> pictures;
        std::int64_t last = -1;
        for (std::int64_t number = 0; number < 330; ++number) {
            REQUIRE(!video.value()->encode(scene(number), number, writer.wantsKey(number), pictures));
            for (sk::VideoPacket& p : pictures) {
                last = p.frame;
                const sk::Error e = writer.write(std::move(p), video.value()->format());
                if (e) steps.say("write", static_cast<long>(e.code));
            }
            pictures.clear();
        }
        std::printf("  последний кадр %lld, фрагментов %zu\n", static_cast<long long>(last), writer.manifest().segments.size());
        steps.say("ошибка до finish", static_cast<long>(writer.error().code));
        steps.say("finish", static_cast<long>(writer.finish().code));
        steps.say("ошибка после finish", static_cast<long>(writer.error().code));
    }
    steps.say("разрушен", 0);
}
