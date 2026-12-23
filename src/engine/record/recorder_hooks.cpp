#include "recorder_hooks.h"

namespace sk {

RecorderHooks& recorderHooks() {
    static RecorderHooks hooks;
    return hooks;
}

}  // namespace sk
