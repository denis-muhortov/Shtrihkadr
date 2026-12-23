// Композитор на искусственном кадре: сетка клеток из своей текстуры, без окон и захвата.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "../../src/engine/capture/gpu_lock.h"
#include "../../src/engine/render/compositor.h"
#include "../check.h"

namespace {

using namespace sk;

constexpr std::uint32_t kSecret = 0xFFFF00FF;  // этого цвета нет ни в сетке, ни в наложениях
constexpr std::uint32_t kCells[] = {0xFF2878C8, 0xFF3CB45A, 0xFFE6C83C, 0xFF141414, 0xFFF0F0F0, 0xFFC85A28};
constexpr int kCell = 16;

std::uint32_t pixel(const Image& image, int x, int y) {
    const std::uint8_t* p = image.row(y) + static_cast<std::size_t>(x) * 4;
    return (std::uint32_t{p[3]} << 24) | (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[1]} << 8) | p[0];
}

void paint(Image& image, const RectI& area, std::uint32_t argb) {
    for (int y = area.y; y < area.bottom(); ++y) {
        for (int x = area.x; x < area.right(); ++x) {
            std::uint8_t* p = image.row(y) + static_cast<std::size_t>(x) * 4;
            for (int c = 0; c < 4; ++c) p[c] = static_cast<std::uint8_t>(argb >> (8 * c));
        }
    }
}

Image grid(SizeI size) {
    Image image(size);
    for (int y = 0; y < size.h; ++y) {
        for (int x = 0; x < size.w; ++x) {
            paint(image, {x, y, 1, 1}, kCells[static_cast<std::size_t>((x / kCell + 2 * (y / kCell)) % 6)]);
        }
    }
    return image;
}

bool similar(std::uint32_t a, std::uint32_t b, int tolerance) {
    for (int shift = 0; shift < 24; shift += 8) {
        const int left = static_cast<int>((a >> shift) & 0xFF), right = static_cast<int>((b >> shift) & 0xFF);
        if (std::abs(left - right) > tolerance) return false;
    }
    return true;
}

// Пиксели, где угадывается секретный цвет, в том числе смешанный фильтром с соседями.
int secretPixels(const Image& image) {
    int count = 0;
    for (int y = 0; y < image.size.h; ++y) {
        for (int x = 0; x < image.size.w; ++x) {
            const std::uint32_t p = pixel(image, x, y);
            if (((p >> 16) & 0xFF) > 170 && ((p >> 8) & 0xFF) < 60 && (p & 0xFF) > 170) ++count;
        }
    }
    return count;
}

// Число пикселей области, отличающихся от образца цвета.
int otherThan(const Image& image, const RectI& area, std::uint32_t argb) {
    int count = 0;
    for (int y = area.y; y < area.bottom(); ++y) {
        for (int x = area.x; x < area.right(); ++x) count += pixel(image, x, y) == argb ? 0 : 1;
    }
    return count;
}

// Различия двух картинок одного размера внутри и вне прямоугольника.
std::pair<int, int> differences(const Image& a, const Image& b, const RectI& area) {
    int inside = 0, outside = 0;
    for (int y = 0; y < a.size.h; ++y) {
        for (int x = 0; x < a.size.w; ++x) {
            if (pixel(a, x, y) == pixel(b, x, y)) continue;
            if (area.contains(PointI{x, y})) ++inside;
            else ++outside;
        }
    }
    return {inside, outside};
}

struct Stage {
    std::shared_ptr<GraphicsDevice> device;
    std::unique_ptr<Compositor> compositor;

    static Stage* get() {
        static Stage stage = [] {
            Stage s;
            auto device = GraphicsDevice::create();
            if (!device) return s;
            s.device = std::move(device).value();
            auto compositor = Compositor::create(s.device);
            if (compositor) s.compositor = std::move(compositor).value();
            return s;
        }();
        if (!stage.device) {
            std::printf("  ПРОПУСК: не удалось создать устройство Direct3D\n");
            return nullptr;
        }
        // Устройство есть, а композитора нет — это уже ошибка, а не отсутствие оборудования.
        REQUIRE(stage.compositor != nullptr);
        return &stage;
    }

