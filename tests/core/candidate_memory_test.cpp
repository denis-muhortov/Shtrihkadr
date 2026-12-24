#include "../../src/core/video/candidate_memory.h"

#include "../check.h"

using namespace sk;

namespace {

using Order = std::vector<std::size_t>;
const EncodeLoad kWindow{{1202, 680}, 30, 8'000'000};
const EncodeLoad kScreen{{3440, 1440}, 60, 40'000'000};
const Error kNoD3D{ErrorCode::EncoderUnavailable, static_cast<std::int32_t>(0xC00D6D76)};
const Error kNoType{ErrorCode::EncoderUnavailable, static_cast<std::int32_t>(0xC00D36B4)};

// Список с физического ПК: два неотличимых AMD, затем NVIDIA.
std::vector<CandidateId> physical() {
    std::vector<CandidateId> found{{"ADC9BC80", L"amd", 0}, {"ADC9BC80", L"amd", 0}, {"60F44560", L"nvidia", 0}};
    numberCopies(found);
    return found;
}

}  // namespace

TEST(candidate_copies_are_told_apart) {
    const auto found = physical();
    CHECK_EQ(found[0].copy, 0);
    CHECK_EQ(found[1].copy, 1);
    CHECK_EQ(found[2].copy, 0);
    CHECK(found[0] != found[1]);
}

// D1: на 50 записей неподошедшие открываются один раз, дальше только рабочий.
TEST(candidate_memory_opens_refused_once) {
    const auto found = physical();
    CandidateMemory memory;
    int opened[3]{};
    for (int record = 0; record < 50; ++record) {
        const EncodeLoad load = record % 2 ? kWindow : kScreen;
        for (const std::size_t i : memory.order(found, load)) {
            ++opened[i];
            if (i == 2) {
                memory.opened(found[i], load);
                memory.accepted(found[i], load);
                break;
            }
            memory.refused(found[i], load, kNoD3D, true);
        }
    }
    CHECK_EQ(opened[0], 1);
    CHECK_EQ(opened[1], 1);
    CHECK_EQ(opened[2], 50);
}

// Непроверенный мог быть занят или не взять размер кадра: попыток несколько, но на весь процесс их число ограничено.
TEST(candidate_unproven_has_few_tries) {
    const auto found = physical();
    CandidateMemory memory;
    for (int i = 0; i < CandidateMemory::kFirstTries; ++i) {
        CHECK(memory.order(found, kScreen) == Order({0, 1, 2}));
        memory.refused(found[0], kScreen, kNoType, false);
        memory.opened(found[0], kWindow);  // удачное открытие без пробы счёт не обнуляет
    }
    CHECK(memory.order(found, kScreen) == Order({1, 2}));
    CHECK(memory.order(found, kWindow) == Order({0, 1, 2}));
    int tries = CandidateMemory::kFirstTries;
    for (int i = 0; i < 50; ++i) {
        const EncodeLoad load{{640 + i * 2, 360}, 30, 1};
        if (memory.order(found, load).front() != 0) break;
        memory.refused(found[0], load, kNoType, false);
        ++tries;
    }
    CHECK_EQ(tries, CandidateMemory::kFirstRefusals);
    CHECK(memory.order(found, kWindow) == Order({1, 2}));
}

// Открывается, но кодирует негодно: после нескольких проб его не предлагают ни с каким размером кадра.
TEST(candidate_unproven_that_fails_the_probe_is_closed) {
    const auto found = physical();
    CandidateMemory memory;
    const EncodeLoad loads[] = {kWindow, kScreen, {{640, 360}, 30, 1}};
    for (const EncodeLoad& load : loads) {
        CHECK(memory.order(found, kWindow) == Order({0, 1, 2}));  // первая проба могла сорваться случайно
        memory.opened(found[0], load);
        memory.rejected(found[0], load, kNoType);
    }
    CHECK(memory.order(found, kWindow) == Order({1, 2}));
    CHECK(memory.order(found, {{1280, 720}, 60, 2}) == Order({1, 2}));
    CHECK(memory.lastRefusal(found) == kNoType);
}

// Проверенный стабильно не берёт один размер: этот профиль перестают пробовать, остальные пишет он же.
TEST(candidate_proven_is_not_closed_by_one_profile) {
    const auto found = physical();
    CandidateMemory memory;
    memory.accepted(found[2], kScreen);
    int tries = 0;
    for (int record = 0; record < 40; ++record) {
        const auto order = memory.order(found, kWindow);
        if (order.empty() || order.front() != 2) continue;
        ++tries;
        if (record % 2) {
            memory.refused(found[2], kWindow, kNoD3D, true);
        } else {
            memory.opened(found[2], kWindow);
            memory.rejected(found[2], kWindow, kNoType);
        }
        memory.opened(found[2], kScreen);  // между ними обычные записи экрана
    }
    CHECK(tries >= CandidateMemory::kTriesPerLoad);
    CHECK(tries <= 2 * CandidateMemory::kTriesPerLoad);
    CHECK(memory.order(found, kWindow) == Order({0, 1}));
    CHECK(memory.order(found, kScreen) == Order({2, 0, 1}));
    CHECK(memory.order(found, {{1280, 720}, 60, 2}) == Order({2, 0, 1}));
}

// Недели в трее: редкие отказы между удачными записями не складываются в запрет.
TEST(candidate_rare_refusals_do_not_add_up) {
    const auto found = physical();
    CandidateMemory memory;
    memory.accepted(found[2], kWindow);
    for (int i = 0; i < CandidateMemory::kTriesPerLoad * 5; ++i) {
        memory.refused(found[2], kWindow, kNoType, false);
        CHECK_EQ(memory.order(found, kWindow).front(), std::size_t{2});
        memory.opened(found[2], kWindow);
    }
    CHECK(memory.order(found, kWindow) == Order({2, 0, 1}));
}

TEST(candidate_last_success_goes_first) {
    const auto found = physical();
    CandidateMemory memory;
    CHECK(memory.order(found, kWindow) == Order({0, 1, 2}));
    memory.accepted(found[2], kWindow);
    memory.accepted(found[1], kScreen);
    CHECK(memory.order(found, kWindow) == Order({1, 2, 0}));
    // Видеокарту отключили, список стал короче, порядок другой.
    const std::vector<CandidateId> fewer{found[2], found[0]};
    CHECK(memory.order(fewer, kWindow) == Order({0, 1}));
}

TEST(candidate_refusal_reason_is_kept) {
    const auto found = physical();
    CandidateMemory memory;
    CHECK(!memory.lastRefusal(found));
    memory.refused(found[0], kWindow, kNoType, false);
    memory.refused(found[1], kWindow, kNoD3D, true);
    CHECK(memory.lastRefusal(found) == kNoD3D);
    CHECK(!memory.lastRefusal({found[2]}));
}
