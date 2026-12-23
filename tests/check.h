#pragma once
// Небольшой каркас тестов без внешних зависимостей.
//   TEST(имя) { CHECK(x == y); CHECK_EQ(a, b); CHECK_NEAR(a, b, eps); }
#include <cmath>
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace sktest {

struct Case { const char* name; const char* file; std::function<void()> body; };
inline std::vector<Case>& cases() { static std::vector<Case> list; return list; }
inline int& failures() { static int count = 0; return count; }
inline int& checks() { static int count = 0; return count; }

struct Register {
    Register(const char* name, const char* file, std::function<void()> body) {
        cases().push_back({name, file, std::move(body)});
    }
};
// Прервать текущий тест: дальнейшие проверки не имеют смысла.
struct Abort {};

inline void report(bool ok, const char* expr, const char* file, int line, const std::string& details = {}) {
    ++checks();
    if (ok) return;
    ++failures();
    std::printf("  ОШИБКА %s:%d: %s%s%s\n", file, line, expr, details.empty() ? "" : " — ", details.c_str());
    std::fflush(stdout);
}

template <class T, class = void> struct Printable : std::false_type {};
template <class T>
struct Printable<T, std::void_t<decltype(std::declval<std::ostringstream&>() << std::declval<const T&>())>>
    : std::true_type {};

template <class T>
std::string show(const T& value) {
    if constexpr (std::is_enum_v<T>) {
        return std::to_string(static_cast<long long>(value));
    } else if constexpr (Printable<T>::value) {
        std::ostringstream out;
        out << value;
        return out.str();
    } else {
        return "<значение>";
    }
}
template <class A, class B>
void equal(const A& a, const B& b, const char* expr, const char* file, int line) {
    const bool ok = a == b;
    report(ok, expr, file, line, ok ? std::string{} : show(a) + " != " + show(b));
}

// argv: [--list] [--exact] [фильтр по части имени]
inline int run(int argc, char** argv) {
    std::string filter;
    bool exact = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--list") {
            for (const auto& c : cases()) std::printf("%s\n", c.name);
            return 0;
        }
        if (arg == "--exact") exact = true;
        if (arg.rfind("--", 0) != 0) filter = arg;
    }
    int ran = 0, failed = 0;
    for (const auto& c : cases()) {
        const std::string name = c.name;
        if (!filter.empty() && (exact ? name != filter : name.find(filter) == std::string::npos)) continue;
        ++ran;
        const int before = failures();
        std::printf("[ ТЕСТ ] %s\n", c.name);
        std::fflush(stdout);
        try {
            c.body();
        } catch (const Abort&) {
        } catch (const std::exception& e) {
            report(false, "неожиданное исключение", c.file, 0, e.what());
        }
        if (failures() != before) { ++failed; std::printf("[ СБОЙ ] %s\n", c.name); }
    }
    std::printf("\nТестов: %d, со сбоями: %d, проверок: %d\n", ran, failed, checks());
    return failed == 0 && ran > 0 ? 0 : 1;
}

}  // namespace sktest

#define SKTEST_CAT2(a, b) a##b
#define SKTEST_CAT(a, b) SKTEST_CAT2(a, b)
#define TEST(name)                                                                              \
    static void SKTEST_CAT(test_, name)();                                                      \
    static const ::sktest::Register SKTEST_CAT(reg_, name)(#name, __FILE__, SKTEST_CAT(test_, name)); \
    static void SKTEST_CAT(test_, name)()
#define CHECK(expr) ::sktest::report(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define CHECK_EQ(a, b) ::sktest::equal((a), (b), #a " == " #b, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, eps)                                                                   \
    ::sktest::report(std::fabs(double(a) - double(b)) <= double(eps), #a " ~ " #b, __FILE__, __LINE__, \
                     ::sktest::show(a) + " vs " + ::sktest::show(b))
#define REQUIRE(expr)                                                       \
    do {                                                                    \
        const bool sk_ok = static_cast<bool>(expr);                         \
        ::sktest::report(sk_ok, #expr, __FILE__, __LINE__);                 \
        if (!sk_ok) throw ::sktest::Abort{};                                \
    } while (false)
