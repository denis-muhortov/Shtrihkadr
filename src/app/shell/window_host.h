#pragma once
#include <memory>

#include "../model/app_controller.h"

namespace sk {

// Собирает окна приложения. Единственное место, где контроллер встречается с XAML-классами.
std::unique_ptr<AppWindows> createWindowHost();

}  // namespace sk
