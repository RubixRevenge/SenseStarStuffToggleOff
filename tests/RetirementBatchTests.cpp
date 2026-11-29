#include "../SenseStarStuffToggleOff/ImmediateInstancePolicy.h"
#include "../SenseStarStuffToggleOff/AgeGateRelay.h"
#include "../SenseStarStuffToggleOff/PowerPolicy.h"
#include "../SenseStarStuffToggleOff/RetirementBatch.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace
{
    using namespace sense_star_stuff;

    struct Backend final : RetirementBackend
    {
        std::vector<std::uint32_t> source;
        std::vector<std::uint32_t> visited;
        std::function<RetirementResult(std::uint32_t)> retire;
        std::function<void()> onSnapshot;
        bool complete = true;
        unsigned snapshots = 0;

        bool SnapshotTargets(std::vector<std::uint32_t>& targets) override
        {
            ++snapshots;
            targets = source;
            if (onSnapshot) onSnapshot();
            return complete;
        }

        RetirementResult RetireTarget(std::uint32_t target) override
        {
            visited.push_back(target);
            return retire ? retire(target) : RetirementResult::noRequest;
        }
    };
}

bool RunRetirementBatchTests()
{
    RetirementBatch batch;
    bool passed = true;
    const auto check = [&](bool condition, const char* name) {
        if (!condition) {
            std::fprintf(stderr, "FAIL: %s\n", name);
            passed = false;
        }
    };

    CancellationVisual owner;
    owner.Begin(7, 1);
    owner.Observe(100, 8, 1);
    owner.Observe(100, 7, 2);
    owner.Confirm(7, 1, true, 140);
    check(!owner.Claim(100, 7, 120), "Unrelated target and caster cannot arm immediate removal");

    owner.Begin(7, 1);
    owner.Observe(100, 7, 1);
    check(!owner.Claim(100, 7, 110), "Cleanup before native confirmation retains original mode");
    owner.Confirm(7, 1, true, 140);
    check(!owner.Claim(101, 7, 120) && !owner.Claim(100, 8, 120),
        "Unrelated visuals and handles cannot claim a pending result");
    check(owner.Claim(100, 7, 130) && !owner.Claim(100, 7, 131),
        "Deferred matching cleanup can claim once");

    owner.Begin(7, 1);
    owner.Observe(100, 7, 1);
    owner.Confirm(7, 1, false, 140);
    check(!owner.Claim(100, 7, 120), "Rejected requests retain original mode");

    owner.Begin(7, 1);
    owner.Observe(100, 7, 1);
    owner.Observe(101, 7, 1);
    owner.Confirm(7, 1, true, 140);
    check(!owner.Claim(100, 7, 120) && !owner.Claim(101, 7, 120),
        "Multiple owned visuals fail closed");

    owner.Begin(7, 1);
    owner.Observe(100, 7, 1);
    owner.Confirm(7, 1, true, 140);
    check(!owner.Claim(100, 7, 0) && !owner.Claim(100, 7, 141),
        "Unavailable time or stale ownership retains original mode");
    owner.Begin(8, 1);
    check(!owner.Claim(100, 7, 120), "A new request invalidates the previous token");

    InstanceRemovalMode mode{126, true, 200};
    check(mode.Select(127, 1, 150) == 1 && mode.Select(126, 0, 150) == 0 &&
        mode.Select(126, 2, 150) == 2,
        "Invalid or unrelated worker calls preserve the caller's mode");
    check(mode.Select(126, 1, 150) == 0 && mode.Select(126, 1, 151) == 1,
        "Only the exact qualifying instance gets native immediate mode once");
    InstanceRemovalMode expiredMode{126, true, 150};
    check(expiredMode.Select(126, 1, 151) == 1 && !expiredMode.eligible,
        "A stale queued instance job fails closed after its short ownership deadline");
    InstanceRemovalMode invalid{0, true, 200};
    check(invalid.Select(0, 1, 150) == 1, "An invalid instance ID cannot change modes");

    CancellationVisualSet<2> rosterOwners;
    check(rosterOwners.Begin(17, 1) && rosterOwners.Begin(18, 1) &&
        !rosterOwners.Begin(19, 1), "Whole-roster ownership is bounded and fails closed on overflow");
    rosterOwners.Observe(0x1000, 17, 1);
    rosterOwners.Observe(0x2000, 18, 1);
    check(rosterOwners.Confirm(17, 1, true, 500) && rosterOwners.Confirm(18, 1, true, 500) &&
        rosterOwners.Matches(0x1000, 17, 100) && rosterOwners.Matches(0x1000, 17, 499) &&
        rosterOwners.Matches(0x2000, 18, 499),
        "Multiple player-owned visuals are independently eligible in one accepted cancellation batch");
    check(!rosterOwners.Matches(0x1000, 18, 499) && !rosterOwners.Matches(0x3000, 17, 499),
        "A roster visual cannot authorize another handle or an unrelated visual");
    rosterOwners.Revoke(0x1000, 17);
    check(!rosterOwners.Matches(0x1000, 17, 499) && rosterOwners.Claim(0x2000, 18, 499) &&
        !rosterOwners.Claim(0x2000, 18, 499) && rosterOwners.Active() == 0,
        "Lifecycle revocation and one-shot native cleanup are independent per visual");

    CancellationVisualSet<4> reused;
    check(reused.Begin(21, 1) && reused.Begin(22, 1), "Two distinct targets can own visuals concurrently");
    reused.Observe(0x4000, 21, 1);
    reused.Observe(0x4000, 22, 1);
    const bool firstReusedIdentity = reused.Confirm(21, 1, true, 500);
    const bool secondReusedIdentity = reused.Confirm(22, 1, true, 500);
    check(firstReusedIdentity && !secondReusedIdentity && !reused.Matches(0x4000, 21, 499) &&
        !reused.Matches(0x4000, 22, 499), "Reused visual identity invalidates both owners");

    CancellationVisualSet<4> ambiguous;
    check(ambiguous.Begin(23, 1), "Unambiguous request begins ownership");
    ambiguous.Observe(0x5000, 23, 1);
    ambiguous.Observe(0x5001, 23, 1);
    check(!ambiguous.Confirm(23, 1, true, 500) && ambiguous.Active() == 0,
        "Multiple visuals for one request fail closed");

    CancellationVisualSet<4> expired;
    check(expired.Begin(24, 1), "Expiring request begins ownership");
    expired.Observe(0x6000, 24, 1);
    check(expired.Confirm(24, 1, true, 500), "Confirmed visual enters expiring ownership table");
    expired.RevokeExpired(0x6000, 24, 501);
    check(!expired.Matches(0x6000, 24, 501) && expired.Active() == 0,
        "Expired ownership is revoked before another native update");

    CancellationVisualSet<4> duplicateRequest;
    check(duplicateRequest.Begin(25, 1), "Duplicate check starts a new request");
    check(!duplicateRequest.Begin(25, 1) && duplicateRequest.Active() == 0,
        "Duplicate target request invalidates its ambiguous ownership");

    CancellationVisualSet<2> rejectedOwner;
    check(rejectedOwner.Begin(26, 1), "Rejected request begins provisional ownership");
    rejectedOwner.Observe(0x7000, 26, 1);
    check(!rejectedOwner.Confirm(26, 1, false, 800) && rejectedOwner.Active() == 0,
        "A rejected native target request never reaches the correction gate");

    std::vector<unsigned char> relay;
    AgeGateRelayLayout relayLayout{};
    constexpr std::uintptr_t helperAddress = 0x200000;
    constexpr std::uintptr_t relayAddress = 0x100000;
    constexpr std::uintptr_t patchSite = 0x100100;
    const bool relayBuilt = BuildAgeGateRelay(helperAddress, relayAddress, patchSite, relay, relayLayout);
    const auto branchTarget = [&](std::size_t displacement) -> std::uintptr_t {
        std::int32_t relative{};
        std::memcpy(&relative, relay.data() + displacement, sizeof(relative));
        return relayAddress + displacement + sizeof(relative) + static_cast<std::intptr_t>(relative);
    };
    const unsigned char originalFallback[]{0xC5, 0xF8, 0x2F, 0x47, 0x1C, 0x76, 0x04,
        0x32, 0xC0, 0xEB, 0x02, 0xB0, 0x01};
    check(relayBuilt && relay[relayLayout.correctedBranch - 2] == 0x0F &&
        relay[relayLayout.correctedBranch - 1] == 0x85 &&
        branchTarget(relayLayout.correctedBranch) == relayAddress + relayLayout.correctedPath,
        "Owned-visual branch in installed relay targets the correction path");
    check(relayBuilt && std::memcmp(relay.data() + relayLayout.fallback, originalFallback,
        sizeof(originalFallback)) == 0 &&
        branchTarget(relayLayout.fallbackContinue) == relayAddress + relayLayout.continuation &&
        branchTarget(relayLayout.correctedContinue) == relayAddress + relayLayout.continuation,
        "Unowned visuals replay original age gate and both paths rejoin safely");
    check(relayBuilt && branchTarget(relayLayout.tailDisplacement) == patchSite + 13,
        "Relay tail resumes after the displaced original instructions");

    Backend backend;
    backend.source = {3, 0, 3, 1, 1};
    backend.retire = [](auto target) {
        return target == 3 ? RetirementResult::acceptedOrQueued : RetirementResult::noRequest;
    };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::consume &&
        backend.visited == std::vector<std::uint32_t>{1, 3}, "Deduplicate handles and skip null handles");

    backend.visited.clear();
    backend.source = {1, 2, 3};
    backend.retire = [&](auto target) {
        backend.source.clear();
        return target == 1 ? RetirementResult::acceptedOrQueued : RetirementResult::noRequest;
    };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::consume &&
        backend.visited == std::vector<std::uint32_t>{1, 2, 3},
        "A changing roster or stale target does not invalidate iteration or undo acceptance");

    backend.visited.clear();
    backend.source = {7};
    backend.retire = [](auto) { return RetirementResult::noRequest; };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::passThrough &&
        backend.visited.size() == 1, "Confirmed no request falls back to vanilla");
    backend.source = {7, 8};
    backend.visited.clear();
    backend.retire = [](auto) { return RetirementResult::unknown; };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::consume &&
        backend.visited == std::vector<std::uint32_t>{7},
        "Uncertain dispatch stops the batch and suppresses a possible duplicate vanilla cast");
    backend.source = {7};

    backend.visited.clear();
    backend.complete = false;
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::passThrough &&
        backend.visited.empty(), "An incomplete snapshot never dispatches a subset");
    backend.complete = true;

    const auto snapshots = backend.snapshots;
    check(batch.Handle(0x1234, backend) == PowerHandling::passThrough &&
        backend.snapshots == snapshots, "An unrelated power does not traverse the roster");

    backend.onSnapshot = [&] {
        check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::consume,
            "Reentry during snapshot cannot start another Sense Star Stuff operation");
    };
    backend.retire = [&](auto) {
        check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::consume,
            "Reentrant retirement cannot dispatch twice");
        check(batch.Handle(0x1234, backend) == PowerHandling::passThrough,
            "Reentrant unrelated power still passes through");
        return RetirementResult::acceptedOrQueued;
    };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::consume &&
        backend.visited.size() == 1, "Queued acceptance consumes the outer request immediately");

    backend.onSnapshot = {};
    backend.visited.clear();
    backend.retire = [](auto) { return RetirementResult::noRequest; };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::passThrough &&
        backend.visited.size() == 1, "A later request consults current engine state again");

    backend.onSnapshot = [] { throw std::runtime_error("fixture snapshot failure"); };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::passThrough,
        "A snapshot exception fails open before any retirement");
    backend.onSnapshot = {};
    backend.source = {1, 2, 3};
    backend.visited.clear();
    backend.retire = [](auto target) {
        if (target == 2) throw std::runtime_error("fixture dispatch failure");
        return RetirementResult::noRequest;
    };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::consume &&
        backend.visited == std::vector<std::uint32_t>{1, 2},
        "An exception during dispatch stops the batch and suppresses a possibly unsafe cast");

    bool accepted = true;
    backend.source = {1, 2};
    backend.retire = [](auto) { return RetirementResult::noRequest; };
    check(batch.Handle(senseStarStuffForm, backend, &accepted) == PowerHandling::passThrough && !accepted,
        "An all-rejected batch produces no acceptance cue");
    backend.retire = [](auto) { return RetirementResult::unknown; };
    check(batch.Handle(senseStarStuffForm, backend, &accepted) == PowerHandling::consume && !accepted,
        "Ambiguous consumption alone produces no acceptance cue");
    backend.retire = [&](auto target) {
        bool nestedAccepted = true;
        check(batch.Handle(senseStarStuffForm, backend, &nestedAccepted) == PowerHandling::consume &&
            !nestedAccepted, "Reentry produces no acceptance cue");
        return target == 1 ? RetirementResult::acceptedOrQueued : RetirementResult::noRequest;
    };
    check(batch.Handle(senseStarStuffForm, backend, &accepted) == PowerHandling::consume && accepted,
        "A mixed batch with queued acceptance produces one batch acceptance");
    backend.retire = [](auto target) {
        return target == 1 ? RetirementResult::acceptedOrQueued : RetirementResult::unknown;
    };
    check(batch.Handle(senseStarStuffForm, backend, &accepted) == PowerHandling::consume && accepted,
        "A later ambiguous request does not erase confirmed acceptance");
    backend.retire = [](auto) { return RetirementResult::noRequest; };

    backend.source.resize(20000);
    std::iota(backend.source.begin(), backend.source.end(), std::uint32_t{1});
    backend.visited.clear();
    backend.retire = [](auto) { return RetirementResult::noRequest; };
    check(batch.Handle(senseStarStuffForm, backend) == PowerHandling::passThrough &&
        backend.visited == backend.source, "Early exits release the guard and large snapshots are not truncated");

    if (passed) std::puts("Retirement batch regression cases passed.");
    return passed;
}
