#pragma once

#include <cstdint>

namespace sense_star_stuff
{
    inline constexpr std::uint32_t senseStarStuffForm = 0x002C5A54;

    enum class TargetSearch { unavailable, noLiveMatches, liveMatches };
    enum class PowerAction { passThrough, retire };

    // The adapter supplies the selected spell after vanilla input qualification.
    [[nodiscard]] PowerAction DecidePowerAction(std::uint32_t selectedSpell, TargetSearch search) noexcept;

    // Identity tokens refer to actors resolved by the engine in the current operation.
    [[nodiscard]] bool IsRetirementMatch(std::uint32_t spell, std::uint32_t caster,
        std::uint32_t player, bool isLive) noexcept;
}
