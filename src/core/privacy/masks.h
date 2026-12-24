#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "../geometry/geometry.h"

namespace sk {

enum class MaskKind : std::uint8_t { Plate, Blur, Pixelate };  // Blur и Pixelate сокрытия не гарантируют

struct Mask {
    std::uint32_t id = 0;
    MaskKind kind = MaskKind::Plate;
    RectI rect;  // координаты источника, физические пиксели
    bool operator==(const Mask&) const = default;
};

// Запас по периметру плашки: закрывает сглаживание текста и округление при масштабировании.
inline constexpr int kPlateMargin = 2;

// Неизменяемый проверенный набор. Кадр можно выдавать, только если его геометрия совпадает с verified.
struct MaskSet {
    std::vector<Mask> masks;
    GeometryKey verified;
    std::uint64_t revision = 0;

    bool active() const { return !masks.empty(); }
    bool operator==(const MaskSet&) const = default;
};

// Главное правило защиты. Без масок допустим любой кадр.
bool framePermitted(const MaskSet& set, const GeometryKey& frame);

// Область плашки с запасом, обрезанная границами источника.
RectI plateRect(const Mask& mask, SizeI source);

// Плашка в координатах уменьшенного кадра. Округление всегда наружу, чтобы край не раскрылся.
RectI plateInOutput(const Mask& mask, SizeI source, const RectI& content);

// Участок, добавленный кнопкой: по центру видимой части, следующий чуть ниже, чтобы они не легли один на другой.
RectI newMaskRect(const RectI& visible, std::size_t count);
// Соседний участок по кругу для выбора с клавиатуры; direction: 1 или -1. 0 — участков нет.
std::uint32_t stepMask(const std::vector<Mask>& masks, std::uint32_t selected, int direction);

// Черновик правки. Пока apply() не вызван, действует прежний набор.
class MaskEditor {
public:
    MaskEditor(MaskSet current, GeometryKey geometry);

    const std::vector<Mask>& draft() const { return draft_; }
    const MaskSet& effective() const { return current_; }

    std::uint32_t add(MaskKind kind, RectI rect);  // 0, если пересечение с источником пустое
    bool update(std::uint32_t id, RectI rect);
    bool setKind(std::uint32_t id, MaskKind kind);
    bool remove(std::uint32_t id);
    void removeAll();  // интерфейс обязан запросить подтверждение
    std::optional<std::uint32_t> hitTest(PointI p) const;  // верхняя маска под точкой
    bool changed() const;

    MaskSet apply();  // подтверждает геометрию и увеличивает revision

private:
    MaskSet current_;
    GeometryKey geometry_;
    std::vector<Mask> draft_;
    std::uint32_t nextId_ = 1;
};

// Привязка масок ролика и источник отдельного снимка — для решения об экспорте.
struct ShotOrigin {
    enum class Kind : std::uint8_t { CurrentFrame, Monitor, Region, Window } kind = Kind::CurrentFrame;
    std::uint64_t monitor = 0;  // устойчивый идентификатор монитора; 0 для окна
    RectI onMonitor;            // участок в координатах монитора (для Monitor — весь монитор)
};
struct VideoOrigin {
    enum class Kind : std::uint8_t { None, Monitor, Region, Window } kind = Kind::None;
    std::uint64_t monitor = 0;
    RectI onMonitor;
    GeometryKey current{};  // геометрия источника сейчас; пустой размер — неизвестна
};

enum class ShotRule : std::uint8_t {
    ExportNow,          // масок нет либо это текущий кадр с применёнными масками
    ReviewWithMasks,    // маски перенесены однозначно, нужно подтверждение итога
    ReviewFromScratch,  // привязка неоднозначна: «Маски нужно проверить заново»
};
struct ShotDecision {
    ShotRule rule = ShotRule::ExportNow;
    std::vector<Mask> masks;  // уже в координатах снимка
};
ShotDecision decideShot(const MaskSet& videoMasks, const VideoOrigin& video, const ShotOrigin& shot);

// Последний рубеж: закрасить плашки прямо в BGRA-буфере перед кодированием или PNG.
void enforcePlates(std::uint8_t* bgra, int stride, SizeI frame, const std::vector<RectI>& plates);
inline constexpr std::uint32_t kPlateColor = 0xFF1C2B2A;  // ARGB

}  // namespace sk
