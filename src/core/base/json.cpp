#include "json.h"

#include <charconv>
#include <cmath>
#include <system_error>

#include "text.h"

namespace sk {
namespace {

constexpr int kMaxDepth = 64;

bool validUtf8(const std::string& s) { return toUtf8(toWide(s)) == s; }

void appendCodePoint(std::string& out, std::uint32_t code) {
    std::wstring wide;
    if constexpr (sizeof(wchar_t) == 2) {
        if (code >= 0x10000) {
            wide.push_back(static_cast<wchar_t>(0xD800 + ((code - 0x10000) >> 10)));
            code = 0xDC00 + ((code - 0x10000) & 0x3FF);
        }
    }
    wide.push_back(static_cast<wchar_t>(code));
    out += toUtf8(wide);
}

void writeString(std::string& out, const std::string& source) {
    static constexpr char kHex[] = "0123456789abcdef";
    // Неверные байты заменяются, иначе parse отверг бы весь записанный документ.
    const std::string fixed = validUtf8(source) ? std::string{} : toUtf8(toWide(source));
    const std::string& s = fixed.empty() ? source : fixed;
    out.push_back('"');
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20 || c == 0x7F) {
                    out += "\\u00";
                    out.push_back(kHex[c >> 4]);
                    out.push_back(kHex[c & 0xF]);
                } else {
                    out.push_back(ch);
                }
        }
    }
    out.push_back('"');
}

// to_chars не зависит от локали и даёт кратчайшую запись с точным обратным чтением.
void writeDouble(std::string& out, double value) {
    if (!std::isfinite(value)) {
        out += "null";
        return;
    }
    char buffer[40];
    const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value).ptr;
    const std::string_view text(buffer, static_cast<std::size_t>(end - buffer));
    out += text;
    // Без точки число прочиталось бы как целое и сменило тип.
    if (text.find_first_of(".e") == std::string_view::npos) out += ".0";
}

void newLine(std::string& out, int indent, int depth) {
    if (indent <= 0) return;
    out.push_back('\n');
    out.append(static_cast<std::size_t>(indent) * static_cast<std::size_t>(depth), ' ');
}

