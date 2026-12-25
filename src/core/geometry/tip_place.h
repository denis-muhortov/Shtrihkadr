#pragma once
#include "geometry.h"

namespace sk {

// Место подсказки. element — то, к чему она относится; avoid содержит element и по возможности тоже не
// закрывается (вся карточка панели); work — рабочая область монитора; gap — зазор. Физические пиксели.
// Сначала над avoid, затем под ним, потом так же у самого элемента и по бокам от него.
RectI placeTip(const RectI& element, const RectI& avoid, SizeI tip, const RectI& work, int gap);

}  // namespace sk
