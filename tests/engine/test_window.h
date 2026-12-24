#pragma once
// Искусственное окно для тестов: сетка клеток известных цветов и бегущая полоса снизу. Живёт в своём
// потоке с циклом сообщений, всегда поверх обычных окон. Рамки нет, поэтому прямоугольник окна,
// клиентская область и кадр захвата совпадают пиксель в пиксель.
#include <atomic>
#include <cstdint>
#include <future>
#include <memory>
#include <thread>

#include "../../src/engine/platform/win.h"

struct TestWindow {
    // Способ, которым окно рисует себя: для проверки исключения из захвата нужны все три.
    enum class Surface { Grid, Solid, Layered, Composition };
    static constexpr int kColumns = 4;
    static constexpr int kRows = 3;

    TestWindow(int x, int y, int w, int h);
    // rgb (0xRRGGBB) — цвет всего окна для Solid, Layered и Composition.
    TestWindow(int x, int y, int w, int h, Surface surface, std::uint32_t rgb);
    ~TestWindow();
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;

    HWND hwnd() const { return hwnd_; }
    bool ready() const { return hwnd_ != nullptr && painted_; }  // окно создано и есть чем рисовать
    void resize(int w, int h);
    void move(int x, int y);
    void minimize();
    void restore();
    void close();
    void recolor(std::uint32_t rgb);  // новый цвет Solid, сразу и без ожидания композиции
    bool excludeFromCapture();  // WDA_EXCLUDEFROMCAPTURE; false — Windows отказала, см. GetLastError
    void settle() const;        // дать изменениям дойти до композиции

    sk::RectI bounds() const;  // на рабочем столе, физические пиксели
    static std::uint32_t cellColor(int column, int row);
    sk::RectI cellRect(int column, int row) const;  // относительно угла окна
    sk::PointI cellCenter(int column, int row) const;

private:
    struct Composition;

    void run(sk::RectI place, std::promise<HWND> created);
    bool compose(HWND window, sk::SizeI size);
    void paint(HWND window, HDC dc) const;
    LRESULT handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

    const Surface surface_;
    std::atomic<std::uint32_t> rgb_;
    HWND hwnd_ = nullptr;
    DWORD threadId_ = 0;
    bool painted_ = true;
    int offset_ = 0;  // сдвиг полосы, только поток окна
    std::unique_ptr<Composition> composition_;
    std::thread thread_;
};
