#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace sk {

// Небольшая модель JSON для настроек, истории и списка фрагментов. Строки — UTF-8.
class Json {
public:
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json, std::less<>>;

    Json() : v_(nullptr) {}
    Json(std::nullptr_t) : v_(nullptr) {}
    Json(bool b) : v_(b) {}
    Json(int n) : v_(static_cast<std::int64_t>(n)) {}
    Json(unsigned n) : v_(static_cast<std::int64_t>(n)) {}
    Json(std::int64_t n) : v_(n) {}
    Json(std::uint64_t n) : v_(static_cast<std::int64_t>(n)) {}
    Json(double n) : v_(n) {}
    Json(const char* s) : v_(std::string(s)) {}
    Json(std::string s) : v_(std::move(s)) {}
    Json(std::string_view s) : v_(std::string(s)) {}
    Json(Array a) : v_(std::move(a)) {}
    Json(Object o) : v_(std::move(o)) {}

    static Json array() { return Json(Array{}); }
    static Json object() { return Json(Object{}); }

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(v_); }
    bool isObject() const { return std::holds_alternative<Object>(v_); }
    bool isArray() const { return std::holds_alternative<Array>(v_); }
    bool isString() const { return std::holds_alternative<std::string>(v_); }
    bool isNumber() const {
        return std::holds_alternative<std::int64_t>(v_) || std::holds_alternative<double>(v_);
    }

    // Чтение с запасным значением: чужой тип или отсутствие поля не приводят к ошибке.
    bool asBool(bool fallback = false) const;
    std::int64_t asInt(std::int64_t fallback = 0) const;  // дробное число округляется
    double asDouble(double fallback = 0) const;
    std::string asString(std::string_view fallback = {}) const;
    const Array& asArray() const;    // пустой массив, если тип другой
    const Object& asObject() const;  // пустой объект, если тип другой

    const Json& operator[](std::string_view key) const;  // null, если поля нет
    Json& set(std::string key, Json value);              // делает значение объектом; возвращает *this
    Json& push(Json value);                              // делает значение массивом; возвращает *this

    std::string dump(int indent = 2) const;
    // nullopt при любой синтаксической ошибке, лишнем хвосте или вложенности глубже 64.
    static std::optional<Json> parse(std::string_view text);

    bool operator==(const Json&) const = default;

private:
    std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, Array, Object> v_;
};

}  // namespace sk
