#pragma once
// Наложение разметки и масок в фоне. Предпросмотр и экспорт идут одним путём ShotService::render.
#include <functional>
#include <memory>
#include <vector>

#include "../../core/base/error.h"
#include "../../core/ink/ink_model.h"
#include "../../core/privacy/masks.h"
#include "../../core/video/image.h"

namespace sk {

struct RenderRequest {
    std::shared_ptr<const Image> source;
    std::vector<InkShape> ink;
    std::vector<Mask> masks;
    RectI crop;  // пустая — весь снимок
};
struct RenderOutcome {
    std::shared_ptr<Image> image;  // есть только при успехе
    Error error;
};

void renderInBackground(RenderRequest request, std::function<void(RenderOutcome)> done);
std::wstring renderErrorText(const Error& error);

// Одновременно идёт один расчёт; из накопившихся запросов выполняется только последний.
class PreviewRenderer : public std::enable_shared_from_this<PreviewRenderer> {
public:
    using Done = std::function<void(const RenderRequest&, RenderOutcome)>;
    static std::shared_ptr<PreviewRenderer> create(Done done);

    void request(RenderRequest request);
    void reset();   // другой снимок: запоздавшие результаты отбрасываются
    bool busy() const { return running_; }

private:
    explicit PreviewRenderer(Done done) : done_(std::move(done)) {}
    void start();

    Done done_;
    std::shared_ptr<const RenderRequest> last_;
    bool running_ = false;
    bool pending_ = false;
    unsigned generation_ = 0;
};

}  // namespace sk
