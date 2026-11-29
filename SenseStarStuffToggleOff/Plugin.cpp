#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>

#include "PluginAPI.h"
#include "AgeGateRelay.h"
#include "ImmediateInstancePolicy.h"
#include "PowerPolicy.h"
#include "StarfieldRetirement.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <vector>

#ifdef SSTS_MEASURE_POWER
#include <cwchar>
#endif

namespace
{
    using namespace sense_star_stuff;
    constexpr std::uint32_t runtime = 0x01100F40;
    constexpr std::uintptr_t callSite = 0x12BE730;
    constexpr std::uintptr_t vanillaCast = 0x1756E70;
    std::byte* image{};
    constexpr std::size_t ownershipCapacity = 8192;
    CancellationVisualSet<ownershipCapacity> cancellationOwners{};
    SRWLOCK correctionLock = SRWLOCK_INIT;
    SRWLOCK trackingLock = SRWLOCK_INIT;
    volatile LONG activeOwnerships{};
    std::int64_t counterFrequency{};
    thread_local std::uint32_t cleanupCaster{};
    thread_local std::uint32_t pendingHandle{};
    thread_local std::uint32_t pendingCaster{};
    thread_local std::uintptr_t focusedVisual{};
    thread_local bool correctionJobAvailable{};
    thread_local unsigned powerCallbackDepth{};

