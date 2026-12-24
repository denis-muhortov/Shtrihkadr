#include "encoder_choice.h"

#include <cstdio>

namespace sk::record {
namespace {

// Вместе с остальными полями строка помещается в предел журнала.
constexpr std::size_t kMaxName = 36;

std::string reasonText(const Error& error) {
    char native[16]{};
    std::snprintf(native, sizeof(native), "0x%08X", static_cast<unsigned>(error.native));
    return std::string(errorName(error.code)) + ":" + native;
}

std::string describe(const VideoEncoder& encoder, const std::string& reason) {
    const EncoderIdentity who = encoder.identity();
    std::string text = encoder.kind() == EncoderKind::Hardware ? "hardware" : "software";
    text += " name=" + (who.name.empty() ? std::string("unavailable") : who.name.substr(0, kMaxName));
    if (!who.vendor.empty()) text += " vendor=" + who.vendor;
    if (who.skipped > 0) text += " skipped=" + std::to_string(who.skipped) + ":" + reasonText(who.skippedError);
    if (!reason.empty()) text += " reason=" + reason;
    if (!who.id.empty()) text += " id=" + who.id;
    return text;
}

}  // namespace

Result<EncoderChoice> chooseEncoder(const EncodeProfile& profile, std::optional<EncoderKind> forced,
                                    const EncoderCheck& checked, const EncoderOpener& open) {
    const EncoderKind wanted = forced.value_or(checked.kind);
    std::string reason;
    if (forced) reason = "forced";
    else if (wanted == EncoderKind::Software) {
        const std::string step = checked.hardwareStep;
        reason = "check:" + (step.empty() ? step : step + ":") + reasonText(checked.hardware);
    }

    auto encoder = open(profile, wanted);
    if (!encoder && !forced && wanted == EncoderKind::Hardware) {
        reason = "start:" + reasonText(encoder.error());
        encoder = open(profile, EncoderKind::Software);
    }
    if (!encoder) return encoder.error();
    EncoderChoice choice;
    choice.encoder = std::move(encoder).value();
    choice.note = describe(*choice.encoder, reason);
    return choice;
}

}  // namespace sk::record
