#include "../SenseStarStuffToggleOff/PowerPolicy.h"
#include "../SenseStarStuffToggleOff/StarfieldRetirement.h"

#include <cstdio>

bool RunRetirementBatchTests();

namespace
{
    struct RecordedCall
    {
        int count;
        void* caster;
        void* spell;
        void* context;
        std::uint8_t flags;
    } recorded{};

    void RecordVanillaCall(void* caster, void* spell, void* context, std::uint8_t flags)
    {
        recorded = {recorded.count + 1, caster, spell, context, flags};
    }
}

int main()
{
    using namespace sense_star_stuff;
    unsigned char placeholder = 0;
    unsigned char caster{}, spell{}, context{};
    ContinuePowerCall(PowerHandling::passThrough, RecordVanillaCall, &caster, &spell, &context, 0xA5);
    const bool forwarded = recorded.count == 1 && recorded.caster == &caster &&
        recorded.spell == &spell && recorded.context == &context && recorded.flags == 0xA5;
    ContinuePowerCall(PowerHandling::consume, RecordVanillaCall, &caster, &spell, &context, 0xA5);
    struct Case { const char* name; bool passes; };
    const Case cases[]{
        {"Live Sense Star Stuff requests retirement",
            DecidePowerAction(senseStarStuffForm, TargetSearch::liveMatches) == PowerAction::retire},
        {"Inactive Sense Star Stuff passes to vanilla",
            DecidePowerAction(senseStarStuffForm, TargetSearch::noLiveMatches) == PowerAction::passThrough},
        {"Unavailable discovery passes to vanilla",
            DecidePowerAction(senseStarStuffForm, TargetSearch::unavailable) == PowerAction::passThrough},
        {"An unrelated selected power passes to vanilla even while Sense Star Stuff is active",
            DecidePowerAction(0x1234, TargetSearch::liveMatches) == PowerAction::passThrough},
        {"Unresolved selection passes to vanilla",
            DecidePowerAction(0, TargetSearch::liveMatches) == PowerAction::passThrough},
        {"Live player-owned Sense Star Stuff can be retired",
            IsRetirementMatch(senseStarStuffForm, 9, 9, true)},
        {"An unrelated spell is excluded",
            !IsRetirementMatch(0x1234, 9, 9, true)},
        {"Another caster's Sense Star Stuff is excluded",
            !IsRetirementMatch(senseStarStuffForm, 20, 9, true)},
        {"Missing actor identities are excluded",
            !IsRetirementMatch(senseStarStuffForm, 0, 0, true)},
        {"An effect already retiring or finished is excluded",
            !IsRetirementMatch(senseStarStuffForm, 9, 9, false)},
        {"A missing runtime image passes to vanilla",
            ([&] { bool accepted = true; return HandleStarfieldPower(nullptr, 0x01100F40, senseStarStuffForm, accepted) == PowerHandling::passThrough && !accepted; })()},
        {"An unsupported runtime passes to vanilla before reading the executable",
            ([&] { bool accepted = true; return HandleStarfieldPower(&placeholder, 0, senseStarStuffForm, accepted) == PowerHandling::passThrough && !accepted; })()},
        {"An unrelated power passes to vanilla before reading the executable",
            ([&] { bool accepted = true; return HandleStarfieldPower(&placeholder, 0x01100F40, 0x1234, accepted) == PowerHandling::passThrough && !accepted; })()},
        {"Pass-through forwards the complete vanilla call once", forwarded},
        {"Consumed requests skip the original cast call", recorded.count == 1}
    };
    bool passed = true;
    for (const auto& test : cases) {
        if (!test.passes) {
            std::fprintf(stderr, "FAIL: %s\n", test.name);
            passed = false;
        }
    }
    if (passed) std::printf("%zu Power policy cases passed.\n", sizeof(cases) / sizeof(*cases));
    return RunRetirementBatchTests() && passed ? 0 : 1;
}
