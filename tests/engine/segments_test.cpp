// Фрагменты, сборка MP4 без перекодирования и проверка готового файла.
#include <cstdlib>
#include <fstream>

#include "../../src/core/video/pixel_convert.h"
#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/encode/source_reader.h"
#include "media_scene.h"

namespace {

using namespace sktest::media;

constexpr sk::Ticks kQuarter = sk::kTicksPerSecond / 4;

bool startsWithKey(const std::filesystem::path& file) {
    winrt::com_ptr<IMFSourceReader> reader;
    winrt::com_ptr<IMFMediaType> type;
    if (FAILED(sk::openSource(file, reader)) || FAILED(sk::selectNative(reader.get(), sk::kVideoStream, type))) {
        return false;
    }
    winrt::com_ptr<IMFSample> sample;
    LONGLONG time = 0;
    if (FAILED(sk::readNext(reader.get(), sk::kVideoStream, sample, time)) || !sample) return false;
    std::vector<std::uint8_t> bytes;
    if (FAILED(sk::sampleBytes(sample.get(), bytes))) return false;
    return ::MFGetAttributeUINT32(sample.get(), MFSampleExtension_CleanPoint, FALSE) != 0 ||
           sk::inspectH264(bytes.data(), bytes.size()).keyFrame;
}

// Кадры файла идут в порядке numbers и стоят на своих местах шкалы (до 2 мс).
void checkFrames(const std::filesystem::path& file, const std::vector<std::int64_t>& numbers) {
    std::size_t index = 0;
    int wrongNumber = 0, wrongTime = 0;
    const sk::Error error = sk::readAllFrames(file, [&](const sk::Image& image, sk::Ticks time) {
        if (index < numbers.size()) {
            if (sceneNumber(image) != numbers[index]) ++wrongNumber;
            if (std::llabs(time - sk::frameToTicks(numbers[index], kFps)) > 2 * sk::kTicksPerMs) ++wrongTime;
        }
        ++index;
        return true;
    });
    CHECK(!error);
    CHECK_EQ(index, numbers.size());
    CHECK_EQ(wrongNumber, 0);
    CHECK_EQ(wrongTime, 0);
}

// Тон без разрывов по времени, провалов и щелчков на всём протяжении, включая стыки фрагментов.
void checkTone(const std::filesystem::path& file, sk::Ticks duration) {
    sk::AudioDecode decode;
    REQUIRE(SUCCEEDED(decode.open(file)));
    std::vector<float> samples;
    sk::Ticks expected = -1;
    int gaps = 0;
    for (;;) {
        const std::size_t before = samples.size();
        sk::Ticks time = 0;
        const HRESULT hr = decode.next(samples, time);
        REQUIRE(SUCCEEDED(hr));
        if (hr == S_FALSE) break;
        if (expected > sk::kTicksPerSecond / 5 && std::llabs(time - expected) > 2 * sk::kTicksPerMs) ++gaps;
        expected = time + sk::samplesToTicks(static_cast<std::int64_t>((samples.size() - before) / 2));
    }
    CHECK_EQ(gaps, 0);

    const auto total = static_cast<std::int64_t>(samples.size() / 2);
    CHECK_NEAR(total, sk::ticksToSamples(duration), sk::kAudioRate / 4);
    // Начало и конец пропускаются: там задержка и хвост кодировщика AAC.
    const std::int64_t from = sk::kAudioRate / 5;
    const std::int64_t to = sk::ticksToSamples(duration) - sk::kAudioRate * 3 / 10;
    REQUIRE(to > from && to <= total);
    int quiet = 0, clicks = 0;
    for (std::int64_t start = from; start + 480 <= to; start += 480) {
        double energy = 0;
        for (std::int64_t i = start; i < start + 480; ++i) {
            const double value = samples[static_cast<std::size_t>(i) * 2];
            const double previous = samples[static_cast<std::size_t>(i - 1) * 2];
            energy += value * value;
            // Для 440 Гц с амплитудой 0,5 соседние сэмплы различаются не более чем на 0,029.
            if (std::fabs(value - previous) > 0.08) ++clicks;
        }
        const double rms = std::sqrt(energy / 480);
        if (rms < 0.25 || rms > 0.45) ++quiet;
    }
    CHECK_EQ(quiet, 0);
    CHECK_EQ(clicks, 0);
}

std::uintmax_t sizeOf(const std::filesystem::path& file) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    return ec ? 0 : size;
}

}  // namespace

