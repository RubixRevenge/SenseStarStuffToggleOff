#include "PowerPolicy.h"

namespace sense_star_stuff
{
    PowerAction DecidePowerAction(std::uint32_t selectedSpell, TargetSearch search) noexcept
    {
        if (selectedSpell == senseStarStuffForm && search == TargetSearch::liveMatches) {
            return PowerAction::retire;
        }
        return PowerAction::passThrough;
    }

    bool IsRetirementMatch(std::uint32_t spell, std::uint32_t caster, std::uint32_t player, bool isLive) noexcept
    {
        return isLive && spell == senseStarStuffForm && player != 0 && caster == player;
    }
}
