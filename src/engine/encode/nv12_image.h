#pragma once
// Декодированный NV12-сэмпл → Image. Общий код читателя файлов и проверки кодировщика.
#include "../../core/video/image.h"
#include "mf_util.h"

namespace sk {

// type — текущий выходной тип декодера: размер буфера, строка и видимая область.
HRESULT nv12SampleToImage(IMFSample* sample, IMFMediaType* type, Image& out);

}  // namespace sk
