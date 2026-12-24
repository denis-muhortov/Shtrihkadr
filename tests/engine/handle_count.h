#pragma once
// Дескрипторы этого процесса по типам: рост от цикла к циклу показывает, что именно не освобождается.
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../../src/engine/platform/win.h"

namespace handletest {

using Counts = std::map<std::wstring, int>;

namespace detail {

// Снимок таблицы дескрипторов, ProcessHandleInformation (Windows 8 и новее).
struct Entry {
    HANDLE handle;
    ULONG_PTR handles;
    ULONG_PTR pointers;
    ULONG access;
    ULONG type;
    ULONG attributes;
    ULONG reserved;
};
struct Snapshot {
    ULONG_PTR count;
    ULONG_PTR reserved;
    Entry entries[1];
};
struct TypeName {
    USHORT bytes;
    USHORT capacity;
    const wchar_t* text;
};

template <class F>
F nt(const char* name) {
    return reinterpret_cast<F>(
        reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), name)));
}

}  // namespace detail

inline Counts countHandles() {
    using QueryProcess = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    using QueryObject = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const auto queryProcess = detail::nt<QueryProcess>("NtQueryInformationProcess");
    static const auto queryObject = detail::nt<QueryObject>("NtQueryObject");
    Counts counts;
    if (!queryProcess || !queryObject) return counts;
    std::vector<ULONG_PTR> buffer(1 << 16);
    const auto bytes = static_cast<ULONG>(buffer.size() * sizeof(ULONG_PTR));
    if (queryProcess(::GetCurrentProcess(), 51, buffer.data(), bytes, nullptr) < 0) return counts;
    const auto* snapshot = reinterpret_cast<const detail::Snapshot*>(buffer.data());
    std::map<ULONG, std::wstring> names;
    for (ULONG_PTR i = 0; i < snapshot->count; ++i) {
        const detail::Entry& entry = snapshot->entries[i];
        std::wstring& name = names[entry.type];
        if (name.empty()) {
            ULONG_PTR info[128]{};
            if (queryObject(entry.handle, 2, info, sizeof(info), nullptr) >= 0) {
                const auto* type = reinterpret_cast<const detail::TypeName*>(info);
                name.assign(type->text, type->bytes / sizeof(wchar_t));
            }
        }
        ++counts[name.empty() ? L"?" : name];
    }
    return counts;
}

inline int total(const Counts& counts) {
    int sum = 0;
    for (const auto& [name, count] : counts) sum += count;
    return sum;
}

// Печатает только изменившиеся типы. Возвращает общий прирост.
inline int printGrowth(const char* what, const Counts& before, const Counts& after, int cycles) {
    Counts change = after;
    for (const auto& [name, count] : before) change[name] -= count;
    const int growth = total(change);
    std::printf("  %s: %d -> %d за %d циклов\n", what, total(before), total(after), cycles);
    for (const auto& [name, count] : change)
        if (count != 0) std::printf("    %ls %+d\n", name.c_str(), count);
    return growth;
}

// Прогреть, повторить и убедиться, что прирост меньше одного дескриптора на цикл, а в долгом ряду — меньше
// половины: запас системных потоков колеблется в пределах десятка и на коротком ряду похож на утечку. Тело сообщает, удалась ли
// операция: одни отказы тоже ничего не копят, но рабочий путь этим не проверен.
template <class F>
bool steady(const char* what, F&& body, int cycles = 8, int warmup = 3) {
    for (int i = 0; i < warmup; ++i) (void)body();
    ::Sleep(300);  // системные потоки закрываются не сразу
    const Counts before = countHandles();
    int done = 0;
    for (int i = 0; i < cycles; ++i) done += body() ? 1 : 0;
    ::Sleep(300);
    const Counts after = countHandles();
    const int growth = printGrowth(what, before, after, cycles);
    if (done * 2 <= cycles) {
        std::printf("    удалось только %d из %d\n", done, cycles);
        return false;
    }
    return total(before) > 0 && growth < (cycles >= 20 ? cycles / 2 : cycles);
}

}  // namespace handletest
