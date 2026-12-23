#include <cstdio>

#include "../../src/engine/encode/media_types.h"
#include "../../src/engine/platform/win.h"
#include "../check.h"

int main(int argc, char** argv) {
    ::SetConsoleOutputCP(CP_UTF8);
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    sk::MediaFoundationScope media;
    if (media.error()) std::printf("Media Foundation недоступна: %08X\n", static_cast<unsigned>(media.error().native));
    return sktest::run(argc, argv);
}
