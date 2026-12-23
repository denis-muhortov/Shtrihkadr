#include "pch.h"
#include "editor_preview.h"

#include "../model/app_controller.h"
#include "../model/messages.h"

namespace sk {

void renderInBackground(RenderRequest request, std::function<void(RenderOutcome)> done) {
    ShotService* service = app().shots();
    if (!service) {
        app().post([done = std::move(done)] { done({nullptr, Error{ErrorCode::CaptureFailed}}); });
        return;
    }
    const auto job = std::make_shared<const RenderRequest>(std::move(request));
    const auto outcome = std::make_shared<RenderOutcome>();
    app().background(
        [service, job, outcome] {
            auto result = service->render(*job->source, job->ink, job->masks, job->crop);
            if (result.ok()) outcome->image = std::make_shared<Image>(std::move(*result));
            else outcome->error = result.error();
        },
        [outcome, done = std::move(done)] { done(std::move(*outcome)); });
}

std::wstring renderErrorText(const Error& error) {
    if (error.code == ErrorCode::MaskFailed || error.code == ErrorCode::GraphicsDeviceLost ||
        error.code == ErrorCode::MaskGeometryChanged)
        return errorText(error) + L".";
    return L"Не удалось наложить разметку и маски.";
}

std::shared_ptr<PreviewRenderer> PreviewRenderer::create(Done done) {
    return std::shared_ptr<PreviewRenderer>(new PreviewRenderer(std::move(done)));
}

void PreviewRenderer::request(RenderRequest request) {
    last_ = std::make_shared<const RenderRequest>(std::move(request));
    if (running_) pending_ = true;
    else start();
}

void PreviewRenderer::reset() {
    ++generation_;
    last_.reset();
    running_ = pending_ = false;
}

void PreviewRenderer::start() {
    running_ = true;
    pending_ = false;
    const auto job = last_;
    renderInBackground(*job, [weak = weak_from_this(), job, generation = generation_](RenderOutcome outcome) {
        const auto self = weak.lock();
        if (!self || self->generation_ != generation) return;
        self->running_ = false;
        // Промежуточный результат тоже показывается: при долгом перетаскивании картинка не замирает.
        self->done_(*job, std::move(outcome));
        if (self->generation_ == generation && self->pending_ && !self->running_) self->start();
    });
}

}  // namespace sk