void write(std::string& out, const Json& value, int indent, int depth) {
    if (value.isNull()) {
        out += "null";
    } else if (value.isString()) {
        writeString(out, value.asString());
    } else if (value.isArray()) {
        out.push_back('[');
        bool first = true;
        for (const Json& item : value.asArray()) {
            if (!first) out.push_back(',');
            first = false;
            newLine(out, indent, depth + 1);
            write(out, item, indent, depth + 1);
        }
        if (!first) newLine(out, indent, depth);
        out.push_back(']');
    } else if (value.isObject()) {
        out.push_back('{');
        bool first = true;
        for (const auto& [key, item] : value.asObject()) {
            if (!first) out.push_back(',');
            first = false;
            newLine(out, indent, depth + 1);
            writeString(out, key);
            out += indent > 0 ? ": " : ":";
            write(out, item, indent, depth + 1);
        }
        if (!first) newLine(out, indent, depth);
        out.push_back('}');
    } else if (value.isNumber()) {
        // Тип числа наружу не виден: целый вариант равен Json от своего целого значения.
        const std::int64_t whole = value.asInt();
        if (value == Json(whole)) {
            out += std::to_string(whole);
        } else {
            writeDouble(out, value.asDouble());
        }
    } else {
        out += value.asBool() ? "true" : "false";
    }
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    std::optional<Json> document() {
        if (text_.substr(0, 3) == "\xEF\xBB\xBF") pos_ = 3;  // «Блокнот» добавляет BOM
        Json result;
        if (!value(result, 0)) return std::nullopt;
        skipSpace();
        if (pos_ != text_.size()) return std::nullopt;
        return result;
    }

private:
    char peek() const { return pos_ < text_.size() ? text_[pos_] : '\0'; }
    bool eat(char c) {
        if (pos_ >= text_.size() || text_[pos_] != c) return false;
        ++pos_;
        return true;
    }
    void skipSpace() {
        while (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n') ++pos_;
    }
    bool literal(std::string_view word) {
        if (text_.substr(pos_, word.size()) != word) return false;
        pos_ += word.size();
        return true;
    }
    bool digits() {
        const std::size_t start = pos_;
        while (peek() >= '0' && peek() <= '9') ++pos_;
        return pos_ != start;
    }

    bool value(Json& out, int depth) {
        skipSpace();
        switch (peek()) {
            case '{': return object(out, depth + 1);
            case '[': return array(out, depth + 1);
            case '"': {
                std::string s;
                if (!string(s)) return false;
                out = Json(std::move(s));
                return true;
            }
            case 't': out = Json(true); return literal("true");
            case 'f': out = Json(false); return literal("false");
            case 'n': out = Json(); return literal("null");
            default: return number(out);
        }
    }

    bool object(Json& out, int depth) {
        if (depth > kMaxDepth || !eat('{')) return false;
        Json::Object result;
        skipSpace();
        if (!eat('}')) {
            do {
                skipSpace();
                std::string key;
                if (!string(key)) return false;
                skipSpace();
                Json item;
                if (!eat(':') || !value(item, depth)) return false;
                result.insert_or_assign(std::move(key), std::move(item));
                skipSpace();
            } while (eat(','));
            if (!eat('}')) return false;
        }
        out = Json(std::move(result));
        return true;
    }

    bool array(Json& out, int depth) {
        if (depth > kMaxDepth || !eat('[')) return false;
        Json::Array result;
        skipSpace();
        if (!eat(']')) {
            do {
                Json item;
                if (!value(item, depth)) return false;
                result.push_back(std::move(item));
                skipSpace();
            } while (eat(','));
            if (!eat(']')) return false;
        }
        out = Json(std::move(result));
        return true;
    }

    bool hex4(std::uint32_t& out) {
        if (text_.size() - pos_ < 4) return false;
        const char* first = text_.data() + pos_;
        const auto [end, error] = std::from_chars(first, first + 4, out, 16);
        if (error != std::errc{} || end != first + 4) return false;
        pos_ += 4;
        return true;
    }

    bool unicodeEscape(std::string& out) {
        std::uint32_t code = 0;
        if (!hex4(code) || (code >= 0xDC00 && code <= 0xDFFF)) return false;
        if (code >= 0xD800 && code <= 0xDBFF) {
            std::uint32_t low = 0;
            if (!literal("\\u") || !hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        }
        appendCodePoint(out, code);
        return true;
    }

    bool string(std::string& out) {
        if (!eat('"')) return false;
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') return validUtf8(out);
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= text_.size()) return false;
            switch (text_[pos_++]) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u':
                    if (!unicodeEscape(out)) return false;
                    break;
                default: return false;
            }
        }
        return false;
    }

    bool number(Json& out) {
        const std::size_t start = pos_;
        eat('-');
        if (!eat('0') && !digits()) return false;
        bool whole = true;
        if (eat('.')) {
            whole = false;
            if (!digits()) return false;
        }
        if (eat('e') || eat('E')) {
            whole = false;
            if (!eat('+')) eat('-');
            if (!digits()) return false;
        }
        const char* first = text_.data() + start;
        const char* last = text_.data() + pos_;
        if (whole) {
            std::int64_t n = 0;
            if (std::from_chars(first, last, n).ec == std::errc{}) {
                out = Json(n);
                return true;
            }
        }
        double d = 0;
        if (std::from_chars(first, last, d).ec != std::errc{}) return false;
        out = Json(d);
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
};

}  // namespace

bool Json::asBool(bool fallback) const {
    const bool* b = std::get_if<bool>(&v_);
    return b ? *b : fallback;
}

std::int64_t Json::asInt(std::int64_t fallback) const {
    if (const auto* n = std::get_if<std::int64_t>(&v_)) return *n;
    if (const auto* d = std::get_if<double>(&v_)) {
        // Вне этого диапазона (и для NaN) преобразование не определено.
        if (*d >= -9223372036854775808.0 && *d < 9223372036854775808.0) {
            return static_cast<std::int64_t>(std::llround(*d));
        }
    }
    return fallback;
}

double Json::asDouble(double fallback) const {
    if (const auto* d = std::get_if<double>(&v_)) return *d;
    if (const auto* n = std::get_if<std::int64_t>(&v_)) return static_cast<double>(*n);
    return fallback;
}

std::string Json::asString(std::string_view fallback) const {
    const auto* s = std::get_if<std::string>(&v_);
    return s ? *s : std::string(fallback);
}

const Json::Array& Json::asArray() const {
    static const Array empty;
    const auto* a = std::get_if<Array>(&v_);
    return a ? *a : empty;
}

const Json::Object& Json::asObject() const {
    static const Object empty;
    const auto* o = std::get_if<Object>(&v_);
    return o ? *o : empty;
}

const Json& Json::operator[](std::string_view key) const {
    static const Json null;
    const Object& o = asObject();
    const auto it = o.find(key);
    return it == o.end() ? null : it->second;
}

Json& Json::set(std::string key, Json value) {
    if (!isObject()) v_ = Object{};
    std::get<Object>(v_).insert_or_assign(std::move(key), std::move(value));
    return *this;
}

Json& Json::push(Json value) {
    if (!isArray()) v_ = Array{};
    std::get<Array>(v_).push_back(std::move(value));
    return *this;
}

std::string Json::dump(int indent) const {
    std::string out;
    write(out, *this, indent, 0);
    return out;
}

std::optional<Json> Json::parse(std::string_view text) { return Parser(text).document(); }

}  // namespace sk
