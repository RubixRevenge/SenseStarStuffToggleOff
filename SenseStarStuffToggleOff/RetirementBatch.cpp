#include "RetirementBatch.h"

#include "PowerPolicy.h"

#include <algorithm>

namespace sense_star_stuff
{
    PowerHandling RetirementBatch::Handle(std::uint32_t selectedSpell, RetirementBackend& backend, bool* accepted)
    {
        if (accepted) {
            *accepted = false;
        }
        if (selectedSpell != senseStarStuffForm) {
            return PowerHandling::passThrough;
        }
        if (handling_) {
            return PowerHandling::consume;
        }

        handling_ = true;
        struct ResetOnExit
        {
            bool& flag;
            ~ResetOnExit() { flag = false; }
        } reset{handling_};

        std::vector<std::uint32_t> targets;
        try {
            if (!backend.SnapshotTargets(targets)) {
                return PowerHandling::passThrough;
            }
        } catch (...) {
            return PowerHandling::passThrough;
        }

        std::sort(targets.begin(), targets.end());
        const auto end = std::unique(targets.begin(), targets.end());
        auto handling = PowerHandling::passThrough;
        for (auto target = targets.begin(); target != end; ++target) {
            if (*target == 0) {
                continue;
            }
            try {
                const auto result = backend.RetireTarget(*target);
                if (result == RetirementResult::unknown) {
                    return PowerHandling::consume;
                }
                if (result == RetirementResult::acceptedOrQueued) {
                    if (accepted) {
                        *accepted = true;
                    }
                    handling = PowerHandling::consume;
                }
            } catch (...) {
                return PowerHandling::consume;
            }
        }
        return handling;
    }
}
