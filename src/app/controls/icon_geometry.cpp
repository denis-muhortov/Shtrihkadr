#include "icon_geometry.h"

#include <d2d1_1.h>
#include <d2d1helper.h>

#include <winrt/base.h>

#include <cstdio>
#include <map>
#include <mutex>
#include <vector>

#include "icon_paths.g.h"
#include "svg_path.h"

namespace sk {
namespace {

consteval bool everyIconHasArt() {
    if (std::size(kIconArt) != kIconCount) return false;
    for (const auto& info : kIcons) {
        bool found = false;
        for (const auto& art : kIconArt) found = found || art.file == info.file;
        if (!found) return false;
    }
    return true;
}
static_assert(everyIconHasArt(), "assets/ui и src/core/ui/icons.h расходятся");

// Записывает геометрию мини-языком контуров XAML.
class PathWriter : public winrt::implements<PathWriter, ID2D1SimplifiedGeometrySink> {
public:
    void __stdcall SetFillMode(D2D1_FILL_MODE mode) noexcept override {
        text_ = mode == D2D1_FILL_MODE_WINDING ? L"F1 " : L"F0 ";
    }
    void __stdcall SetSegmentFlags(D2D1_PATH_SEGMENT) noexcept override {}
    void __stdcall BeginFigure(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN) noexcept override { add(L'M', &p, 1); }
    void __stdcall AddLines(const D2D1_POINT_2F* p, UINT32 count) noexcept override {
        for (UINT32 i = 0; i < count; ++i) add(L'L', p + i, 1);
    }
    void __stdcall AddBeziers(const D2D1_BEZIER_SEGMENT* s, UINT32 count) noexcept override {
        for (UINT32 i = 0; i < count; ++i) {
            const D2D1_POINT_2F p[3] = {s[i].point1, s[i].point2, s[i].point3};
            add(L'C', p, 3);
        }
    }
    void __stdcall EndFigure(D2D1_FIGURE_END) noexcept override { text_ += L"Z "; }
    HRESULT __stdcall Close() noexcept override { return S_OK; }

    std::wstring take() { return std::move(text_); }

private:
    void add(wchar_t command, const D2D1_POINT_2F* points, int count) {
        text_ += command;
        for (int i = 0; i < count; ++i) {
            wchar_t buffer[48];
            // Числа всегда с точкой: swprintf_s с C-локалью процесса, setlocale приложение не вызывает.
            swprintf_s(buffer, L"%s%.3f,%.3f", i ? L" " : L"", points[i].x, points[i].y);
            text_ += buffer;
        }
        text_ += L' ';
    }
    std::wstring text_;
};

ID2D1Factory1* factory() {
    static const winrt::com_ptr<ID2D1Factory1> instance = [] {
        winrt::com_ptr<ID2D1Factory1> f;
        winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory1), f.put_void()));
        return f;
    }();
    return instance.get();
}

winrt::com_ptr<ID2D1PathGeometry> newPath() {
    winrt::com_ptr<ID2D1PathGeometry> path;
    winrt::check_hresult(factory()->CreatePathGeometry(path.put()));
    return path;
}

winrt::com_ptr<ID2D1PathGeometry> partOutline(const IconPart& part, ID2D1StrokeStyle* round) {
    auto source = newPath();
    winrt::com_ptr<ID2D1GeometrySink> sink;
    winrt::check_hresult(source->Open(sink.put()));
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    const bool ok = parseSvgPath(part.path, part.fill, sink.get());
    winrt::check_hresult(sink->Close());
    if (!ok) winrt::throw_hresult(E_INVALIDARG);

    constexpr float kTolerance = 0.01f;
    auto result = newPath();
    winrt::com_ptr<ID2D1GeometrySink> out;
    winrt::check_hresult(result->Open(out.put()));
    out->SetFillMode(D2D1_FILL_MODE_WINDING);
    if (part.fill) winrt::check_hresult(source->Outline(nullptr, kTolerance, out.get()));
    if (part.stroke > 0) winrt::check_hresult(source->Widen(part.stroke, round, nullptr, kTolerance, out.get()));
    winrt::check_hresult(out->Close());
    return result;
}

std::wstring build(std::string_view file, float size) {
    const IconArt* art = nullptr;
    for (const auto& item : kIconArt)
        if (item.file == file) art = &item;
    if (!art) return {};

    winrt::com_ptr<ID2D1StrokeStyle> round;
    winrt::check_hresult(factory()->CreateStrokeStyle(
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                    D2D1_LINE_JOIN_ROUND),
        nullptr, 0, round.put()));

    std::vector<winrt::com_ptr<ID2D1PathGeometry>> outlines;
    std::vector<ID2D1Geometry*> raw;
    for (const auto& part : art->parts) {
        outlines.push_back(partOutline(part, round.get()));
        raw.push_back(outlines.back().get());
    }
    winrt::com_ptr<ID2D1GeometryGroup> group;
    winrt::check_hresult(factory()->CreateGeometryGroup(D2D1_FILL_MODE_WINDING, raw.data(),
                                                        static_cast<UINT32>(raw.size()), group.put()));
    const auto scale = D2D1::Matrix3x2F::Scale(size / 24.0f, size / 24.0f);
    auto writer = winrt::make_self<PathWriter>();
    winrt::check_hresult(group->Outline(scale, 0.005f, writer.get()));
    // Две точки в углах сетки удерживают поле 24 × 24 при растягивании по содержимому.
    wchar_t corners[64];
    swprintf_s(corners, L"M0,0 Z M%.3f,%.3f Z", size, size);
    return writer->take() + corners;
}

}  // namespace

std::wstring iconPathData(Icon icon, float size) {
    static std::mutex mutex;
    static std::map<std::pair<Icon, int>, std::wstring> cache;
    const auto key = std::make_pair(icon, static_cast<int>(size * 10));
    std::scoped_lock lock(mutex);
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    return cache.emplace(key, build(iconInfo(icon).file, size)).first->second;
}

}  // namespace sk
