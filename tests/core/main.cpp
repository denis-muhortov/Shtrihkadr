#ifdef _WIN32
#include <windows.h>
#endif

#include "../check.h"

int main(int argc, char** argv) {
#ifdef _WIN32
    ::SetConsoleOutputCP(CP_UTF8);
#endif
    return sktest::run(argc, argv);
}
