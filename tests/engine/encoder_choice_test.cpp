// Какой кодировщик открыт на самом деле и что об этом попадает в журнал.
// Настоящей видеокарты на машине CI нет: аппаратный путь и его отказы изображает подставной кодировщик.
#include "../../src/engine/encode/encoders.h"
#include "../../src/engine/platform/journal.h"
#include "../../src/engine/record/encoder_choice.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;
using record::chooseEncoder;

namespace {

class FakeEncoder final : public VideoEncoder {
public:
    FakeEncoder(EncoderKind kind, EncoderIdentity who) : kind_(kind), who_(std::move(who)) {}
    Error encode(const Image&, std::int64_t, bool, std::vector<VideoPacket>&) override { return {}; }
    Error drain(std::vector<VideoPacket>&) override { return {}; }
    VideoFormat format() const override { return {}; }
    EncoderKind kind() const override { return kind_; }
    EncoderIdentity identity() const override { return who_; }

private:
    EncoderKind kind_;
    EncoderIdentity who_;
};

constexpr const char* kId = "60F44560-5A20-4857-BFEF-D29773CB8040";
const Error kBroken{ErrorCode::EncoderUnavailable, static_cast<std::int32_t>(0xC00D5212)};

// Открывает только разрешённые виды и помнит, что у него просили.
struct Bench {
    bool hardware = true;
    bool software = true;
    EncoderIdentity who{"NVIDIA H.264 Encoder MFT", "VEN_10DE", kId, 0, {}};
    std::vector<EncoderKind> asked;

    record::EncoderOpener opener() {
        return [this](const EncodeProfile&, EncoderKind kind) -> Result<std::unique_ptr<VideoEncoder>> {
            asked.push_back(kind);
            if (!(kind == EncoderKind::Hardware ? hardware : software)) return kBroken;
            return std::unique_ptr<VideoEncoder>(std::make_unique<FakeEncoder>(
                kind, kind == EncoderKind::Hardware ? who : EncoderIdentity{"Soft", "", "", 0, {}}));
        };
    }
};

EncoderCheck checkedAs(EncoderKind kind, Error hardware = {}) {
    EncoderCheck check;
    check.kind = kind;
    check.hardware = hardware;
    return check;
}

}  // namespace

TEST(encoder_choice_names_started_hardware) {
    Bench bench;
    const auto choice = chooseEncoder({}, std::nullopt, checkedAs(EncoderKind::Hardware), bench.opener());
    REQUIRE(choice.ok());
    CHECK_EQ(choice->note, std::string("hardware name=NVIDIA H.264 Encoder MFT vendor=VEN_10DE id=") + kId);

    // На машине с двумя видеокартами первый кандидат мог не открыться.
    bench.who = {"", "VEN_1002", kId, 1, kBroken};
    const auto second = chooseEncoder({}, std::nullopt, checkedAs(EncoderKind::Hardware), bench.opener());
    REQUIRE(second.ok());
    CHECK_EQ(second->note, std::string("hardware name=unavailable vendor=VEN_1002 "
                                       "skipped=1:EncoderUnavailable:0xC00D5212 id=") + kId);
}

TEST(encoder_choice_explains_software) {
    Bench bench;
    const auto checked = chooseEncoder({}, std::nullopt, checkedAs(EncoderKind::Software, kBroken), bench.opener());
    REQUIRE(checked.ok());
    CHECK_EQ(checked->note, "software name=Soft reason=check:EncoderUnavailable:0xC00D5212");
    CHECK_EQ(bench.asked.size(), std::size_t{1});

    // Открылся, но проверку не прошёл: по коду ошибки этого не понять.
    EncoderCheck colors = checkedAs(EncoderKind::Software, Error{ErrorCode::EncoderFailed});
    colors.hardwareStep = "colors";
    const auto failed = chooseEncoder({}, std::nullopt, colors, bench.opener());
    REQUIRE(failed.ok());
    CHECK_EQ(failed->note, "software name=Soft reason=check:colors:EncoderFailed:0x00000000");

    // Проверку прошёл, а при старте отказал.
    Bench late;
    late.hardware = false;
    const auto fallback = chooseEncoder({}, std::nullopt, checkedAs(EncoderKind::Hardware), late.opener());
    REQUIRE(fallback.ok());
    CHECK(fallback->encoder->kind() == EncoderKind::Software);
    CHECK_EQ(fallback->note, "software name=Soft reason=start:EncoderUnavailable:0xC00D5212");
    CHECK_EQ(late.asked.size(), std::size_t{2});
}

