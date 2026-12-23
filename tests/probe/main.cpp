// Разбор готового ролика для сценариев приёмки (scripts/ci/ui-acceptance.ps1): что на самом деле видно и слышно.
// media_probe.exe ролик.mp4 [--area x,y,w,h,RRGGBB[,допуск]] [--tone Гц] [--frame секунда,файл.png] [--seek секунда]
//                 [--beep Гц] ...
// Ответ — JSON в стандартном выводе. Участок совпал, если весь он (сетка 5 × 5 точек) нужного цвета.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <numbers>
#include <string>
#include <vector>

#include "../../src/engine/encode/media_reader.h"
#include "../../src/engine/encode/media_types.h"
#include "../../src/engine/platform/win.h"
#include "../../src/engine/shot/image_file.h"

namespace {

constexpr double kStep = 0.1;  // окно анализа звука, секунды
constexpr int kRate = 48000;

double seconds(sk::Ticks at) { return static_cast<double>(at) / static_cast<double>(sk::kTicksPerSecond); }

struct Area {
    sk::RectI rect;
    int color[3]{};  // B, G, R
    int tolerance = 18;
    int match = 0, miss = 0;
    double firstMatch = -1, lastMatch = -1, firstMiss = -1, lastMiss = -1;
    int missed[3]{};  // цвет в середине участка на первом несовпавшем кадре

    bool covers(const sk::Image& image) const {
        for (int i = 0; i < 25; ++i) {
            const int x = rect.x + (i % 5) * (rect.w - 1) / 4, y = rect.y + (i / 5) * (rect.h - 1) / 4;
            if (x < 0 || y < 0 || x >= image.size.w || y >= image.size.h) return false;
            const std::uint8_t* pixel = image.row(y) + x * 4;
            for (int c = 0; c < 3; ++c)
                if (std::abs(pixel[c] - color[c]) > tolerance) return false;
        }
        return true;
    }
    void add(const sk::Image& image, double at) {
        const bool on = covers(image);
        if (on && !lit) onsets.push_back(at);
        lit = on;
        if (on) {
            if (match++ == 0) firstMatch = at;
            lastMatch = at;
            return;
        }
        const int x = rect.x + rect.w / 2, y = rect.y + rect.h / 2;
        if (miss++ == 0) {
            firstMiss = at;
            if (x >= 0 && y >= 0 && x < image.size.w && y < image.size.h)
                for (int c = 0; c < 3; ++c) missed[c] = image.row(y)[x * 4 + c];
        }
        lastMiss = at;
    }
    bool lit = false;
    std::vector<double> onsets;  // моменты, когда участок стал нужного цвета
};

struct Frame {
    double at = 0;
    std::wstring file;
    bool saved = false;
};

// Кадр, найденный перемоткой, обязан совпасть с тем же кадром последовательного прохода.
struct Seek {
    double at = 0;
    double best = 1;  // дальше секунды от нужного момента кадр не годится
    sk::Image expected;
};

struct Request {
    std::wstring file;
    std::vector<Area> areas;
    std::vector<int> tones;
    std::vector<Frame> frames;
    std::vector<Seek> seeks;
    int beep = 0;
};

bool parse(int argc, wchar_t** argv, Request& request) {
    if (argc < 2) return false;
    request.file = argv[1];
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::wstring name = argv[i];
        const wchar_t* value = argv[i + 1];
        if (name == L"--area") {
            Area area;
            unsigned rgb = 0;
            const int count = swscanf_s(value, L"%d,%d,%d,%d,%x,%d", &area.rect.x, &area.rect.y, &area.rect.w,
                                           &area.rect.h, &rgb, &area.tolerance);
            if (count < 5 || area.rect.empty()) return false;
            for (int c = 0; c < 3; ++c) area.color[c] = static_cast<int>(rgb >> (8 * c) & 0xFF);
            request.areas.push_back(area);
        } else if (name == L"--tone") {
            request.tones.push_back(static_cast<int>(std::wcstol(value, nullptr, 10)));
        } else if (name == L"--frame") {
            wchar_t* rest = nullptr;
            const double at = std::wcstod(value, &rest);
            if (!rest || *rest != L',') return false;
            request.frames.push_back({at, rest + 1, false});
        } else if (name == L"--seek") {
            Seek seek;
            seek.at = std::wcstod(value, nullptr);
            request.seeks.push_back(std::move(seek));
        } else if (name == L"--beep") {
            request.beep = static_cast<int>(std::wcstol(value, nullptr, 10));
        } else {
            return false;
        }
    }
    return argc % 2 == 0;
}

// Громкость окна целиком (hz == 0) или амплитуда одного тона: алгоритм Гёрцеля.
double level(const std::vector<float>& stereo, std::size_t from, std::size_t count, int hz) {
    double energy = 0, s1 = 0, s2 = 0;
    const double k = 2 * std::cos(2 * std::numbers::pi * hz / kRate);
    for (std::size_t i = from; i < from + count; ++i) {
        const double sample = (static_cast<double>(stereo[i * 2]) + stereo[i * 2 + 1]) / 2;
        energy += sample * sample;
        const double s = sample + k * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    const double n = static_cast<double>(count);
    return hz == 0 ? std::sqrt(energy / n) : 2 * std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - k * s1 * s2)) / n;
}

