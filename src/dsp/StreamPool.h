#pragma once

#include "dsp/DspTypes.h"
#include "dsp/VoiceChain.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

namespace ts3ve::dsp {

constexpr std::size_t kMaxStreamSlots = 64;

// Pre-allocated, fixed-size pool of per-client VoiceChain processors.
// Control/UI threads serialize binding & param updates via controlMutex_.
// The TeamSpeak audio thread performs strictly wait-free, zero-allocation reads
// using SeqLock metadata snapshots.
class StreamPool {
public:
    explicit StreamPool(double sampleRate = kDefaultSampleRate);

    // Control-thread APIs (may take controlMutex_).
    void SetGlobalState(bool enabled, bool bypass) noexcept;
    bool IsGlobalEnabled() const noexcept { return globalEnabled_.load(std::memory_order_relaxed); }
    bool IsGlobalBypass() const noexcept { return globalBypass_.load(std::memory_order_relaxed); }

    // Returns assigned slot index [0, kMaxStreamSlots), or -1 if pool is full.
    int BindOrUpdateSlot(std::uint64_t schId,
                         std::uint16_t clientId,
                         const EnhancerParams& params,
                         bool resetState = false);

    bool UpdateSlotParams(int slotIndex, const EnhancerParams& params);
    void UnbindSlot(std::uint64_t schId, std::uint16_t clientId);
    void UnbindServer(std::uint64_t schId);
    void UnbindAll();
    int FindSlotIndex(std::uint64_t schId, std::uint16_t clientId) const;

    // Audio-thread API: zero locks, zero allocations, wait-free lookup.
    // Returns true if a bound slot processed the buffer, false if skipped.
    bool ProcessPlaybackPcm16(std::uint64_t schId,
                              std::uint16_t clientId,
                              std::int16_t* samples,
                              int frameCount,
                              int channels,
                              std::uint64_t nowTickMs = 0) noexcept;

    // UI-thread telemetry (relaxed atomic snapshot, zero locks).
    MeterSnapshot GetSlotMeters(int slotIndex) const noexcept;
    bool IsSlotActive(int slotIndex) const noexcept;

    // Outgoing microphone processing (v1.1: shared VoiceChain, wait-free SeqLock).
    void SetOutgoingParams(const EnhancerParams& params) noexcept;
    bool ProcessOutgoingPcm16(std::int16_t* samples,
                              int frameCount,
                              int channels,
                              std::uint64_t nowTickMs = 0) noexcept;
    void BeginOutgoingCalibration(int sampleFrames) noexcept;
    bool IsOutgoingCalibrating() const noexcept;
    MeterSnapshot GetOutgoingMeters() const noexcept;
    VoiceChain& OutgoingChain() noexcept { return outgoingChain_; }

private:
    struct StreamSlot {
        std::atomic<bool> active{false};
        std::atomic<std::uint32_t> bindingSeq{0}; // Changes only on bind/unbind
        std::atomic<std::uint32_t> paramSeq{0};   // Changes on slider/preset updates
        std::atomic<bool> resetRequested{false};
        std::atomic_flag audioBusy = ATOMIC_FLAG_INIT;

        // Guarded by bindingSeq SeqLock (written only under controlMutex_).
        std::uint64_t schId = 0;
        std::uint16_t clientId = 0;

        // Guarded by paramSeq SeqLock (written only under controlMutex_).
        EnhancerParams params{};

        // Touched exclusively by audio thread during active processing.
        EnhancerParams cachedParams{};
        VoiceChain chain{};
    };

    void WriteSlotBindingLocked(StreamSlot& slot,
                                std::uint64_t schId,
                                std::uint16_t clientId,
                                const EnhancerParams& params,
                                bool markActive,
                                bool requestReset) noexcept;

    void WriteSlotParamsLocked(StreamSlot& slot, const EnhancerParams& params) noexcept;

    double sampleRate_ = kDefaultSampleRate;
    std::atomic<bool> globalEnabled_{true};
    std::atomic<bool> globalBypass_{false};

    mutable std::mutex controlMutex_;
    // Heap-allocated once at construction so StreamPool never overflows a caller's stack.
    // Still strictly zero allocation during audio callbacks.
    std::unique_ptr<std::array<StreamSlot, kMaxStreamSlots>> slots_;

    // Lock-free outgoing microphone slot (v1.1).
    std::atomic<std::uint32_t> outgoingSeq_{0};
    std::atomic_flag outgoingBusy_ = ATOMIC_FLAG_INIT;
    EnhancerParams outgoingParams_{};
    EnhancerParams outgoingCachedParams_{};
    VoiceChain outgoingChain_;
};

} // namespace ts3ve::dsp
