#include "StarfieldRetirement.h"

#include "PowerPolicy.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>

namespace sense_star_stuff
{
    namespace
    {
        constexpr std::uint32_t runtime116244 = 0x01100F40;
        constexpr std::uint32_t playerForm = 0x14;
        constexpr std::uint8_t actorFormType = 0x4B;
        constexpr auto playerToken = std::numeric_limits<std::uint32_t>::max();
        constexpr std::size_t rosterLimit = 8192;
        constexpr std::size_t effectListLimit = 1024;
        constexpr std::uint32_t inactiveFlags = (1u << 17) | (1u << 18) | (1u << 31);
        constexpr std::size_t formIdOffset = 0x28;
        constexpr std::size_t actorMagicTargetOffset = 0xD8;
        constexpr std::uintptr_t rosterLockRva = 0x5F47C08;
        constexpr std::uintptr_t actorTargetGetterRva = 0x199AA70;
        constexpr std::uintptr_t actorListGetterRva = 0x199A710;

        template<class T>
        T Read(const void* object, std::size_t offset)
        {
            T value;
            std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof(value));
            return value;
        }

        class NativeImage
        {
        public:
            explicit NativeImage(void* image) : base_(static_cast<std::byte*>(image)) {}

            template<class T> T At(std::uintptr_t rva) const { return Read<T>(base_, rva); }
            void* Address(std::uintptr_t rva) const { return base_ + rva; }
            template<class T> T Function(std::uintptr_t rva) const
            {
                return reinterpret_cast<T>(Address(rva));
            }

            bool HasExpectedCode() const
            {
                struct Entry { std::uintptr_t rva; std::uint32_t firstBytes; };
                constexpr Entry entries[]{
                    {0x22CC350, 0x245C8948}, {0x2C5C60, 0x04C18348},
                    {actorListGetterRva, 0x50898B48}, {actorTargetGetterRva, 0x8D48D233},
                    {0x17630A0, 0x4DDC8B4C}, {0x2B65E0, 0x49DC8B4C},
                    {0x384600, 0x245C8948}, {0x5DE3B0, 0x08244C89}
                };
                return std::ranges::all_of(entries, [&](const Entry& entry) {
                    return At<std::uint32_t>(entry.rva) == entry.firstBytes;
                });
            }

        private:
            std::byte* base_;
        };

        class ReadLock
        {
        public:
            ReadLock(const NativeImage& image, void* lock) : image_(image), lock_(lock)
            {
                image_.Function<void(*)(void*)>(0x22CC350)(lock_);
            }
            ~ReadLock() { image_.Function<void(*)(void*)>(0x2C5C60)(lock_); }
            ReadLock(const ReadLock&) = delete;
            ReadLock& operator=(const ReadLock&) = delete;

        private:
            const NativeImage& image_;
            void* lock_;
        };

        class Reference
        {
        public:
            Reference(const NativeImage& image, std::uint32_t handle) : image_(image)
            {
                image_.Function<void**(*)(void**, const std::uint32_t*)>(0x2B65E0)(&ref_, &handle);
            }
            ~Reference()
            {
                if (ref_) {
                    image_.Function<void(*)(void*)>(0x384600)(ref_);
                }
            }
            Reference(const Reference&) = delete;
            Reference& operator=(const Reference&) = delete;
            void* Get() const { return ref_; }

        private:
            const NativeImage& image_;
            void* ref_{};
        };

        class Backend final : public RetirementBackend
        {
        public:
            explicit Backend(const NativeImage& image, RetirementObserver observer) : image_(image), observer_(observer) {}

            bool SnapshotTargets(std::vector<std::uint32_t>& targets) override
            {
                player_ = image_.At<void*>(0x5F43230);
                spell_ = image_.Function<void*(*)(std::uint32_t)>(0x5DE3B0)(senseStarStuffForm);
                roster_ = image_.At<void*>(0x5FD9B88);
                wildcard_ = image_.At<std::uint32_t>(0x61FAE94);
                if (!player_ || Read<std::uint32_t>(player_, formIdOffset) != playerForm ||
                    !spell_ || Read<std::uint32_t>(spell_, formIdOffset) != senseStarStuffForm ||
                    Read<void*>(spell_, 0) != image_.Address(0x4B21010) || !roster_) {
                    return false;
                }

                // Reserve before entering the engine lock. The player token is local to this snapshot.
                targets.reserve(rosterLimit + 1);
                targets.push_back(playerToken);
                const ReadLock guard(image_, image_.Address(rosterLockRva));
                constexpr std::size_t headers[]{0x60, 0x80, 0x90, 0x70};
                for (std::size_t tier = 0; tier < std::size(headers); ++tier) {
                    auto* header = Read<void*>(roster_, 0xA0 + tier * sizeof(void*));
                    if (header != static_cast<std::byte*>(roster_) + headers[tier]) {
                        return false;
                    }
                    const auto count = Read<std::uint32_t>(header, 0);
                    const auto* handles = Read<const std::uint32_t*>(header, 8);
                    if (count > rosterLimit + 1 - targets.size() || (count && !handles)) {
                        return false;
                    }
                    for (std::uint32_t i = 0; i < count; ++i) {
                        const auto handle = handles[i];
                        if (!handle || handle == wildcard_) {
                            continue;
                        }
                        if (handle == playerToken) {
                            return false;
                        }
                        targets.push_back(handle);
                    }
                }
                return true;
            }

