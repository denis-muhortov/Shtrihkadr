// Кодировщики H.264 и AAC и проверка кодировщика до отсчёта.
#include <algorithm>

#include "media_scene.h"

namespace {

using namespace sktest::media;

bool contains(const std::vector<std::int64_t>& list, std::int64_t value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

}  // namespace

TEST(EncodeCheckFindsWorkingEncoder) {
    if (!available()) return;
    const auto any = sk::checkEncoder(profile());
    REQUIRE(any.ok());
    CHECK(any->msPerFrame > 0);

    const auto software = sk::checkEncoder(profile(), sk::EncoderKind::Software);
    REQUIRE(software.ok());
    CHECK(software->kind == sk::EncoderKind::Software);
}

TEST(EncodeVideoKeepsFrameNumbersAndForcesKeys) {
    if (!available()) return;
    auto created = sk::VideoEncoder::create(profile(), sk::EncoderKind::Software);
    REQUIRE(created.ok());
    sk::VideoEncoder& encoder = *created.value();

    // Пропуски номеров, как при перегрузке захвата.
    std::vector<std::int64_t> numbers = sequence(0, 20);
    for (const std::int64_t n : sequence(20, 80, 3)) numbers.push_back(n);
    const std::vector<std::int64_t> forced{32, 62};

    std::vector<sk::VideoPacket> packets;
    for (const std::int64_t n : numbers) REQUIRE(!encoder.encode(scene(n), n, contains(forced, n), packets));
    REQUIRE(!encoder.drain(packets));

    REQUIRE(packets.size() == numbers.size());
    for (std::size_t i = 0; i < packets.size(); ++i) {
        CHECK_EQ(packets[i].frame, numbers[i]);
        CHECK(!packets[i].data.empty());
        if (contains(forced, packets[i].frame)) CHECK(packets[i].key);
    }
    CHECK(packets.front().key);
    CHECK(!packets[1].key);
    CHECK(!encoder.format().parameterSets.empty());
    CHECK(encoder.format().frame == kFrame);
    CHECK(encoder.kind() == sk::EncoderKind::Software);
}

TEST(EncodeVideoRejectsWrongInput) {
    if (!available()) return;
    sk::EncodeProfile odd = profile();
    odd.frame.w = 321;
    const auto refused = sk::VideoEncoder::create(odd, sk::EncoderKind::Software);
    CHECK(!refused.ok());
    CHECK_EQ(refused.error().code, sk::ErrorCode::InvalidArgument);

    auto created = sk::VideoEncoder::create(profile(), sk::EncoderKind::Software);
    REQUIRE(created.ok());
    sk::VideoEncoder& encoder = *created.value();
    std::vector<sk::VideoPacket> packets;
    REQUIRE(!encoder.encode(scene(5), 5, false, packets));
    CHECK_EQ(encoder.encode(scene(5), 5, false, packets).code, sk::ErrorCode::InvalidArgument);
    CHECK_EQ(encoder.encode(sk::Image(sk::SizeI{64, 64}), 6, false, packets).code, sk::ErrorCode::InvalidArgument);
    // Отказ по аргументу не ломает кодировщик.
    CHECK(!encoder.encode(scene(6), 6, false, packets));
    CHECK(!encoder.drain(packets));
    CHECK_EQ(packets.size(), std::size_t{2});
}

TEST(EncodeAudioNumbersUnitsInOrder) {
    if (!available()) return;
    auto created = sk::AudioEncoder::create(160'000);
    REQUIRE(created.ok());
    sk::AudioEncoder& encoder = *created.value();
    CHECK_EQ(encoder.format().bitrate, 160'000);
    CHECK(!encoder.format().userData.empty());

    // Два с половиной блока за раз: размер подачи не связан с размером блока AAC.
    constexpr std::int64_t kChunk = 2560;
    std::vector<sk::AudioPacket> packets;
    std::int64_t fed = 0;
    while (fed < sk::kAudioRate) {
        const auto pcm = tone(fed, kChunk);
        REQUIRE(!encoder.encode(pcm.data(), static_cast<std::size_t>(kChunk), packets));
        fed += kChunk;
    }
    REQUIRE(!encoder.drain(packets));

    const std::int64_t units = fed / sk::kAacFrame;
    const auto count = static_cast<std::int64_t>(packets.size());
    CHECK(count >= units);
    CHECK(count <= units + 4);  // задержка кодировщика и дополнение хвоста
    for (std::size_t i = 0; i < packets.size(); ++i) {
        CHECK_EQ(packets[i].unit, static_cast<std::int64_t>(i));
        CHECK(!packets[i].data.empty());
    }
}