    template<class T>
    T ReadField(const void* object, std::size_t offset) noexcept
    {
        T value{};
        std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof(value));
        return value;
    }

    void RefreshActiveOwners() noexcept
    {
        InterlockedExchange(&activeOwnerships, static_cast<LONG>(cancellationOwners.Active()));
    }

    void ObserveRetirement(RetirementEvent event, std::uintptr_t first,
        std::uintptr_t second, std::uintptr_t third) noexcept
    {
        if (event != RetirementEvent::batchBegin && event != RetirementEvent::request &&
            event != RetirementEvent::result) return;
        AcquireSRWLockExclusive(&correctionLock);
        if (event == RetirementEvent::batchBegin) {
            cancellationOwners.Clear();
            RefreshActiveOwners();
            pendingHandle = pendingCaster = 0;
        } else if (event == RetirementEvent::request) {
            pendingHandle = static_cast<std::uint32_t>(first);
            pendingCaster = static_cast<std::uint32_t>(second);
            if (!cancellationOwners.Begin(pendingHandle, pendingCaster)) {
                pendingHandle = pendingCaster = 0;
            }
            RefreshActiveOwners();
        } else {
            LARGE_INTEGER now{};
            const auto validTime = counterFrequency > 0 && QueryPerformanceCounter(&now);
            const auto deadline = validTime ? now.QuadPart + 30 * counterFrequency : 0;
            const bool confirmed = cancellationOwners.Confirm(static_cast<std::uint32_t>(first),
                static_cast<std::uint32_t>(second), third != 0, deadline);
            (void)confirmed;
            pendingHandle = pendingCaster = 0;
            RefreshActiveOwners();
        }
        ReleaseSRWLockExclusive(&correctionLock);
    }

    void ObserveCleanup(void* effect)
    {
        const auto previousCaster = cleanupCaster;
        cleanupCaster = 0;
        const auto spell = ReadField<void*>(effect, 0x58);
        if (spell && ReadField<std::uint32_t>(spell, 0x28) == senseStarStuffForm) {
            cleanupCaster = ReadField<std::uint32_t>(effect, 0x44);
        }
        reinterpret_cast<void(*)(void*)>(image + 0x1742590)(effect);
        cleanupCaster = previousCaster;
    }

    void ObserveStop(void* visual, std::uint8_t stop)
    {
        const auto vtable = ReadField<void*>(visual, 0);
        const auto setter = ReadField<void(*)(void*, std::uint8_t)>(vtable, 0x270);
        if (cleanupCaster && pendingHandle && pendingCaster && stop &&
            reinterpret_cast<std::uintptr_t>(setter) == reinterpret_cast<std::uintptr_t>(image + 0x17788C0)) {
            const auto handle = ReadField<std::uint32_t>(visual, 0x30);
            if (handle == pendingHandle && cleanupCaster == pendingCaster) {
                AcquireSRWLockExclusive(&correctionLock);
                cancellationOwners.Observe(reinterpret_cast<std::uintptr_t>(visual), handle, cleanupCaster);
                ReleaseSRWLockExclusive(&correctionLock);
            }
        }
        setter(visual, stop);
    }

    bool IsCancellationVisualEligible(void* visual) noexcept
    {
        if (!InterlockedCompareExchange(&activeOwnerships, 0, 0) || !visual ||
            ReadField<std::uint8_t>(visual, 0x38) == 0) return false;
        const auto address = reinterpret_cast<std::uintptr_t>(visual);
        const auto handle = ReadField<std::uint32_t>(visual, 0x30);
        AcquireSRWLockShared(&correctionLock);
        const bool tracked = cancellationOwners.Contains(address, handle);
        LARGE_INTEGER now{};
        const bool eligible = tracked && QueryPerformanceCounter(&now) &&
            cancellationOwners.Matches(address, handle, now.QuadPart);
        ReleaseSRWLockShared(&correctionLock);
        return eligible;
    }

    struct InstanceJob
    {
        std::uintptr_t address{};
        std::uintptr_t visual{};
        std::uint64_t key{};
        InstanceRemovalMode mode{};
    };

    std::array<InstanceJob, ownershipCapacity> instanceJobs{};
    thread_local std::uint64_t instanceRequestKey{};
    thread_local InstanceJob runningInstance{};

    constexpr std::uint64_t InstanceKey(std::uint32_t id, std::uint8_t stop) noexcept
    {
        return id | (static_cast<std::uint64_t>(stop) << 32);
    }

    void ObserveInstanceRequest(std::uint32_t id, std::uint8_t stop)
    {
        const auto previous = instanceRequestKey;
        instanceRequestKey = focusedVisual && id ? InstanceKey(id, stop) : 0;
        reinterpret_cast<void(*)(std::uint32_t, std::uint8_t)>(image + 0x03E82C0)(id, stop);
        correctionJobAvailable = false;
        instanceRequestKey = previous;
    }

    void* ObserveInstanceAllocation(void* queue, void* allocation, std::size_t size, std::size_t alignment)
    {
        const auto allocate = reinterpret_cast<void*(*)(void*, void*, std::size_t, std::size_t)>(image + 0x22CDF60);
        const auto job = allocate(queue, allocation, size, alignment);
        if (job && instanceRequestKey) {
            const auto address = reinterpret_cast<std::uintptr_t>(job);
            AcquireSRWLockExclusive(&trackingLock);
            const auto occupied = std::ranges::find_if(instanceJobs, [&](const auto& entry) {
                return entry.address == address;
            });
            auto slot = std::ranges::find_if(instanceJobs, [](const auto& entry) { return !entry.address; });
            bool recorded = occupied == instanceJobs.end() && slot != instanceJobs.end();
            if (recorded) {
                const auto id = static_cast<std::uint32_t>(instanceRequestKey);
                bool eligible = correctionJobAvailable && (instanceRequestKey >> 32) == 1;
                LARGE_INTEGER now{};
                eligible = eligible && counterFrequency > 0 && QueryPerformanceCounter(&now);
                const auto deadline = eligible ? now.QuadPart + 2 * counterFrequency : 0;
                *slot = {address, focusedVisual, instanceRequestKey, {id, eligible, deadline}};
                if (eligible) correctionJobAvailable = false;
            } else {
                if (occupied != instanceJobs.end()) *occupied = {};
                correctionJobAvailable = false;
            }
            ReleaseSRWLockExclusive(&trackingLock);
        }
        return job;
    }

    void ObserveInstanceWorker(void* manager, const void* payload)
    {
        const auto address = reinterpret_cast<std::uintptr_t>(payload) - 0x18;
        InstanceJob matched{};
        {
            AcquireSRWLockExclusive(&trackingLock);
            const auto slot = std::ranges::find_if(instanceJobs, [&](const auto& entry) {
                return entry.address == address;
            });
            if (slot != instanceJobs.end()) {
                matched = *slot;
                *slot = {};
            }
            ReleaseSRWLockExclusive(&trackingLock);
        }
        const auto previous = runningInstance;
        runningInstance = {};
        if (matched.address && InstanceKey(ReadField<std::uint32_t>(payload, 0),
                ReadField<std::uint8_t>(payload, 4)) == matched.key) {
            runningInstance = matched;
        }
        reinterpret_cast<void(*)(void*, const void*)>(image + 0x03E5FD0)(manager, payload);
        runningInstance = previous;
    }

    std::uint8_t ObserveInstanceRemoval(void* manager, void* entry, std::uint8_t stop)
    {
        const auto remove = reinterpret_cast<std::uint8_t(*)(void*, void*, std::uint8_t)>(image + 0x03E6160);
        auto mode = stop;
        if (runningInstance.address && runningInstance.mode.eligible && entry) {
            if (const auto instance = ReadField<void*>(entry, 0)) {
                LARGE_INTEGER now{};
                if (QueryPerformanceCounter(&now)) {
                    mode = runningInstance.mode.Select(ReadField<std::uint32_t>(instance, 0x158), stop, now.QuadPart);
                }
            }
        }
        const auto accepted = remove(manager, entry, mode);
        return accepted;
    }

    void ObserveManagerCleanup(void* visual)
    {
        const auto vtable = ReadField<void*>(visual, 0);
        const auto cleanup = ReadField<void(*)(void*)>(vtable, 0x1C8);
        const auto address = reinterpret_cast<std::uintptr_t>(visual);
        const auto handle = ReadField<std::uint32_t>(visual, 0x30);
        const auto previousFocus = focusedVisual;
        const auto previousCorrection = correctionJobAvailable;
        correctionJobAvailable = false;
        bool owned = false;
        if (vtable == image + 0x4CA6258) {
            AcquireSRWLockShared(&correctionLock);
            owned = cancellationOwners.Contains(address, handle);
            ReleaseSRWLockShared(&correctionLock);
        }
        LARGE_INTEGER now{};
        if (owned && QueryPerformanceCounter(&now)) {
            AcquireSRWLockExclusive(&correctionLock);
            correctionJobAvailable = cancellationOwners.Claim(address, handle, now.QuadPart);
            RefreshActiveOwners();
            ReleaseSRWLockExclusive(&correctionLock);
        }
        focusedVisual = correctionJobAvailable ? address : 0;
        cleanup(visual);
        if (owned) {
            AcquireSRWLockExclusive(&correctionLock);
            cancellationOwners.Revoke(address, handle);
            RefreshActiveOwners();
            ReleaseSRWLockExclusive(&correctionLock);
        }
        focusedVisual = previousFocus;
        correctionJobAvailable = previousCorrection;
    }