    SourceFrame frame(const Image& image) const {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(image.size.w);
        desc.Height = static_cast<UINT>(image.size.h);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = image.bgra.data();
        data.SysMemPitch = static_cast<UINT>(image.stride());
        SourceFrame result;
        const HRESULT hr = device->d3d->CreateTexture2D(&desc, &data, result.texture.put());
        REQUIRE(SUCCEEDED(hr));
        result.geometry = {image.size, 96, Rotation::Deg0};
        result.sequence = 1;
        return result;
    }
};

Scene withMasks(std::vector<Mask> masks, SizeI source) {
    auto set = std::make_shared<MaskSet>();
    set->masks = std::move(masks);
    set->verified = {source, 96, Rotation::Deg0};
    set->revision = 1;
    Scene scene;
    scene.masks = std::move(set);
    return scene;
}

InkShape line(PointF from, PointF to, std::uint32_t color, float width) {
    InkShape shape;
    shape.id = 1;
    shape.tool = InkTool::Line;
    shape.style.color = color;
    shape.style.width = width;
    shape.points = {from, to};
    return shape;
}

std::shared_ptr<const CursorImage> squareCursor(std::uint64_t key, bool inverting) {
    auto cursor = std::make_shared<CursorImage>();
    cursor->key = key;
    cursor->size = {12, 12};
    cursor->bgra.assign(12 * 12 * 4, 0);
    if (inverting) {
        cursor->inverted.assign(12 * 12, 1);
    } else {
        for (std::size_t i = 0; i < 12 * 12; ++i) {
            cursor->bgra[i * 4 + 1] = 0xFF;  // чистый зелёный
            cursor->bgra[i * 4 + 3] = 0xFF;
        }
    }
    return cursor;
}

Scene withCursor(std::shared_ptr<const CursorImage> image, PointF at) {
    Scene scene;
    scene.pointer.inside = true;
    scene.pointer.at = at;
    scene.pointer.image = std::move(image);
    return scene;
}

}  // namespace

TEST(compositor_keeps_source_pixels) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const Image source = grid({160, 96});
    const SourceFrame frame = stage->frame(source);
    const auto read = stage->compositor->readSource(frame);
    REQUIRE(read.ok());
    CHECK(read->bgra == source.bgra);
    const auto shot = stage->compositor->composeShot(frame, Scene{});
    REQUIRE(shot.ok());
    CHECK(shot->bgra == source.bgra);
}

TEST(compositor_plate_covers_scaled_video) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const SizeI size{320, 200};
    Image source = grid(size);
    const Mask mask{1, MaskKind::Plate, {65, 43, 101, 57}};
    paint(source, mask.rect, kSecret);
    const SourceFrame frame = stage->frame(source);
    const Scene scene = withMasks({mask}, size);

    const SizeI contents[] = {{320, 200}, {256, 160}, {160, 100}, {119, 75}, {96, 60}};
    for (const SizeI content : contents) {
        const OutputLayout layout{{content.w + content.w % 2, content.h + content.h % 2}, {0, 0, content.w, content.h}};
        Image output;
        const Error error = stage->compositor->composeVideo(frame, scene, layout, output);
        REQUIRE(!error);
        CHECK(output.size == layout.frame);
        CHECK_EQ(otherThan(output, plateInOutput(mask, size, layout.content), kPlateColor), 0);
        CHECK_EQ(secretPixels(output), 0);
    }

    const auto shot = stage->compositor->composeShot(frame, scene);
    REQUIRE(shot.ok());
    CHECK_EQ(otherThan(shot.value(), plateRect(mask, size), kPlateColor), 0);
    CHECK_EQ(secretPixels(shot.value()), 0);

    // Та же картинка из памяти, как в редакторе снимка.
    const auto edited = stage->compositor->composeShot(source, frame.geometry, scene);
    REQUIRE(edited.ok());
    CHECK(edited->bgra == shot->bgra);
}

TEST(compositor_refuses_unverified_geometry) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const Image source = grid({128, 96});
    const SourceFrame frame = stage->frame(source);
    const Scene scene = withMasks({{1, MaskKind::Plate, {10, 10, 20, 20}}}, {130, 96});
    const OutputLayout layout{{128, 96}, {0, 0, 128, 96}};

    Image output;
    CHECK(stage->compositor->composeVideo(frame, scene, layout, output).code == ErrorCode::MaskGeometryChanged);
    CHECK(output.empty());
    CHECK(stage->compositor->composeShot(frame, scene).error().code == ErrorCode::MaskGeometryChanged);
    CHECK(stage->compositor->composeShot(source, frame.geometry, scene).error().code ==
          ErrorCode::MaskGeometryChanged);

    // Заявленная геометрия совпала с проверенной, но сама картинка другого размера.
    SourceFrame lying = frame;
    lying.geometry.size = {130, 96};
    CHECK(stage->compositor->composeShot(lying, scene).error().code == ErrorCode::MaskGeometryChanged);
}

