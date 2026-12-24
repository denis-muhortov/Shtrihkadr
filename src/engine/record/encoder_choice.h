#pragma once
// Кодировщик сеанса: аппаратный по итогам проверки, при отказе программный. note — строка журнала о том,
// какой кодировщик действительно открыт и почему не аппаратный.
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "../encode/encoders.h"

namespace sk::record {

struct EncoderChoice {
    std::unique_ptr<VideoEncoder> encoder;
    std::string note;
};
using EncoderOpener = std::function<Result<std::unique_ptr<VideoEncoder>>(const EncodeProfile&, EncoderKind)>;

// forced — вид, заданный тестом: запасного пути тогда нет. checked — итог проверки до записи.
Result<EncoderChoice> chooseEncoder(const EncodeProfile& profile, std::optional<EncoderKind> forced,
                                    const EncoderCheck& checked, const EncoderOpener& open = VideoEncoder::create);

}  // namespace sk::record