#ifdef SSTS_MEASURE_POWER
    struct TimingSamples
    {
        std::int64_t frequency;
        struct Sample { std::int64_t ticks; std::int64_t consumed; };
        std::array<Sample, 32> samples;
    };
    TimingSamples* timings{};
    std::size_t nextTimingSample{};

    void PrepareTiming()
    {
        LARGE_INTEGER frequency{};
        wchar_t temp[MAX_PATH], path[MAX_PATH];
        const auto length = GetTempPathW(MAX_PATH, temp);
        if (!length || length > MAX_PATH - 64 || !QueryPerformanceFrequency(&frequency)) {
            return;
        }
        swprintf_s(path, L"%lsSSTS-Power-%lu.bin", temp, GetCurrentProcessId());
        const HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
            nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return;
        }
        const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, sizeof(TimingSamples), nullptr);
        if (mapping) {
            timings = static_cast<TimingSamples*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(TimingSamples)));
            CloseHandle(mapping);
        }
        CloseHandle(file);
        if (timings) {
            *timings = {};
            timings->frequency = frequency.QuadPart;
        }
    }
#endif

    std::uint32_t PlayCancellationCue() noexcept
    {
        constexpr std::uintptr_t postEventRva = 0x2CD4E10;
        constexpr std::uint32_t releaseEvent = 3870625827u;
        constexpr std::uint64_t playerAudioObject = 2;
        constexpr unsigned char expected[]{0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10};
        if (std::memcmp(image + postEventRva, expected, sizeof(expected)) != 0) {
            return 0;
        }

        using PostEvent = std::uint32_t(*)(std::uint32_t, std::uint64_t, std::uint32_t, void*,
            void*, std::uint32_t, void*, std::uint32_t);
        return reinterpret_cast<PostEvent>(image + postEventRva)(
            releaseEvent, playerAudioObject, 0, nullptr, nullptr, 0, nullptr, 0);
    }

    bool VerifyExecutable()
    {
        constexpr std::array<unsigned char, 32> expected{
            0x7E, 0x9A, 0xDB, 0x14, 0x14, 0xA8, 0xE1, 0xB3, 0x25, 0xE5, 0xE1, 0xF0, 0x97, 0xB9, 0xB1, 0x7B,
            0x78, 0xDE, 0xB7, 0xEE, 0xBE, 0xDA, 0x37, 0xA3, 0x33, 0x35, 0x1A, 0x43, 0xA6, 0x0F, 0x9D, 0x28
        };
        wchar_t path[32768];
        const DWORD length = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        if (!length || length >= std::size(path)) {
            return false;
        }
        const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return false;
        }
        LARGE_INTEGER size{};
        HANDLE mapping{};
        if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= MAXDWORD) {
            mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
        }
        bool verified = false;
        if (mapping) {
            if (const auto* data = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) {
                std::array<unsigned char, expected.size()> actual{};
                verified = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                    const_cast<PUCHAR>(static_cast<const unsigned char*>(data)),
                    static_cast<ULONG>(size.QuadPart), actual.data(),
                    static_cast<ULONG>(actual.size())) == 0 && actual == expected;
                UnmapViewOfFile(data);
            }
            CloseHandle(mapping);
        }
        CloseHandle(file);
        return verified;
    }

    void InterceptPower(void* caster, void* spell, void* context, std::uint8_t flags)
    {
        std::uint32_t form{};
        if (spell) {
            std::memcpy(&form, static_cast<const std::byte*>(spell) + 0x28, sizeof(form));
        }
#ifdef SSTS_MEASURE_POWER
        LARGE_INTEGER start{};
        const bool measuring = form == senseStarStuffForm && timings &&
            nextTimingSample < timings->samples.size() && QueryPerformanceCounter(&start);
#endif
        const bool senseStarStuff = form == senseStarStuffForm;
        const bool outerBatch = senseStarStuff && powerCallbackDepth++ == 0;
        if (outerBatch) ObserveRetirement(RetirementEvent::batchBegin, form, 0, 0);
        struct ResetPowerDepth
        {
            bool active;
            ~ResetPowerDepth() { if (active) --powerCallbackDepth; }
        } resetDepth{senseStarStuff};
        bool accepted = false;
        const auto handling = HandleStarfieldPower(image, runtime, form, accepted,
            senseStarStuff ? &ObserveRetirement : nullptr);
#ifdef SSTS_MEASURE_POWER
        LARGE_INTEGER end{};
        if (measuring && QueryPerformanceCounter(&end)) {
            timings->samples[nextTimingSample++] = {
                end.QuadPart - start.QuadPart, handling == PowerHandling::consume
            };
        }
#endif
        ContinuePowerCall(handling, reinterpret_cast<VanillaPowerCall>(image + vanillaCast),
            caster, spell, context, flags);
        if (accepted) {
            PlayCancellationCue();
        }
    }

    bool InstallProductionHooks(const SFSEInterface& sfse)
    {
        const auto* pool = static_cast<const SFSETrampolineInterface*>(sfse.QueryInterface(kInterface_Trampoline));
        if (!pool || pool->interfaceVersion != SFSETrampolineInterface::kInterfaceVersion) {
            return false;
        }
        const auto handle = sfse.GetPluginHandle();
        if (handle == kPluginHandle_Invalid) {
            return false;
        }
        struct Hook
        {
            std::uintptr_t rva;
            std::uintptr_t destination;
            std::array<unsigned char, 6> original;
            std::size_t length;
            std::int32_t displacement{};
            DWORD protection{};
        };
        std::array<Hook, 9> hooks{{
            {0x03EF109, reinterpret_cast<std::uintptr_t>(&ObserveInstanceRequest), {0xE8,0xB2,0x91,0xFF,0xFF}, 5},
            {0x03E8314, reinterpret_cast<std::uintptr_t>(&ObserveInstanceAllocation), {0xE8,0x47,0x5C,0xEE,0x01}, 5},
            {0x03EBE48, reinterpret_cast<std::uintptr_t>(&ObserveInstanceWorker), {0xE9,0x83,0xA1,0xFF,0xFF}, 5},
            {0x03E6116, reinterpret_cast<std::uintptr_t>(&ObserveInstanceRemoval), {0xE8,0x45,0,0,0}, 5},
            {callSite, reinterpret_cast<std::uintptr_t>(&InterceptPower), {0xE8,0x3B,0x87,0x49,0}, 5},
            {0x1740617, reinterpret_cast<std::uintptr_t>(&ObserveCleanup), {0xE8,0x74,0x1F,0,0}, 5},
            {0x1742574, reinterpret_cast<std::uintptr_t>(&ObserveStop), {0xFF,0x90,0x70,0x02,0,0}, 6},
            {0x18CC85C, reinterpret_cast<std::uintptr_t>(&ObserveManagerCleanup), {0xFF,0x90,0xC8,0x01,0,0}, 6},
            {0x18CE010, reinterpret_cast<std::uintptr_t>(&ObserveManagerCleanup), {0xFF,0x90,0xC8,0x01,0,0}, 6}
        }};
        struct Patch
        {
            std::uintptr_t rva{};
            std::size_t length{};
            std::array<unsigned char, 8> original{};
            std::array<unsigned char, 8> replacement{};
            DWORD protection{};
        };
        std::array<Patch, hooks.size() + 1> patches{};
        constexpr unsigned char absoluteJump[]{0xFF,0x25,0,0,0,0};
        for (std::size_t i = 0; i < hooks.size(); ++i) {
            auto& hook = hooks[i];
            if (std::memcmp(image + hook.rva, hook.original.data(), hook.length) != 0) return false;
            const auto relaySize = sizeof(absoluteJump) + sizeof(hook.destination);
            auto* relay = static_cast<std::byte*>(pool->AllocateFromBranchPool(handle, relaySize));
            if (!relay) return false;
            std::memcpy(relay, absoluteJump, sizeof(absoluteJump));
            std::memcpy(relay + sizeof(absoluteJump), &hook.destination, sizeof(hook.destination));
            if (!FlushInstructionCache(GetCurrentProcess(), relay, relaySize)) return false;
            const auto delta = reinterpret_cast<std::intptr_t>(relay) -
                reinterpret_cast<std::intptr_t>(image + hook.rva + 5);
            if (delta < INT32_MIN || delta > INT32_MAX) return false;
            hook.displacement = static_cast<std::int32_t>(delta);
            auto& patch = patches[i];
            patch.rva = hook.rva;
            patch.length = hook.length;
            std::copy_n(hook.original.begin(), hook.length, patch.original.begin());
            patch.replacement[0] = hook.original[0] == 0xE9 ? 0xE9 : 0xE8;
            std::memcpy(patch.replacement.data() + 1, &hook.displacement, sizeof(hook.displacement));
            std::fill(patch.replacement.begin() + 5, patch.replacement.begin() + hook.length,
                static_cast<unsigned char>(0x90));
        }

        constexpr std::uintptr_t ageRva = 0x177C579;
        constexpr std::array<unsigned char, 7> ageOriginal{0xC5,0xF8,0x2F,0x47,0x1C,0x76,0x04};
        if (std::memcmp(image + ageRva, ageOriginal.data(), ageOriginal.size()) != 0) return false;
        std::vector<unsigned char> relayCode;
        AgeGateRelayLayout layout{};
        const auto ageSite = reinterpret_cast<std::uintptr_t>(image + ageRva);
        if (!BuildAgeGateRelay(reinterpret_cast<std::uintptr_t>(&IsCancellationVisualEligible),
                ageSite, ageSite, relayCode, layout)) return false;
        auto* ageRelay = static_cast<std::byte*>(pool->AllocateFromBranchPool(handle, relayCode.size()));
        if (!ageRelay || !BuildAgeGateRelay(reinterpret_cast<std::uintptr_t>(&IsCancellationVisualEligible),
                reinterpret_cast<std::uintptr_t>(ageRelay), ageSite, relayCode, layout)) return false;
        const auto ageDelta = reinterpret_cast<std::intptr_t>(ageRelay) -
            reinterpret_cast<std::intptr_t>(image + ageRva + 5);
        if (ageDelta < INT32_MIN || ageDelta > INT32_MAX) return false;
        std::memcpy(ageRelay, relayCode.data(), relayCode.size());
        if (!FlushInstructionCache(GetCurrentProcess(), ageRelay, relayCode.size())) return false;
        auto& agePatch = patches.back();
        agePatch.rva = ageRva;
        agePatch.length = ageOriginal.size();
        std::copy(ageOriginal.begin(), ageOriginal.end(), agePatch.original.begin());
        agePatch.replacement[0] = 0xE9;
        const auto relativeAge = static_cast<std::int32_t>(ageDelta);
        std::memcpy(agePatch.replacement.data() + 1, &relativeAge, sizeof(relativeAge));
        agePatch.replacement[5] = agePatch.replacement[6] = 0x90;

        std::size_t writable = 0;
        for (auto& patch : patches) {
            if (!VirtualProtect(image + patch.rva, patch.length, PAGE_EXECUTE_READWRITE, &patch.protection)) break;
            ++writable;
        }
        if (writable != patches.size()) {
            while (writable) {
                auto& patch = patches[--writable];
                DWORD ignored{};
                VirtualProtect(image + patch.rva, patch.length, patch.protection, &ignored);
            }
            return false;
        }
        for (const auto& patch : patches) std::memcpy(image + patch.rva, patch.replacement.data(), patch.length);
        bool flushed = true;
        for (const auto& patch : patches) {
            flushed = FlushInstructionCache(GetCurrentProcess(), image + patch.rva, patch.length) != FALSE && flushed;
        }
        bool protectionsRestored = true;
        while (writable) {
            auto& patch = patches[--writable];
            DWORD ignored{};
            if (!VirtualProtect(image + patch.rva, patch.length, patch.protection, &ignored)) {
                protectionsRestored = false;
                VirtualProtect(image + patch.rva, patch.length, patch.protection, &ignored);
            }
        }
        // Hooks already point into this module. Even if a late cache/protection
        // operation reports failure, returning success keeps SFSE from unloading it.
        (void)flushed;
        (void)protectionsRestored;
        return true;
    }
}

extern "C" {
    __declspec(dllexport) SFSEPluginVersionData SFSEPlugin_Version{
        SFSEPluginVersionData::kVersion, 1, "Sense Star Stuff Toggle Off", "RubixRevenge",
        0, SFSEPluginVersionData::kStructureIndependence_1_14_70_Layout, {runtime}, 0, 0, 0
    };

    __declspec(dllexport) bool SFSEPlugin_Load(const SFSEInterface* sfse)
    {
        if (!sfse || sfse->interfaceVersion != SFSEInterface::kInterfaceVersion ||
            sfse->runtimeVersion != runtime || !VerifyExecutable()) {
            return false;
        }
        image = reinterpret_cast<std::byte*>(GetModuleHandleW(nullptr));
        LARGE_INTEGER frequency{};
        if (!image || !QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) {
            return false;
        }
        counterFrequency = frequency.QuadPart;
        if (!InstallProductionHooks(*sfse)) {
            return false;
        }
#ifdef SSTS_MEASURE_POWER
        PrepareTiming();
#endif
        return true;
    }
}
