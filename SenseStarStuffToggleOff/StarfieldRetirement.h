#pragma once

#include "RetirementBatch.h"

namespace sense_star_stuff
{
    enum class RetirementEvent : std::uint8_t { batchBegin, request, result };
    using RetirementObserver = void(*)(RetirementEvent, std::uintptr_t, std::uintptr_t,
        std::uintptr_t) noexcept;

    // Call only on the game's main thread, in stable world gameplay.
    // The caller must verify the executable digest before enabling this integration.
    [[nodiscard]] PowerHandling HandleStarfieldPower(void* executable, std::uint32_t runtime,
        std::uint32_t selectedSpell, bool& accepted, RetirementObserver observer = nullptr);

    // The verified caller discards the return value and resumes the vanilla handler.
    using VanillaPowerCall = void(*)(void* caster, void* spell, void* context, std::uint8_t flags);

    inline void ContinuePowerCall(PowerHandling handling, VanillaPowerCall original,
        void* caster, void* spell, void* context, std::uint8_t flags)
    {
        if (handling == PowerHandling::passThrough) {
            original(caster, spell, context, flags);
        }
    }
}
