#pragma once

#include <cstdint>
#include <array>
#include <cstddef>

namespace sense_star_stuff
{
    // Single-target experimental gate. Tokens are scalar identities only.
    class CancellationVisual
    {
    public:
        void Begin(std::uint32_t handle, std::uint32_t caster) noexcept
        {
            *this = {};
            handle_ = handle;
            caster_ = caster;
        }

        void Observe(std::uintptr_t visual, std::uint32_t handle, std::uint32_t caster) noexcept
        {
            if (confirmed_ || !visual || !handle_ || !caster_ || handle_ != handle || caster_ != caster) {
                return;
            }
            ambiguous_ |= visual_ && visual_ != visual;
            visual_ = visual;
        }

        void Confirm(std::uint32_t handle, std::uint32_t caster, bool accepted, std::int64_t deadline) noexcept
        {
            if (!accepted || !visual_ || ambiguous_ || handle != handle_ || caster != caster_ || deadline <= 0) {
                *this = {};
                return;
            }
            confirmed_ = true;
            deadline_ = deadline;
        }

        [[nodiscard]] bool Claim(std::uintptr_t visual, std::uint32_t handle, std::int64_t now) noexcept
        {
            if (!Matches(visual, handle, now)) {
                return false;
            }
            *this = {};
            return true;
        }

        [[nodiscard]] bool Matches(std::uintptr_t visual, std::uint32_t handle, std::int64_t now) const noexcept
        {
            return confirmed_ && visual && handle && now && now <= deadline_ &&
                visual_ == visual && handle_ == handle;
        }

        [[nodiscard]] std::uintptr_t Visual() const noexcept { return confirmed_ ? visual_ : 0; }
        void Invalidate() noexcept { *this = {}; }

    private:
        std::uintptr_t visual_{};
        std::uint32_t handle_{};
        std::uint32_t caster_{};
        std::int64_t deadline_{};
        bool ambiguous_{};
        bool confirmed_{};
    };

    // Fixed-capacity, exact-identity ownership set for one cancellation batch.
    // Visual lookup is open-addressed; actor request lookup stays bounded to the
    // roster capacity and occurs only on request/confirmation callbacks.
    template<std::size_t capacity>
    class CancellationVisualSet
    {
        static_assert(capacity > 0 && (capacity & (capacity - 1)) == 0);
        static constexpr std::size_t mapCapacity = capacity * 2;

        struct Owner
        {
            CancellationVisual policy{};
            std::uint32_t handle{};
            std::uint32_t caster{};
            unsigned observed{};
            bool occupied{};
        };

        struct VisualSlot
        {
            std::uintptr_t visual{};
            std::uint32_t handle{};
            std::size_t owner{};
            std::uint8_t state{}; // 0 empty, 1 live, 2 tombstone
        };

    public:
        [[nodiscard]] bool Begin(std::uint32_t handle, std::uint32_t caster) noexcept
        {
            if (!handle || !caster) return false;
            const auto existing = FindOwner(handle, caster);
            if (existing != capacity) {
                InvalidateOwner(existing);
                return false;
            }
            for (std::size_t i = 0; i < owners_.size(); ++i) {
                if (!owners_[i].occupied) {
                    owners_[i] = {};
                    owners_[i].occupied = true;
                    owners_[i].handle = handle;
                    owners_[i].caster = caster;
                    owners_[i].policy.Begin(handle, caster);
                    return true;
                }
            }
            return false;
        }

        void Observe(std::uintptr_t visual, std::uint32_t handle, std::uint32_t caster) noexcept
        {
            const auto i = FindOwner(handle, caster);
            if (i != capacity) owners_[i].policy.Observe(visual, handle, caster);
        }

        [[nodiscard]] bool Confirm(std::uint32_t handle, std::uint32_t caster,
            bool accepted, std::int64_t deadline) noexcept
        {
            const auto i = FindOwner(handle, caster);
            if (i == capacity) return false;
            auto& owner = owners_[i];
            owner.policy.Confirm(handle, caster, accepted, deadline);
            const auto visual = owner.policy.Visual();
            if (!visual) {
                owner = {};
                return false;
            }
            const auto slot = InsertVisual(visual, handle, i);
            if (slot == mapCapacity) {
                InvalidateOwner(i);
                return false;
            }
            return true;
        }

        [[nodiscard]] bool Matches(std::uintptr_t visual, std::uint32_t handle,
            std::int64_t now) const noexcept
        {
            const auto slot = FindVisual(visual, handle);
            if (slot == mapCapacity) return false;
            const auto& owner = owners_[visuals_[slot].owner];
            return owner.occupied && owner.policy.Matches(visual, handle, now);
        }

        [[nodiscard]] bool Contains(std::uintptr_t visual, std::uint32_t handle) const noexcept
        {
            return FindVisual(visual, handle) != mapCapacity;
        }

        [[nodiscard]] bool Mark(std::uintptr_t visual, std::uint32_t handle, unsigned mask) noexcept
        {
            const auto slot = FindVisual(visual, handle);
            if (slot == mapCapacity) return false;
            auto& owner = owners_[visuals_[slot].owner];
            if (!owner.occupied || (owner.observed & mask)) return false;
            owner.observed |= mask;
            return true;
        }

