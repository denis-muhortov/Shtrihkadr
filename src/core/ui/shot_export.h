#pragma once
// Что из снимка уже отдано в файл или в буфер. Запись идёт в фоне, поэтому ответ может прийти поздно: после новых
// правок или после следующего сохранения. Поздний ответ не должен ни выдать новые правки за сохранённые, ни отменить
// более свежий результат.
#include <cstdint>

namespace sk {

enum class ExportNote {
    None,         // говорить не о чем: ответ устарел или идёт следующий экспорт
    Saved,
    SavedOlder,   // в файле вариант до последних правок
    SaveFailed,
    Copied,
    CopiedOlder,
    CopyFailed,
};

class ShotExport {
public:
    struct Reply {
        bool copy = false;
        bool ok = false;
        std::uint64_t attempt = 0;
        std::uint64_t revision = 0;  // какая ревизия отдана
    };

    bool busy() const { return busy_; }
    bool done() const { return done_; }  // снимок хотя бы раз отдан
    bool unsaved(std::uint64_t revision) const { return revision != exported_; }

    std::uint64_t begin();  // номер попытки, он возвращается в ответе
    void abort() { busy_ = false; }  // картинка не собралась, наружу ничего не ушло
    // revision — ревизия снимка сейчас, editing — есть незаконченная подпись или движение.
    ExportNote answer(const Reply& reply, std::uint64_t revision, bool editing);

private:
    std::uint64_t attempt_ = 0;
    std::uint64_t exported_ = 0;  // самая новая отданная ревизия: в файл или в буфер
    std::uint64_t filed_ = 0;     // самая новая ревизия, которая лежит в файле
    bool busy_ = false;
    bool done_ = false;
};

}  // namespace sk
