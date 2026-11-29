#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <vector>

namespace sense_star_stuff
{
    struct AgeGateRelayLayout
    {
        std::size_t correctedBranch{};
        std::size_t correctedPath{};
        std::size_t fallback{};
        std::size_t fallbackContinue{};
        std::size_t correctedContinue{};
        std::size_t continuation{};
        std::size_t tailDisplacement{};
    };

    inline bool BuildAgeGateRelay(std::uintptr_t helper, std::uintptr_t relay,
        std::uintptr_t site, std::vector<unsigned char>& code, AgeGateRelayLayout& layout)
    {
        code.clear();
        const auto emit = [&](std::initializer_list<unsigned char> bytes) {
            code.insert(code.end(), bytes);
        };
        const auto imm64 = [&](std::uintptr_t value) {
            const auto* p = reinterpret_cast<const unsigned char*>(&value);
            code.insert(code.end(), p, p + sizeof(value));
        };
        const auto branch = [&](bool conditional) {
            if (conditional) emit({0x0F, 0x85, 0, 0, 0, 0});
            else emit({0xE9, 0, 0, 0, 0});
            return code.size() - sizeof(std::int32_t);
        };
        const auto patch = [&](std::size_t displacement, std::size_t target) {
            const auto delta = static_cast<std::int64_t>(target) -
                static_cast<std::int64_t>(displacement + sizeof(std::int32_t));
            if (delta < INT32_MIN || delta > INT32_MAX) return false;
            const auto relative = static_cast<std::int32_t>(delta);
            std::memcpy(code.data() + displacement, &relative, sizeof(relative));
            return true;
        };

        emit({0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53});
        emit({0x48, 0x81, 0xEC, 0x88, 0, 0, 0});
        emit({0xF3, 0x0F, 0x7F, 0x44, 0x24, 0x20});
        emit({0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x30});
        emit({0xF3, 0x0F, 0x7F, 0x54, 0x24, 0x40});
        emit({0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x50});
        emit({0xF3, 0x0F, 0x7F, 0x64, 0x24, 0x60});
        emit({0xF3, 0x0F, 0x7F, 0x6C, 0x24, 0x70});
        emit({0x48, 0x89, 0xF9, 0x48, 0xB8});
        imm64(helper);
        emit({0xFF, 0xD0, 0x84, 0xC0});
        emit({0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20});
        emit({0xF3, 0x0F, 0x6F, 0x4C, 0x24, 0x30});
        emit({0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x40});
        emit({0xF3, 0x0F, 0x6F, 0x5C, 0x24, 0x50});
        emit({0xF3, 0x0F, 0x6F, 0x64, 0x24, 0x60});
        emit({0xF3, 0x0F, 0x6F, 0x6C, 0x24, 0x70});
        emit({0x48, 0x8D, 0xA4, 0x24, 0x88, 0, 0, 0});
        emit({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58});
        layout.correctedBranch = branch(true);
        layout.fallback = code.size();
        emit({0xC5, 0xF8, 0x2F, 0x47, 0x1C, 0x76, 0x04});
        emit({0x32, 0xC0, 0xEB, 0x02, 0xB0, 0x01});
        layout.fallbackContinue = branch(false);
        layout.correctedPath = code.size();
        emit({0xB0, 0x01});
        layout.correctedContinue = branch(false);
        layout.continuation = code.size();
        emit({0xE9, 0, 0, 0, 0});
        layout.tailDisplacement = code.size() - sizeof(std::int32_t);

        const auto delta = static_cast<std::int64_t>(site + 13) -
            static_cast<std::int64_t>(relay + layout.continuation + 5);
        if (delta < INT32_MIN || delta > INT32_MAX ||
            !patch(layout.correctedBranch, layout.correctedPath) ||
            !patch(layout.fallbackContinue, layout.continuation) ||
            !patch(layout.correctedContinue, layout.continuation)) {
            return false;
        }
        const auto tail = static_cast<std::int32_t>(delta);
        std::memcpy(code.data() + layout.tailDisplacement, &tail, sizeof(tail));
        return true;
    }
}
