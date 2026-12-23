#pragma once
#include <memory>
#include <utility>

namespace sk {

// Обработчик XAML или таймера может сработать после разрушения фасада окна: такой вызов пропускается.
class Lifetime {
public:
    template <class F>
    auto wrap(F run) const {
        return [weak = std::weak_ptr<const bool>(token_), run = std::move(run)](auto&&... args) {
            if (!weak.expired()) run(std::forward<decltype(args)>(args)...);
        };
    }
    void end() { token_.reset(); }

private:
    std::shared_ptr<const bool> token_ = std::make_shared<const bool>(true);
};

}  // namespace sk
