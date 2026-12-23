#include "svg_path.h"

#include <cwchar>
#include <cwctype>
#include <string>

namespace sk {
namespace {

class Reader {
public:
    explicit Reader(std::wstring_view data) : data_(data) {}

    bool command(wchar_t& out) {
        skip();
        if (pos_ < data_.size() && std::iswalpha(data_[pos_])) {
            out = data_[pos_++];
            return true;
        }
        return false;
    }
    bool number(float& out) {
        skip();
        std::size_t end = pos_;
        if (end < data_.size() && (data_[end] == L'-' || data_[end] == L'+')) ++end;
        bool digits = false, dot = false;
        while (end < data_.size()) {
            const wchar_t c = data_[end];
            if (c >= L'0' && c <= L'9') digits = true;
            else if (c == L'.' && !dot) dot = true;
            else break;
            ++end;
        }
        if (!digits) return false;
        out = std::wcstof(std::wstring(data_.substr(pos_, end - pos_)).c_str(), nullptr);
        pos_ = end;
        return true;
    }
    bool atNumber() {
        skip();
        return pos_ < data_.size() && !std::iswalpha(data_[pos_]);
    }
    bool done() {
        skip();
        return pos_ >= data_.size();
    }

private:
    void skip() {
        while (pos_ < data_.size() && (std::iswspace(data_[pos_]) || data_[pos_] == L',')) ++pos_;
    }
    std::wstring_view data_;
    std::size_t pos_ = 0;
};

}  // namespace

bool parseSvgPath(std::wstring_view data, bool filled, ID2D1GeometrySink* sink) {
    Reader in(data);
    D2D1_POINT_2F at{}, start{};
    D2D1_POINT_2F control{};    // вторая опора последней кубической кривой, нужна для S
    bool afterCubic = false;
    bool open = false;
    wchar_t command = 0;
    const auto begin = filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW;
    const auto finish = [&](D2D1_FIGURE_END end) {
        if (open) sink->EndFigure(end);
        open = false;
    };
    while (!in.done()) {
        if (!in.atNumber()) {
            if (!in.command(command)) return false;
        } else if (command == 0) {
            return false;
        }
        const bool relative = std::iswlower(command) != 0;
        const D2D1_POINT_2F base = relative ? at : D2D1_POINT_2F{};
        const auto point = [&](D2D1_POINT_2F& p) {
            if (!in.number(p.x) || !in.number(p.y)) return false;
            p.x += base.x;
            p.y += base.y;
            return true;
        };
        const auto ensure = [&] {
            if (!open) { sink->BeginFigure(at, begin); open = true; }
        };
        const wchar_t kind = static_cast<wchar_t>(std::towupper(command));
        switch (kind) {
        case L'M': {
            D2D1_POINT_2F p{};
            if (!point(p)) return false;
            finish(D2D1_FIGURE_END_OPEN);
            at = start = p;
            ensure();
            command = relative ? L'l' : L'L';  // следующие пары координат — линии
            break;
        }
        case L'L': {
            D2D1_POINT_2F p{};
            if (!point(p)) return false;
            ensure();
            sink->AddLine(p);
            at = p;
            break;
        }
        case L'H': case L'V': {
            float v = 0;
            if (!in.number(v)) return false;
            ensure();
            if (kind == L'H') at.x = v + base.x; else at.y = v + base.y;
            sink->AddLine(at);
            break;
        }
        case L'C': {
            D2D1_BEZIER_SEGMENT s{};
            if (!point(s.point1) || !point(s.point2) || !point(s.point3)) return false;
            ensure();
            sink->AddBezier(s);
            control = s.point2;
            at = s.point3;
            break;
        }
        case L'S': {
            // Первая опора — отражение предыдущей, если перед S была кубическая кривая.
            D2D1_BEZIER_SEGMENT s{at, {}, {}};
            if (afterCubic) s.point1 = {2 * at.x - control.x, 2 * at.y - control.y};
            if (!point(s.point2) || !point(s.point3)) return false;
            ensure();
            sink->AddBezier(s);
            control = s.point2;
            at = s.point3;
            break;
        }
        case L'Q': {
            D2D1_QUADRATIC_BEZIER_SEGMENT s{};
            if (!point(s.point1) || !point(s.point2)) return false;
            ensure();
            sink->AddQuadraticBezier(s);
            at = s.point2;
            break;
        }
        case L'A': {
            float rx = 0, ry = 0, angle = 0, large = 0, sweep = 0;
            D2D1_POINT_2F p{};
            if (!in.number(rx) || !in.number(ry) || !in.number(angle) || !in.number(large) || !in.number(sweep) ||
                !point(p))
                return false;
            ensure();
            sink->AddArc({p, {rx, ry}, angle,
                          sweep != 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                          large != 0 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL});
            at = p;
            break;
        }
        case L'Z':
            finish(D2D1_FIGURE_END_CLOSED);
            at = start;
            command = 0;
            break;
        default:
            return false;
        }
        afterCubic = kind == L'C' || kind == L'S';
    }
    finish(D2D1_FIGURE_END_OPEN);
    return true;
}

}  // namespace sk