TEST(SegmentsSplitEveryFiveSecondsAndStartWithKey) {
    if (!available()) return;
    const TempFolder temp("segments-split");
    const auto manifest = record(temp.path, sequence(0, 390));

    REQUIRE(manifest.segments.size() >= 3);
    std::int64_t frame = 0, unit = 0;
    for (const sk::SegmentInfo& segment : manifest.segments) {
        CHECK_EQ(segment.firstFrame, frame);
        CHECK_EQ(segment.firstAudioUnit, unit);
        frame += segment.frameCount;
        unit += segment.audioUnitCount;

        const auto file = temp.path / segment.file;
        CHECK_EQ(sizeOf(file), static_cast<std::uintmax_t>(segment.bytes));
        const auto info = sk::readMediaInfo(file);
        REQUIRE(info.ok());
        CHECK(info->hasVideo);
        CHECK(info->hasAudio);
        CHECK(info->frame == kFrame);
        CHECK_NEAR(info->duration, sk::frameToTicks(segment.frameCount, kFps), kQuarter);
        CHECK(startsWithKey(file));
        const auto first = sk::readFrameAt(file, 0);
        REQUIRE(first.ok());
        CHECK_EQ(sceneNumber(first.value()), segment.firstFrame);
    }
    CHECK_EQ(frame, std::int64_t{390});

    const auto stored = sk::loadManifest(temp.path);
    REQUIRE(stored.ok());
    CHECK(stored.value() == manifest);
}

// Файл фрагмента пишется в фоне: на паузе новых пакетов нет, а об отказе диска надо узнать и тогда.
TEST(SegmentsBackgroundFailureIsVisibleWithoutNewPackets) {
    if (!available()) return;
    const TempFolder temp("segments-failure");
    std::filesystem::create_directory(temp.path / sk::segmentFileName(2));  // файл с этим именем не создать
    auto video = sk::VideoEncoder::create(profile(), sk::EncoderKind::Software);
    REQUIRE(video.ok());
    sk::RecoveryManifest manifest;
    manifest.sessionId = "test";
    manifest.outputName = "test.mp4";
    manifest.frame = kFrame;
    manifest.fps = kFps;
    manifest.hasAudio = false;  // иначе фрагмент ждал бы звук
    auto created = sk::SegmentWriter::create(temp.path, manifest, {});
    REQUIRE(created.ok());
    sk::SegmentWriter& writer = *created.value();

    std::vector<sk::VideoPacket> pictures;
    // Второй фрагмент уходит на запись, когда начинается третий; ошибка может прийти и до конца цикла.
    for (std::int64_t number = 0; number < 330 && !writer.error(); ++number) {
        REQUIRE(!video.value()->encode(scene(number), number, writer.wantsKey(number), pictures));
        for (sk::VideoPacket& p : pictures) (void)writer.write(std::move(p), video.value()->format());
        pictures.clear();
    }
    for (int i = 0; i < 100 && !writer.error(); ++i) ::Sleep(50);
    CHECK_EQ(writer.error().code, sk::ErrorCode::AccessDenied);
    CHECK_EQ(writer.finish().code, sk::ErrorCode::AccessDenied);

    // Записанное до отказа цело и осталось в списке.
    const auto stored = sk::loadManifest(temp.path);
    REQUIRE(stored.ok());
    REQUIRE(stored->segments.size() == 1);
    CHECK(writer.manifest() == stored.value());
    CHECK_EQ(writer.bytesWritten(), stored->segments.front().bytes);
    CHECK(sk::readMediaInfo(temp.path / stored->segments.front().file).ok());
}

TEST(SegmentsAssembleKeepsFramesAndTone) {
    if (!available()) return;
    const TempFolder temp("segments-assemble");
    const auto manifest = record(temp.path, sequence(0, 390));
    REQUIRE(manifest.segments.size() >= 3);
    const auto output = temp.path / "full.mp4";

    float last = 0;
    bool ordered = true;
    const auto report = sk::assemble(temp.path, manifest, output, [&](float value) {
        ordered = ordered && value >= last && value <= 1.0f;
        last = value;
    });
    REQUIRE(report.ok());
    CHECK(ordered);
    CHECK_NEAR(last, 1.0f, 0.001);
    CHECK(!report->partial);
    CHECK_EQ(report->segmentsUsed, static_cast<int>(manifest.segments.size()));
    CHECK_EQ(report->bytes, static_cast<std::uint64_t>(sizeOf(output)));
    CHECK_NEAR(report->duration, 13 * sk::kTicksPerSecond, kQuarter);
    CHECK(!sk::verifyMp4(output, report->duration, kFrame));
    checkFrames(output, sequence(0, 390));
    checkTone(output, report->duration);

    // Повторная сборка не портит исходники.
    for (const sk::SegmentInfo& segment : manifest.segments) {
        CHECK_EQ(sizeOf(temp.path / segment.file), static_cast<std::uintmax_t>(segment.bytes));
    }
    const auto again = sk::assemble(temp.path, manifest, temp.path / "again.mp4");
    REQUIRE(again.ok());
    CHECK_EQ(again->duration, report->duration);

    // Существующий файл не перезаписывается.
    const auto taken = temp.path / "taken.mp4";
    std::ofstream(taken, std::ios::binary) << 'x';
    const auto refused = sk::assemble(temp.path, manifest, taken);
    CHECK(!refused.ok());
    CHECK_EQ(refused.error().code, sk::ErrorCode::FileExists);
    CHECK_EQ(sizeOf(taken), std::uintmax_t{1});
}

