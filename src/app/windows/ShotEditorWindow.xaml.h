#pragma once
#include "ShotEditorWindow.g.h"

#include "../controls/SkIcon.h"

namespace winrt::Shtrihkadr::implementation {

// Только разметка страницы: поведение — в editor_shot*.cpp.
struct ShotEditorWindow : ShotEditorWindowT<ShotEditorWindow> {
    ShotEditorWindow() = default;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct ShotEditorWindow : ShotEditorWindowT<ShotEditorWindow, implementation::ShotEditorWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