        [[nodiscard]] bool Claim(std::uintptr_t visual, std::uint32_t handle,
            std::int64_t now) noexcept
        {
            const auto slot = FindVisual(visual, handle);
            if (slot == mapCapacity) return false;
            const auto ownerIndex = visuals_[slot].owner;
            auto& owner = owners_[ownerIndex];
            if (!owner.occupied || !owner.policy.Claim(visual, handle, now)) return false;
            visuals_[slot].state = 2;
            visuals_[slot].visual = 0;
            visuals_[slot].handle = 0;
            owner = {};
            return true;
        }

        void Revoke(std::uintptr_t visual, std::uint32_t handle) noexcept
        {
            const auto slot = FindVisual(visual, handle);
            if (slot == mapCapacity) return;
            const auto ownerIndex = visuals_[slot].owner;
            visuals_[slot].state = 2;
            visuals_[slot].visual = 0;
            visuals_[slot].handle = 0;
            owners_[ownerIndex] = {};
        }

        void RevokeExpired(std::uintptr_t visual, std::uint32_t handle, std::int64_t now) noexcept
        {
            const auto slot = FindVisual(visual, handle);
            if (slot != mapCapacity) {
                const auto ownerIndex = visuals_[slot].owner;
                if (!owners_[ownerIndex].policy.Matches(visual, handle, now)) Revoke(visual, handle);
            }
        }

        void Clear() noexcept
        {
            owners_ = {};
            visuals_ = {};
        }

        [[nodiscard]] std::size_t Active() const noexcept
        {
            std::size_t count = 0;
            for (const auto& owner : owners_) count += owner.occupied;
            return count;
        }

    private:
        [[nodiscard]] std::size_t FindOwner(std::uint32_t handle, std::uint32_t caster) const noexcept
        {
            for (std::size_t i = 0; i < owners_.size(); ++i) {
                if (owners_[i].occupied && owners_[i].handle == handle && owners_[i].caster == caster) return i;
            }
            return capacity;
        }

        [[nodiscard]] std::size_t FindVisual(std::uintptr_t visual, std::uint32_t handle) const noexcept
        {
            if (!visual || !handle) return mapCapacity;
            auto slot = Hash(visual, handle);
            for (std::size_t n = 0; n < mapCapacity; ++n, slot = (slot + 1) & (mapCapacity - 1)) {
                const auto& entry = visuals_[slot];
                if (entry.state == 0) return mapCapacity;
                if (entry.state == 1 && entry.visual == visual && entry.handle == handle) return slot;
            }
            return mapCapacity;
        }

        [[nodiscard]] std::size_t InsertVisual(std::uintptr_t visual, std::uint32_t handle,
            std::size_t owner) noexcept
        {
            auto slot = Hash(visual, handle);
            std::size_t tombstone = mapCapacity;
            for (std::size_t n = 0; n < mapCapacity; ++n, slot = (slot + 1) & (mapCapacity - 1)) {
                auto& entry = visuals_[slot];
                if (entry.state == 1 && entry.visual == visual) {
                    const auto prior = entry.owner;
                    entry.state = 2;
                    entry.visual = 0;
                    entry.handle = 0;
                    InvalidateOwner(prior);
                    return mapCapacity;
                }
                if (entry.state == 2 && tombstone == mapCapacity) tombstone = slot;
                if (entry.state == 0) {
                    const auto target = tombstone == mapCapacity ? slot : tombstone;
                    visuals_[target] = {visual, handle, owner, 1};
                    return target;
                }
            }
            if (tombstone != mapCapacity) {
                visuals_[tombstone] = {visual, handle, owner, 1};
                return tombstone;
            }
            return mapCapacity;
        }

        [[nodiscard]] static std::size_t Hash(std::uintptr_t visual, std::uint32_t handle) noexcept
        {
            (void)handle;
            auto value = static_cast<std::uint64_t>(visual >> 4) ^ (static_cast<std::uint64_t>(visual) >> 29);
            value ^= value >> 33;
            value *= 0xff51afd7ed558ccdULL;
            value ^= value >> 33;
            return static_cast<std::size_t>(value) & (mapCapacity - 1);
        }

        void InvalidateOwner(std::size_t ownerIndex) noexcept
        {
            if (ownerIndex >= capacity) return;
            auto& owner = owners_[ownerIndex];
            if (!owner.occupied) return;
            for (auto& slot : visuals_) {
                if (slot.state == 1 && slot.owner == ownerIndex) {
                    slot.state = 2;
                    slot.visual = 0;
                    slot.handle = 0;
                }
            }
            owner = {};
        }

        std::array<Owner, capacity> owners_{};
        std::array<VisualSlot, mapCapacity> visuals_{};
    };

    struct InstanceRemovalMode
    {
        std::uint32_t instance{};
        bool eligible{};
        std::int64_t deadline{};

        [[nodiscard]] std::uint8_t Select(std::uint32_t matched, std::uint8_t nativeMode,
            std::int64_t now) noexcept
        {
            if (!eligible || !instance || instance != matched || nativeMode != 1 ||
                !now || !deadline || now > deadline) {
                if (now && deadline && now > deadline) eligible = false;
                return nativeMode;
            }
            eligible = false;
            return 0;
        }
    };
}