TEST(SegmentsDamagedPartsAssemblePartially) {
    if (!available()) return;
    const TempFolder temp("segments-partial");
    const auto manifest = record(temp.path, sequence(0, 390));
    const std::size_t count = manifest.segments.size();
    REQUIRE(count >= 3);
    const sk::SegmentInfo tail = manifest.segments.back();

    // Разрыв в середине списка: собирается только непрерывное начало.
    sk::RecoveryManifest holed = manifest;
    holed.segments.erase(holed.segments.begin() + 1);
    const auto begin = sk::assemble(temp.path, holed, temp.path / "begin.mp4");
    REQUIRE(begin.ok());
    CHECK(begin->partial);
    CHECK_EQ(begin->segmentsUsed, 1);
    CHECK_NEAR(begin->duration, sk::frameToTicks(manifest.segments[1].firstFrame, kFps), kQuarter);

    const auto check = [&](const char* name) {
        const auto report = sk::assemble(temp.path, manifest, temp.path / name);
        REQUIRE(report.ok());
        CHECK(report->partial);
        CHECK_EQ(report->segmentsUsed, static_cast<int>(count - 1));
        CHECK_NEAR(report->duration, sk::frameToTicks(tail.firstFrame, kFps), kQuarter);
        CHECK(!sk::verifyMp4(temp.path / name, report->duration, kFrame));
        checkFrames(temp.path / name, sequence(0, tail.firstFrame));
    };
    std::error_code ec;
    std::filesystem::resize_file(temp.path / tail.file, tail.bytes / 2, ec);
    REQUIRE(!ec);
    check("cut.mp4");
    std::filesystem::remove(temp.path / tail.file, ec);
    REQUIRE(!ec);
    check("lost.mp4");

    // Без первого фрагмента собирать нечего, и пустой результат не остаётся.
    std::filesystem::remove(temp.path / manifest.segments.front().file, ec);
    REQUIRE(!ec);
    const auto nothing = sk::assemble(temp.path, manifest, temp.path / "nothing.mp4");
    CHECK(!nothing.ok());
    CHECK_EQ(nothing.error().code, sk::ErrorCode::Corrupted);
    CHECK(!std::filesystem::exists(temp.path / "nothing.mp4", ec));
}

TEST(SegmentsSkippedFramesKeepTheirTime) {
    if (!available()) return;
    const TempFolder temp("segments-gaps");
    // Секунда без кадров внутри фрагмента, затем участок через кадр и ещё один разрыв у стыка.
    std::vector<std::int64_t> numbers = sequence(0, 60);
    for (const std::int64_t n : sequence(90, 140)) numbers.push_back(n);
    for (const std::int64_t n : sequence(180, 270, 2)) numbers.push_back(n);
    const auto manifest = record(temp.path, numbers);
    REQUIRE(manifest.segments.size() >= 2);
    CHECK_EQ(manifest.totalFrames(), static_cast<std::int64_t>(numbers.size()));

    const auto output = temp.path / "gaps.mp4";
    const auto report = sk::assemble(temp.path, manifest, output);
    REQUIRE(report.ok());
    CHECK(!report->partial);
    CHECK_NEAR(report->duration, sk::frameToTicks(numbers.back() + 1, kFps), kQuarter);
    CHECK(!sk::verifyMp4(output, report->duration, kFrame));
    checkFrames(output, numbers);
    checkTone(output, report->duration);
}

TEST(SegmentsVerifyRejectsDamagedFile) {
    if (!available()) return;
    const TempFolder temp("segments-verify");
    const auto manifest = record(temp.path, sequence(0, 90));
    const auto output = temp.path / "whole.mp4";
    const auto report = sk::assemble(temp.path, manifest, output);
    REQUIRE(report.ok());
    CHECK(!sk::verifyMp4(output, report->duration, kFrame));

    CHECK_EQ(sk::verifyMp4(output, report->duration + sk::kTicksPerSecond, kFrame).code,
             sk::ErrorCode::VerifyFailed);
    CHECK_EQ(sk::verifyMp4(output, report->duration, sk::SizeI{640, 360}).code, sk::ErrorCode::VerifyFailed);

    const auto cut = temp.path / "cut.mp4";
    std::error_code ec;
    std::filesystem::copy_file(output, cut, ec);
    REQUIRE(!ec);
    std::filesystem::resize_file(cut, sizeOf(output) * 6 / 10, ec);
    REQUIRE(!ec);
    CHECK_EQ(sk::verifyMp4(cut, report->duration, kFrame).code, sk::ErrorCode::VerifyFailed);
}