TEST(encoder_choice_reports_failure) {
    Bench none;
    none.hardware = none.software = false;
    CHECK_EQ(chooseEncoder({}, std::nullopt, checkedAs(EncoderKind::Hardware), none.opener()).error().code,
             ErrorCode::EncoderUnavailable);
    // Заданный тестом вид запасного пути не имеет.
    Bench forced;
    forced.hardware = false;
    CHECK(!chooseEncoder({}, EncoderKind::Hardware, {}, forced.opener()).ok());
    CHECK_EQ(forced.asked.size(), std::size_t{1});
}

TEST(encoder_choice_note_fits_journal) {
    Bench bench;
    bench.who = {std::string(90, 'N'), "VEN_10DE", kId, 2, kBroken};
    const auto choice = chooseEncoder({}, std::nullopt, checkedAs(EncoderKind::Hardware), bench.opener());
    REQUIRE(choice.ok());
    CHECK(choice->note.size() <= 160);
    CHECK(choice->note.ends_with(kId));

    // Самая длинная строка: вид задан замером, первый кандидат не открылся.
    bench.who.skipped = 1;
    const auto forced = chooseEncoder({}, EncoderKind::Hardware, {}, bench.opener());
    REQUIRE(forced.ok());
    CHECK(forced->note.size() <= 160);
    CHECK(forced->note.ends_with(kId));

    record::EncoderOpener software = [](const EncodeProfile&, EncoderKind kind) -> Result<std::unique_ptr<VideoEncoder>> {
        return std::unique_ptr<VideoEncoder>(
            std::make_unique<FakeEncoder>(kind, EncoderIdentity{std::string(90, 'S'), "", kId, 0, {}}));
    };
    EncoderCheck longest = checkedAs(EncoderKind::Software, kBroken);
    longest.hardwareStep = "forcedkey";
    const auto fallback = chooseEncoder({}, std::nullopt, longest, software);
    REQUIRE(fallback.ok());
    CHECK(fallback->note.size() <= 160);
    CHECK(fallback->note.ends_with(kId));
}

// Проверка до записи в журнал ничего не пишет: строка появляется один раз и только у начатой записи.
TEST(encoder_choice_is_journaled_once_per_recording) {
    const Dirs dirs("encoder-journal");
    REQUIRE(::SetEnvironmentVariableW(L"SK_DATA_DIR", dirs.app.c_str()));
    const auto lines = [] {
        const std::string text = journalText();
        std::size_t count = 0;
        for (auto at = text.find("record.encoder "); at != std::string::npos; at = text.find("record.encoder ", at + 1))
            ++count;
        return count;
    };
    TestWindow window(80, 80, 480, 360);
    Harness h;
    const RecordRequest r = request(window.hwnd(), dirs);
    if (ready(h, r)) {
        CHECK_EQ(lines(), std::size_t{0});
        REQUIRE(startRecording(h, r));
        const auto result = stopAndWait(h);
        REQUIRE(result.has_value());
        CHECK(!result->error);
        CHECK_EQ(lines(), std::size_t{1});
        const std::string text = journalText();
        CHECK(text.find("record.encoder software name=Microsoft H264 Encoder MFT reason=check:") != std::string::npos ||
              text.find("record.encoder hardware name=") != std::string::npos);
        const auto at = text.find("record.encoder ");
        std::printf("  %s\n", text.substr(at, text.find('\n', at) - at).c_str());
    }
    ::SetEnvironmentVariableW(L"SK_DATA_DIR", nullptr);
}
