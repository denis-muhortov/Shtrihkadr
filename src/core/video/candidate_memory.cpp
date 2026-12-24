#include "candidate_memory.h"

#include <algorithm>
#include <utility>

namespace sk {

void numberCopies(std::vector<CandidateId>& found) {
    for (std::size_t i = 0; i < found.size(); ++i) {
        found[i].copy = static_cast<int>(std::count_if(found.begin(), found.begin() + static_cast<std::ptrdiff_t>(i),
            [&](const CandidateId& other) { return other.id == found[i].id && other.address == found[i].address; }));
    }
}

const CandidateMemory::Entry* CandidateMemory::find(const CandidateId& who) const {
    const auto at = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.who == who; });
    return at == entries_.end() ? nullptr : &*at;
}

CandidateMemory::Entry& CandidateMemory::entry(const CandidateId& who) {
    if (const Entry* known = find(who)) return const_cast<Entry&>(*known);
    Entry added;
    added.who = who;
    entries_.push_back(std::move(added));
    return entries_.back();
}

CandidateMemory::Failure& CandidateMemory::failure(Entry& known, const EncodeLoad& load) {
    const auto at = std::find_if(known.failures.begin(), known.failures.end(), [&](const Failure& f) { return f.load == load; });
    if (at != known.failures.end()) return *at;
    known.failures.push_back({load, 0, 0});
    return known.failures.back();
}

std::vector<std::size_t> CandidateMemory::order(const std::vector<CandidateId>& found, const EncodeLoad& load) const {
    std::vector<std::size_t> tries;
    const auto success = [&](std::size_t i) {
        const Entry* known = find(found[i]);
        return known ? known->success : 0;
    };
    for (std::size_t i = 0; i < found.size(); ++i) {
        if (const Entry* known = find(found[i])) {
            const int limit = known->success > 0 ? kTriesPerLoad : kFirstTries;
            const bool spent = std::any_of(known->failures.begin(), known->failures.end(), [&](const Failure& f) {
                return f.load == load && (f.refused >= limit || f.rejected >= limit);
            });
            if (known->closed || spent) continue;
        }
        tries.push_back(i);
    }
    std::stable_sort(tries.begin(), tries.end(), [&](std::size_t a, std::size_t b) { return success(a) > success(b); });
    return tries;
}

void CandidateMemory::accepted(const CandidateId& who, const EncodeLoad& load) {
    Entry& known = entry(who);
    known.success = ++successes_;
    known.closed = false;
    std::erase_if(known.failures, [&](const Failure& f) { return f.load == load; });
}

void CandidateMemory::opened(const CandidateId& who, const EncodeLoad& load) {
    Entry& known = entry(who);
    if (known.success == 0) return;
    for (Failure& f : known.failures)
        if (f.load == load) f.refused = 0;
}

void CandidateMemory::rejected(const CandidateId& who, const EncodeLoad& load, const Error& why) {
    Entry& known = entry(who);
    known.why = why;
    ++failure(known, load).rejected;
    if (known.success == 0 && ++known.rejections >= kFirstTries) known.closed = true;
}

void CandidateMemory::refused(const CandidateId& who, const EncodeLoad& load, const Error& why, bool always) {
    Entry& known = entry(who);
    known.why = why;
    ++failure(known, load).refused;
    if (known.success == 0 && (++known.refusals >= kFirstRefusals || always)) known.closed = true;
}

Error CandidateMemory::lastRefusal(const std::vector<CandidateId>& found) const {
    for (auto who = found.rbegin(); who != found.rend(); ++who)
        if (const Entry* known = find(*who); known && known->why) return known->why;
    return {};
}

}  // namespace sk
