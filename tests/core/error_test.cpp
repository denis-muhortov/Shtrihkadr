#include <set>
#include <string>

#include "../../src/core/base/error.h"
#include "../check.h"

using namespace sk;

TEST(error_names_are_unique_latin_and_stable) {
    std::set<std::string> seen;
    for (int i = 0; i <= static_cast<int>(ErrorCode::Busy); ++i) {
        const std::string name = errorName(static_cast<ErrorCode>(i));
        CHECK(!name.empty());
        CHECK(name != "Unknown");
        for (const char c : name) CHECK((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'));
        CHECK(seen.insert(name).second);
    }
    CHECK_EQ(std::string(errorName(ErrorCode::None)), std::string("None"));
    CHECK_EQ(std::string(errorName(ErrorCode::DiskFull)), std::string("DiskFull"));
    CHECK_EQ(std::string(errorName(static_cast<ErrorCode>(999))), std::string("Unknown"));
}