TEST(compositor_draws_ink_text_and_pointer_effects) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const Image source = grid({240, 160});
    const SourceFrame frame = stage->frame(source);
    Scene scene;
    InkShape marker = line({20, 130}, {200, 130}, 0xFFFF0000, 16);
    marker.tool = InkTool::Marker;
    InkShape text;
    text.id = 2;
    text.tool = InkTool::Text;
    text.style.color = 0xFFFFFFFF;
    text.style.fontSize = 28;
    text.points = {{120, 20}};
    text.text = L"Проба";
    scene.ink = std::make_shared<const std::vector<InkShape>>(
        std::vector<InkShape>{line({8, 40}, {100, 40}, 0xFFFF0000, 6), marker, text});
    scene.pointer.rings = {{{60, 90}, false, 0.2f}};
    scene.pointer.hint = L"Ctrl+C";
    scene.pointer.hintOpacity = 1;
    scene.pointerStyle.clicks = true;
    scene.pointerStyle.hints = true;

    const auto shot = stage->compositor->composeShot(frame, scene);
    REQUIRE(shot.ok());
    CHECK(similar(pixel(shot.value(), 50, 40), 0xFFFF0000, 3));
    // Маркер полупрозрачный: цвет смешан с клеткой под ним.
    CHECK_EQ(pixel(source, 150, 130), 0xFF3CB45Au);
    CHECK(similar(pixel(shot.value(), 150, 130), 0xFF8A6C36, 8));
    CHECK(differences(shot.value(), source, {120, 20, 100, 40}).first > 50);   // подпись
    CHECK(differences(shot.value(), source, {36, 66, 48, 48}).first > 40);     // кольцо
    CHECK(differences(shot.value(), source, {18, 102, 60, 16}).first > 500);   // подсказка выше маркера
}

TEST(compositor_layer_order) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const SizeI size{160, 120};
    const Image source = grid(size);
    const SourceFrame frame = stage->frame(source);

    Scene scene = withCursor(squareCursor(1001, false), {40, 40});
    scene.ink = std::make_shared<const std::vector<InkShape>>(
        std::vector<InkShape>{line({20, 46}, {120, 46}, 0xFFFF0000, 4)});
    const Mask mask{1, MaskKind::Plate, {90, 30, 20, 32}};
    scene.masks = withMasks({mask}, size).masks;

    const auto shot = stage->compositor->composeShot(frame, scene);
    REQUIRE(shot.ok());
    CHECK(similar(pixel(shot.value(), 45, 42), 0xFF00FF00, 2));  // курсор поверх кадра
    CHECK(similar(pixel(shot.value(), 45, 46), 0xFFFF0000, 3));  // рисунок поверх курсора
    CHECK_EQ(pixel(shot.value(), 100, 46), kPlateColor);      // плашка поверх рисунка

    // Ореол меняет кадр вокруг указателя.
    Scene halo = withCursor(nullptr, {60, 80});
    halo.pointerStyle.halo = true;
    const auto lit = stage->compositor->composeShot(frame, halo);
    REQUIRE(lit.ok());
    CHECK(pixel(lit.value(), 60, 80) != pixel(source, 60, 80));
    CHECK_EQ(pixel(lit.value(), 140, 10), pixel(source, 140, 10));
}