            RetirementResult RetireTarget(std::uint32_t handle) override
            {
                if (image_.At<void*>(0x5F43230) != player_ || image_.At<void*>(0x5FD9B88) != roster_) {
                    return RetirementResult::unknown;
                }
                if (handle == playerToken) {
                    return RetireActor(player_, handle);
                }
                const Reference ref(image_, handle);
                if (!ref.Get()) {
                    return RetirementResult::noRequest;
                }
                return RetireActor(ref.Get(), handle);
            }

        private:
            RetirementResult RetireActor(void* actor, std::uint32_t handle) const
            {
                const auto* vtable = Read<void*>(actor, 0);
                if (Read<std::uint8_t>(actor, 0x2E) != actorFormType ||
                    Read<void*>(vtable, 0x4E0) != image_.Address(actorTargetGetterRva)) {
                    return RetirementResult::noRequest;
                }
                auto* target = static_cast<std::byte*>(actor) + actorMagicTargetOffset;
                if (Read<void*>(Read<void*>(target, 0), 0x40) != image_.Address(actorListGetterRva)) {
                    return RetirementResult::noRequest;
                }
                void* list = image_.Function<void*(*)(void*)>(actorListGetterRva)(target);
                if (!list) {
                    return RetirementResult::noRequest;
                }

                std::array<std::uint32_t, 32> casterHandles{};
                std::size_t used = 0;
                {
                    const ReadLock guard(image_, list);
                    const auto count = Read<std::uint32_t>(list, 8);
                    const auto* entries = Read<void* const*>(list, 0x10);
                    if (count > effectListLimit || (count && !entries)) {
                        return RetirementResult::noRequest;
                    }
                    for (std::uint32_t i = 0; i < count; ++i) {
                        const auto* effect = entries[i];
                        if (!effect || Read<void*>(effect, 0x58) != spell_ ||
                            (Read<std::uint32_t>(effect, 0x8C) & inactiveFlags)) {
                            continue;
                        }
                        const auto caster = Read<std::uint32_t>(effect, 0x44);
                        if (caster && caster != wildcard_) {
                            const auto end = casterHandles.begin() + used;
                            if (std::find(casterHandles.begin(), end, caster) != end) {
                                continue;
                            }
                            if (used == casterHandles.size()) {
                                return RetirementResult::noRequest;
                            }
                            casterHandles[used++] = caster;
                        }
                    }
                }

                for (std::size_t i = 0; i < used; ++i) {
                    const auto caster = casterHandles[i];
                    const Reference owner(image_, caster);
                    if (owner.Get() == player_) {
                        if (observer_) {
                            observer_(RetirementEvent::request, handle, caster,
                                Read<std::uint32_t>(actor, formIdOffset));
                        }
                        const bool accepted = image_.Function<bool(*)(void*, void*, std::uint32_t, void*)>(
                            0x17630A0)(target, spell_, caster, nullptr);
                        if (observer_) {
                            observer_(RetirementEvent::result, handle, caster, accepted);
                        }
                        return accepted ? RetirementResult::acceptedOrQueued : RetirementResult::noRequest;
                    }
                }
                return RetirementResult::noRequest;
            }

            const NativeImage& image_;
            RetirementObserver observer_{};
            void* player_{};
            void* spell_{};
            void* roster_{};
            std::uint32_t wildcard_{};
        };
    }

    PowerHandling HandleStarfieldPower(void* executable, std::uint32_t runtime, std::uint32_t selectedSpell,
        bool& accepted, RetirementObserver observer)
    {
        accepted = false;
        if (sizeof(void*) != 8 || !executable || runtime != runtime116244 || selectedSpell != senseStarStuffForm) {
            return PowerHandling::passThrough;
        }
        const NativeImage image(executable);
        if (!image.HasExpectedCode()) {
            return PowerHandling::passThrough;
        }
        static RetirementBatch batch;
        Backend backend(image, observer);
        return batch.Handle(selectedSpell, backend, &accepted);
    }
}