void printLevels(const char* name, const std::vector<float>& stereo, int hz) {
    std::printf("\"%s\":[", name);
    const auto window = static_cast<std::size_t>(kRate * kStep);
    const std::size_t total = stereo.size() / 2 / window;
    for (std::size_t i = 0; i < total; ++i)
        std::printf("%s%.4f", i ? "," : "", level(stereo, i * window, window, hz));
    std::printf("]");
}

// Начала импульсов тона по окнам 10 мс. Провал внутри импульса не считается новым началом.
void printBeeps(const std::vector<float>& stereo, int hz) {
    std::printf("\"beeps\":[");
    const auto slice = static_cast<std::size_t>(kRate / 100);
    bool loud = false;
    double previous = -1;
    for (std::size_t i = 0; hz && i + slice <= stereo.size() / 2; i += slice) {
        const bool high = level(stereo, i, slice, hz) > 0.1;
        const double at = static_cast<double>(i) / kRate;
        if (high && !loud && (previous < 0 || at - previous > 0.5)) {
            std::printf("%s%.2f", previous < 0 ? "" : ",", at);
            previous = at;
        }
        loud = high;
    }
    std::printf("]");
}

// Перемотка к каждому запрошенному моменту и побайтное сравнение с кадром из прохода.
void printSeeks(const Request& request) {
    std::printf("\"seeks\":[");
    for (std::size_t i = 0; i < request.seeks.size(); ++i) {
        const Seek& s = request.seeks[i];
        const auto got =
            sk::readFrameAt(request.file, static_cast<sk::Ticks>(s.at * static_cast<double>(sk::kTicksPerSecond)));
        bool same = got.ok() && !s.expected.empty() && got->size.w == s.expected.size.w &&
                    got->size.h == s.expected.size.h;
        for (int y = 0; same && y < s.expected.size.h; ++y)
            same = std::memcmp(got->row(y), s.expected.row(y), static_cast<std::size_t>(s.expected.stride())) == 0;
        std::printf("%s{\"same\":%s}", i ? "," : "", same ? "true" : "false");
    }
    std::printf("]");
}

int failed(const char* step, const sk::Error& error) {
    std::printf("{\"ok\":false,\"step\":\"%s\",\"code\":%d,\"native\":\"0x%08X\"}\n", step, static_cast<int>(error.code),
                static_cast<unsigned>(error.native));
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Request request;
    if (!parse(argc, argv, request)) {
        std::printf("{\"ok\":false,\"step\":\"arguments\"}\n");
        return 2;
    }
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    const sk::MediaFoundationScope media;
    if (media.error()) return failed("media", media.error());
    const auto info = sk::readMediaInfo(request.file);
    if (!info) return failed("info", info.error());

    int frames = 0;
    double first = 0, last = 0, gap = 0;
    const sk::Error read = sk::readAllFrames(request.file, [&](const sk::Image& image, sk::Ticks ticks) {
        const double at = seconds(ticks);
        if (frames++ == 0) first = at;
        else gap = std::max(gap, at - last);
        last = at;
        for (Area& area : request.areas) area.add(image, at);
        for (Frame& frame : request.frames)
            if (!frame.saved && at >= frame.at) frame.saved = !sk::savePng(image, frame.file);
        for (Seek& seek : request.seeks)
            if (const double off = std::abs(at - seek.at); off < seek.best) {
                seek.best = off;
                seek.expected = image;
            }
        return true;
    });
    if (read) return failed("frames", read);
    std::vector<float> sound;
    if (info->hasAudio) {
        auto audio = sk::readAudio(request.file);
        if (!audio) return failed("audio", audio.error());
        sound = std::move(audio).value();
    }

    std::printf("{\"ok\":true,\"width\":%d,\"height\":%d,\"duration\":%.3f,\"frames\":%d,\"firstFrame\":%.3f,"
                "\"lastFrame\":%.3f,\"maxGap\":%.3f,\"audio\":%s,\"audioDuration\":%.3f,\"audioStep\":%.1f,",
                info->frame.w, info->frame.h, seconds(info->duration), frames, first, last, gap,
                info->hasAudio ? "true" : "false", static_cast<double>(sound.size() / 2) / kRate, kStep);
    printLevels("rms", sound, 0);
    std::printf(",\"tones\":{");
    for (std::size_t i = 0; i < request.tones.size(); ++i) {
        if (i) std::printf(",");
        printLevels(std::to_string(request.tones[i]).c_str(), sound, request.tones[i]);
    }
    std::printf("},\"areas\":[");
    for (std::size_t i = 0; i < request.areas.size(); ++i) {
        const Area& a = request.areas[i];
        std::printf("%s{\"match\":%d,\"miss\":%d,\"firstMatch\":%.3f,\"lastMatch\":%.3f,\"firstMiss\":%.3f,"
                    "\"lastMiss\":%.3f,\"missColor\":\"%02X%02X%02X\",\"onsets\":[",
                    i ? "," : "", a.match, a.miss, a.firstMatch, a.lastMatch, a.firstMiss, a.lastMiss, a.missed[2],
                    a.missed[1], a.missed[0]);
        for (std::size_t k = 0; k < a.onsets.size(); ++k) std::printf("%s%.3f", k ? "," : "", a.onsets[k]);
        std::printf("]}");
    }
    std::printf("],");
    printBeeps(sound, request.beep);
    std::printf(",");
    printSeeks(request);
    std::printf(",\"savedFrames\":%d}\n",
                static_cast<int>(std::count_if(request.frames.begin(), request.frames.end(),
                                               [](const Frame& frame) { return frame.saved; })));
    return 0;
}