// Эффект рядом с плашкой читает соседние пиксели, но скрытое под ней содержимое наружу не выносит.
TEST(compositor_effects_do_not_spread_plate_content) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const SizeI size{200, 120};
    const Mask plate{1, MaskKind::Plate, {80, 40, 40, 40}};
    for (const MaskKind kind : {MaskKind::Blur, MaskKind::Pixelate}) {
        // Поля вплотную к плашке справа и с перекрытием слева.
        const Mask near1{2, kind, {122, 30, 60, 60}};
        const Mask near2{3, kind, {20, 30, 66, 60}};
        const Scene scene = withMasks({plate, near1, near2}, size);
        Image first(size), second(size);
        paint(first, {0, 0, size.w, size.h}, 0xFFFFFFFF);
        second = first;
        paint(second, plate.rect, 0xFF000000);  // отличается только то, что под плашкой
        const auto a = stage->compositor->composeShot(stage->frame(first), scene);
        const auto b = stage->compositor->composeShot(stage->frame(second), scene);
        REQUIRE(a.ok() && b.ok());
        CHECK(a->bgra == b->bgra);
        CHECK_EQ(otherThan(b.value(), plateRect(plate, size), kPlateColor), 0);
    }
}

TEST(compositor_inverting_cursor) {
    Stage* stage = Stage::get();
    if (!stage) return;
    Image source({64, 64});
    paint(source, {0, 0, 64, 64}, 0xFF204060);
    const SourceFrame frame = stage->frame(source);
    const auto shot = stage->compositor->composeShot(frame, withCursor(squareCursor(1002, true), {20, 20}));
    REQUIRE(shot.ok());
    CHECK(similar(pixel(shot.value(), 25, 25), 0xFFDFBF9F, 2));
    CHECK_EQ(pixel(shot.value(), 10, 10), 0xFF204060u);
}

TEST(compositor_odd_size_padding) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const Image source = grid({161, 99});
    const SourceFrame frame = stage->frame(source);
    const OutputLayout layout = computeOutput(source.size, SizeProfile::Source);
    CHECK(layout.frame == (SizeI{162, 100}));
    Image output;
    REQUIRE(!stage->compositor->composeVideo(frame, Scene{}, layout, output));
    int wrong = 0;
    for (int y = 0; y < source.size.h; ++y) {
        for (int x = 0; x < source.size.w; ++x) wrong += pixel(output, x, y) == pixel(source, x, y) ? 0 : 1;
    }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(otherThan(output, {161, 0, 1, 100}, kNeutralFill), 0);
    CHECK_EQ(otherThan(output, {0, 99, 162, 1}, kNeutralFill), 0);

    // Уменьшившийся источник вписывается по центру прежнего кадра, поля нейтральные.
    const OutputLayout smaller{{200, 140}, fitInside(source.size, {200, 140})};
    REQUIRE(!stage->compositor->composeVideo(frame, Scene{}, smaller, output));
    CHECK(output.size == (SizeI{200, 140}));
    CHECK_EQ(otherThan(output, {0, 0, 200, smaller.content.y}, kNeutralFill), 0);
    CHECK_EQ(otherThan(output, {0, 0, smaller.content.x, 140}, kNeutralFill), 0);
}

TEST(compositor_effects_stay_inside_rect) {
    Stage* stage = Stage::get();
    if (!stage) return;
    const SizeI size{192, 128};
    const Image source = grid(size);
    const SourceFrame frame = stage->frame(source);
    const RectI area{40, 24, 90, 70};
    const int pixels = area.w * area.h;
    for (const MaskKind kind : {MaskKind::Blur, MaskKind::Pixelate}) {
        const auto shot = stage->compositor->composeShot(frame, withMasks({{1, kind, area}}, size));
        REQUIRE(shot.ok());
        const auto [inside, outside] = differences(shot.value(), source, area);
        CHECK(inside > pixels / 4);
        CHECK_EQ(outside, 0);
    }
}

TEST(compositor_downscale_memory_image) {
    Image source({200, 100});
    paint(source, {0, 0, 100, 100}, 0xFF000000);
    paint(source, {100, 0, 100, 100}, 0xFFFFFFFF);
    const Image half = downscale(source, {50, 50});
    CHECK(half.size == (SizeI{50, 25}));
    REQUIRE(!half.empty());
    CHECK_EQ(pixel(half, 0, 0), 0xFF000000u);
    CHECK_EQ(pixel(half, 49, 24), 0xFFFFFFFFu);
    const Image one = downscale(source, {1, 1});
    CHECK(one.size == (SizeI{1, 1}));
    REQUIRE(!one.empty());
    CHECK(similar(pixel(one, 0, 0), 0xFF808080, 1));
    CHECK(downscale(source, {400, 400}).bgra == source.bgra);  // не увеличивает
    CHECK(downscale(Image{}, {10, 10}).empty());
}
