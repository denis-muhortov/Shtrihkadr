#pragma once
// Какие аппаратные кодировщики уже пробовали в этом процессе. Повторно открывать неподошедший нельзя: драйвер может
// терять дескрипторы при каждой активации (один из кандидатов AMD теряет Event, Key и WaitCompletionPacket), и
// программа, которая неделями живёт в трее, копила бы их с каждой записью.
#include <cstddef>
#include <string>
#include <vector>

#include "../base/error.h"
#include "../geometry/geometry.h"

namespace sk {

// Признаки, известные до активации. address нужен только для сравнения и никуда не выводится.
struct CandidateId {
    std::string id;
    std::wstring address;
    int copy = 0;  // который по счёту среди неотличимых
    bool operator==(const CandidateId&) const = default;
};

struct EncodeLoad {
    SizeI frame;
    int fps = 0;
    int bitrate = 0;
    bool operator==(const EncodeLoad&) const = default;
};

// Непроверенный кандидат ещё не прошёл пробное кодирование ни разу: число его попыток ограничено на весь процесс.
// Проверенный целиком не закрывается: он мог быть занят или не взять один размер кадра. Ограничены только попытки
// с тем профилем, который не получается.
class CandidateMemory {
public:
    static constexpr int kFirstTries = 3;      // непроверенный: отказов на один профиль и неудачных проб всего
    static constexpr int kFirstRefusals = 8;   // непроверенный: отказов всего
    static constexpr int kTriesPerLoad = 8;    // проверенный: отказов подряд на один профиль

    // Номера из found в порядке попыток: сначала проверенные, последний успешный первым.
    std::vector<std::size_t> order(const std::vector<CandidateId>& found, const EncodeLoad& load) const;

    // Прошёл пробное кодирование. Одного открытия мало: негодный кандидат тоже бывает открывается.
    void accepted(const CandidateId& who, const EncodeLoad& load);
    // Открылся. Проверенному это обнуляет счёт отказов: редкие сбои за недели не складываются в запрет.
    void opened(const CandidateId& who, const EncodeLoad& load);
    // Открылся, но пробное кодирование не прошёл.
    void rejected(const CandidateId& who, const EncodeLoad& load, const Error& why);
    // Не открылся. always — причина не зависит от размера и частоты кадров, другой профиль её не снимет.
    void refused(const CandidateId& who, const EncodeLoad& load, const Error& why, bool always);

    // Почему закрыт последний из пропущенных: без попытки другой причины у отказа нет.
    Error lastRefusal(const std::vector<CandidateId>& found) const;

private:
    struct Failure {
        EncodeLoad load;
        int refused = 0;
        int rejected = 0;
    };
    struct Entry {
        CandidateId who;
        std::size_t success = 0;  // номер последней пройденной пробы, 0 — не проходил ни разу
        int refusals = 0;         // только пока не проверен
        int rejections = 0;
        bool closed = false;
        Error why;
        std::vector<Failure> failures;
    };
    const Entry* find(const CandidateId& who) const;
    Entry& entry(const CandidateId& who);
    static Failure& failure(Entry& known, const EncodeLoad& load);

    std::vector<Entry> entries_;
    std::size_t successes_ = 0;
};

// Одинаковым признакам присваивает номера по порядку.
void numberCopies(std::vector<CandidateId>& found);

}  // namespace sk
