#pragma once

#include <cstdint>
#include <vector>

namespace sense_star_stuff
{
    enum class RetirementResult { noRequest, acceptedOrQueued, unknown };
    enum class PowerHandling { passThrough, consume };

    class RetirementBackend
    {
    public:
        virtual ~RetirementBackend() = default;

        // Return false if the snapshot is incomplete or unavailable.
        virtual bool SnapshotTargets(std::vector<std::uint32_t>& targets) = 0;

        // Resolve the handle again and let the engine match the exact spell and caster.
        virtual RetirementResult RetireTarget(std::uint32_t target) = 0;
    };

    // One instance per integration, called on the same engine thread.
    class RetirementBatch
    {
    public:
        [[nodiscard]] PowerHandling Handle(std::uint32_t selectedSpell, RetirementBackend& backend, bool* accepted = nullptr);

    private:
        bool handling_{};
    };
}
