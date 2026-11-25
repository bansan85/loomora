// Cancel and progress of the placement (spec 005, T014; research R10). A non-zero return of the
// progress callback ends the run as cancelled, with no nails and no result. The callback is called
// at least every 1,000 candidate attempts and once at the end of the run. The attempts come from a
// synthetic source (a counted loop) or from a synthetic method, never from a placement method.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/placement.hpp"

using loomora::placement::Context;
using loomora::placement::Geometry;
using loomora::placement::Params;
using loomora::placement::Progress;
using loomora::placement::Reason;
using loomora::placement::Result;
using loomora::placement::kKindBoundary;
using loomora::placement::kNone;
using loomora::placement::kProgressInterval;
using loomora::placement::run_method;

namespace {

// One call of the progress callback: the attempts made when it was called, and its arguments.
struct Call {
    std::uint64_t attempts;
    std::uint64_t done;
    std::uint64_t total;
};

// Records every call. It returns 1 from call number stop_at on (0: never stops). The counter is
// the synthetic source's attempt count (NULL when the calls come from a method: attempts is 0).
struct Recorder {
    Recorder(const std::uint64_t *counter, std::size_t stop_at) : counter(counter), stop_at(stop_at) {}
    const std::uint64_t *counter;
    std::size_t stop_at;
    std::vector<Call> calls;
};

int32_t record(void *user, uint64_t done, uint64_t total) {
    Recorder *rec = static_cast<Recorder *>(user);
    Call call = {rec->counter != NULL ? *rec->counter : 0, done, total};
    rec->calls.push_back(call);
    if (rec->stop_at != 0 && rec->calls.size() >= rec->stop_at)
        return 1;
    return 0;
}

// Synthetic attempt source: `attempts` candidates, each one through the tracker, every
// `accept_every`-th one accepted (0: none). The counter receives the number of the current
// attempt before each call. Returns the attempt at which the tracker refused to go on, or
// `attempts` when all of them ran.
std::uint64_t source(Progress &progress, std::uint64_t attempts, std::uint64_t accept_every,
                     std::uint64_t &counter) {
    for (std::uint64_t k = 1; k <= attempts; ++k) {
        counter = k;
        if (!progress.attempt())
            return k;
        if (accept_every != 0 && k % accept_every == 0)
            progress.accepted();
    }
    return attempts;
}

// Synthetic method: 5,000 candidates along a line, one nail per millimetre, each kept when the
// grid accepts it. It stands for a placement method, and gives nails for the cancel check.
const std::uint32_t kLineAttempts = 5000;

Reason line_method(Context &ctx) {
    for (std::uint32_t k = 0; k < kLineAttempts; ++k) {
        if (!ctx.attempt())
            return kNone;
        const std::int64_t x = static_cast<std::int64_t>(k) * 1000; // micrometres
        if (ctx.accepts(x, 0))
            ctx.add_nail(kKindBoundary, x, 0);
    }
    return kNone;
}

Params line_params() {
    Params params = Params();
    params.count = kLineAttempts;
    params.min_distance_mm = 1.0;
    params.nail_diameter_mm = 2.0;
    params.targets.outer = true;
    return params;
}

} // namespace

TEST_CASE("the progress callback is called every 1,000 attempts and at the end",
          "[placement][cancel]") {
    REQUIRE(kProgressInterval == 1000u);
    std::uint64_t counter = 0;
    Recorder rec(&counter, 0);
    Progress progress(record, &rec, 5000);

    REQUIRE(source(progress, 2500, 0, counter) == 2500u);
    REQUIRE(progress.finish());

    REQUIRE(rec.calls.size() == 3u); // at 1,000, at 2,000, and the final call at 2,500
    REQUIRE(rec.calls[0].attempts == 1000u);
    REQUIRE(rec.calls[1].attempts == 2000u);
    REQUIRE(rec.calls[2].attempts == 2500u);
    for (std::size_t i = 0; i < rec.calls.size(); ++i) {
        REQUIRE(rec.calls[i].done == 0u);    // no nail accepted
        REQUIRE(rec.calls[i].total == 5000u); // the requested count
    }
    REQUIRE_FALSE(progress.cancelled());
}

TEST_CASE("the end of a run at a multiple of 1,000 gives no repeated call", "[placement][cancel]") {
    std::uint64_t counter = 0;
    Recorder rec(&counter, 0);
    Progress progress(record, &rec, 3000);

    source(progress, 3000, 0, counter);
    REQUIRE(progress.finish());

    REQUIRE(rec.calls.size() == 3u); // 1,000, 2,000 and 3,000, the last one is the end
    REQUIRE(rec.calls[2].attempts == 3000u);
}

TEST_CASE("every 1,000 accepted nails gives a call with the accepted count", "[placement][cancel]") {
    std::uint64_t counter = 0;
    Recorder rec(&counter, 0);
    Progress progress(record, &rec, 5000);

    for (std::uint32_t i = 0; i < 1000u; ++i)
        progress.accepted();
    counter = 1;
    REQUIRE(progress.attempt()); // the accepted count alone triggers the call here
    REQUIRE(progress.finish());  // no change since that call: no second call

    REQUIRE(rec.calls.size() == 1u);
    REQUIRE(rec.calls[0].done == 1000u);
    REQUIRE(rec.calls[0].total == 5000u);
}

TEST_CASE("a non-zero return cancels at the check and no attempt goes on", "[placement][cancel]") {
    std::uint64_t counter = 0;
    Recorder rec(&counter, 2); // the second call returns 1
    Progress progress(record, &rec, 10000);

    REQUIRE(source(progress, 10000, 0, counter) == 2000u); // stopped at the second check
    REQUIRE(progress.cancelled());
    REQUIRE(rec.calls.size() == 2u);

    REQUIRE_FALSE(progress.attempt());
    REQUIRE_FALSE(progress.finish());
    REQUIRE(rec.calls.size() == 2u); // no call after the cancel
}

TEST_CASE("a cancelled run gives no nails and a cancelled result", "[placement][cancel]") {
    const Params params = line_params();
    const Geometry geometry = Geometry();

    Recorder cancelled_rec(NULL, 2); // the second call returns 1
    Result cancelled = run_method(params, geometry, line_method, record, &cancelled_rec);
    REQUIRE(cancelled.cancelled);
    REQUIRE(cancelled.nails.empty());
    REQUIRE(cancelled_rec.calls.size() == 2u);

    // The same method, never cancelled, keeps its nails: the cancel alone empties the result.
    Recorder free_rec(NULL, 0);
    Result done = run_method(params, geometry, line_method, record, &free_rec);
    REQUIRE_FALSE(done.cancelled);
    REQUIRE(done.nails.size() == 5000u);
    REQUIRE(free_rec.calls.back().done == 5000u);
    REQUIRE(free_rec.calls.back().total == 5000u);
}
