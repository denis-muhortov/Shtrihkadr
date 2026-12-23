#pragma once
#include "MaskEditorWindow.g.h"

#include "../controls/SkIcon.h"

namespace winrt::Shtrihkadr::implementation {

// Только разметка страницы: поведение — в editor_mask*.cpp.
struct MaskEditorWindow : MaskEditorWindowT<MaskEditorWindow> {
    MaskEditorWindow() = default;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct MaskEditorWindow : MaskEditorWindowT<MaskEditorWindow, implementation::MaskEditorWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
