#pragma once
#include <optional>

#include "geometry.h"

namespace sk {

// Место подсказки. element — то, к чему она относится; avoid содержит element и по возможности тоже не
// закрывается (вся карточка панели); work — рабочая область монитора; gap — зазор. Физические пиксели.
// Сначала над avoid, затем под ним, потом так же у самого элемента и по бокам от него.
RectI placeTip(const RectI& element, const RectI& avoid, SizeI tip, const RectI& work, int gap);

// Для строки или кнопки высокой карточки card: сбоку от карточки, вровень с элементом. Над элементом подсказка закрыла
// бы соседние строки и вкладки. Пусто — сбоку места нет.
std::optional<RectI> placeTipBeside(const RectI& row, const RectI& card, SizeI tip, const RectI& work, int gap);

}  // namespace sk
