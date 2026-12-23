#pragma once
// Общая часть обоих редакторов: модель, инструменты, холст, предпросмотр тем же путём, что и экспорт,
// и рамки поверх картинки.
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "editor_canvas.h"
#include "editor_gesture.h"
#include "editor_preview.h"

namespace sk {

struct SurfaceEvents {
    std::function<void()> changed;                  // модель, выделение или состояние предпросмотра
    std::function<void()> pressed;                  // щелчок по холсту: пора завершить ввод подписи
    std::function<void(PointF)> textRequested;      // щелчок инструментом «Текст»
    std::function<void(std::uint32_t)> textEdit;    // двойной щелчок по подписи
    std::function<void()> viewChanged;
};

class EditorSurface : public std::enable_shared_from_this<EditorSurface> {
public:
    static std::shared_ptr<EditorSurface> create(std::wstring_view automationId, std::wstring_view name);

    SurfaceEvents events;

    EditorCanvas& canvas() { return *canvas_; }
    bool loaded() const { return model_ != nullptr; }
    EditorModel& model() { return *model_; }
    const EditorModel& model() const { return *model_; }
    EditorGesture& gesture() { return *gesture_; }
    EditorTool tool() const { return gesture_ ? gesture_->tool() : EditorTool::Select; }

    void load(std::shared_ptr<const Image> source, MaskSet masks, GeometryKey geometry, EditorTool initial);
    void unload();  // кадр и растр освобождаются
    void setTool(EditorTool tool);
    void update();  // после любого изменения модели или выделения
    void repaint();
    void setShowSource(bool on);
    bool showSource() const { return showSource_; }
    void setLocked(bool on) { locked_ = on; }  // идёт экспорт: холст не принимает правки
    void retry();

    // true — на экране результат наложения всех нынешних слоёв.
    bool upToDate() const;
    const std::optional<Error>& renderError() const { return error_; }
    RenderRequest request(RectI crop) const;

private:
    EditorSurface() = default;
    void build(std::wstring_view automationId, std::wstring_view name);
    void connect();
    void requestPreview();
    void rendered(const RenderRequest& job, RenderOutcome outcome);
    void present();
    bool baked(const InkShape& shape) const;

    std::shared_ptr<EditorCanvas> canvas_;
    std::shared_ptr<PreviewRenderer> renderer_;
    std::unique_ptr<EditorModel> model_;
    std::unique_ptr<EditorGesture> gesture_;
    std::shared_ptr<const Image> source_;
    std::shared_ptr<const Image> result_;  // последний растр с наложенными слоями
    std::vector<InkShape> wantInk_, bakedInk_;
    std::vector<Mask> wantMasks_, bakedMasks_;
    std::optional<Error> error_;
    bool requested_ = false;
    bool showSource_ = false;
    bool locked_ = false;
};

}  // namespace sk
