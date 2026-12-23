#pragma once
#include <optional>
#include <string>

#include "../model/app_controller.h"

namespace sk::picker {

// Область видео: живое выделение и память о последней рамке до выхода из программы.
void rememberRegion(const CaptureTarget& target);           // любой источник; не область — пропускается
std::optional<AppWindows::RegionChoice> lastRegion();       // пусто, если экран исчез или изменился
void pickRegion();                                          // выбранное становится источником
void useLastRegion();
void focusPanel();

}  // namespace sk::picker
