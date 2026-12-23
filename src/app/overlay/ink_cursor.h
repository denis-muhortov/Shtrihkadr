#pragma once
// Курсоры режима рисования. Перо, маркер и ластик строятся из значков набора.
#include "../../engine/platform/win.h"

#include "../../core/geometry/region_editor.h"
#include "../../core/ink/ink_model.h"

namespace sk {

class InkCursors {
public:
    InkCursors() = default;
    ~InkCursors();
    InkCursors(const InkCursors&) = delete;
    InkCursors& operator=(const InkCursors&) = delete;

    // handle — маркер выделения под указателем (для выделения) либо None.
    HCURSOR forTool(InkTool tool, RegionHandle handle, unsigned dpi);

private:
    void build(unsigned dpi);
    void destroy();

    HCURSOR pen_ = nullptr;
    HCURSOR marker_ = nullptr;
    HCURSOR eraser_ = nullptr;
    unsigned dpi_ = 0;
};

}  // namespace sk
