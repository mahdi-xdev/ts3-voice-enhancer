#include "dsp/StreamPool.h"

#include "dsp/DspPresets.h"

namespace ts3ve::dsp {

StreamPool::StreamPool(double sampleRate)
    : sampleRate_(sampleRate),
      slots_(std::make_unique<std::array<StreamSlot, kMaxStreamSlots>>()),
      outgoingChain_(sampleRate) {
    for (auto& slot : *slots_) {
        slot.chain.SetSampleRate(sampleRate);
        slot.params = GetPresetParams(PresetId::Natural);
        slot.cachedParams = slot.params;
    }
    outgoingParams_ = GetPresetParams(PresetId::Broadcast);
    outgoingParams_.enabled = false;
    outgoingCachedParams_ = outgoingParams_;
}

void StreamPool::SetGlobalState(bool enabled, bool bypass) noexcept {
    globalEnabled_.store(enabled, std::memory_order_relaxed);
    globalBypass_.store(bypass, std::memory_order_relaxed);
}

void StreamPool::WriteSlotBindingLocked(StreamSlot& slot,
                                        std::uint64_t schId,
                                        std::uint16_t clientId,
                                        const EnhancerParams& params,
                                        bool markActive,
                                        bool requestReset) noexcept {
    const std::uint32_t bSeq = slot.bindingSeq.load(std::memory_order_relaxed);
    slot.bindingSeq.store(bSeq + 1, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);

    slot.schId = schId;
    slot.clientId = clientId;
    WriteSlotParamsLocked(slot, params);
    if (requestReset) {
        slot.resetRequested.store(true, std::memory_order_release);
    }

    slot.bindingSeq.store(bSeq + 2, std::memory_order_release);
    slot.active.store(markActive, std::memory_order_release);
}

void StreamPool::WriteSlotParamsLocked(StreamSlot& slot, const EnhancerParams& params) noexcept {
    EnhancerParams clamped = params;
    ClampEnhancerParams(clamped);

    const std::uint32_t pSeq = slot.paramSeq.load(std::memory_order_relaxed);
    slot.paramSeq.store(pSeq + 1, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);

    slot.params = clamped;

    slot.paramSeq.store(pSeq + 2, std::memory_order_release);
}

int StreamPool::BindOrUpdateSlot(std::uint64_t schId,
                                 std::uint16_t clientId,
                                 const EnhancerParams& params,
                                 bool resetState) {
    if (schId == 0 || clientId == 0) {
        return -1;
    }

    std::lock_guard<std::mutex> lock(controlMutex_);

    // Update existing slot first.
    for (std::size_t i = 0; i < kMaxStreamSlots; ++i) {
        auto& slot = (*slots_)[i];
        if (slot.active.load(std::memory_order_relaxed)
            && slot.schId == schId && slot.clientId == clientId) {
            WriteSlotParamsLocked(slot, params);
            if (resetState) {
                slot.resetRequested.store(true, std::memory_order_release);
            }
            return static_cast<int>(i);
        }
    }

    // Allocate first free slot.
    for (std::size_t i = 0; i < kMaxStreamSlots; ++i) {
        auto& slot = (*slots_)[i];
        if (!slot.active.load(std::memory_order_relaxed)) {
            WriteSlotBindingLocked(slot, schId, clientId, params, true, true);
            return static_cast<int>(i);
        }
    }

    return -1;
}

bool StreamPool::UpdateSlotParams(int slotIndex, const EnhancerParams& params) {
    if (slotIndex < 0 || static_cast<std::size_t>(slotIndex) >= kMaxStreamSlots) {
        return false;
    }
    std::lock_guard<std::mutex> lock(controlMutex_);
    auto& slot = (*slots_)[static_cast<std::size_t>(slotIndex)];
    if (!slot.active.load(std::memory_order_relaxed)) {
        return false;
    }
    WriteSlotParamsLocked(slot, params);
    return true;
}

void StreamPool::UnbindSlot(std::uint64_t schId, std::uint16_t clientId) {
    std::lock_guard<std::mutex> lock(controlMutex_);
    for (auto& slot : *slots_) {
        if (slot.active.load(std::memory_order_relaxed)
            && slot.schId == schId && slot.clientId == clientId) {
            WriteSlotBindingLocked(slot, 0, 0, GetPresetParams(PresetId::Natural), false, true);
            slot.chain.ResetMeters();
        }
    }
}

void StreamPool::UnbindServer(std::uint64_t schId) {
    std::lock_guard<std::mutex> lock(controlMutex_);
    for (auto& slot : *slots_) {
        if (slot.active.load(std::memory_order_relaxed) && slot.schId == schId) {
            WriteSlotBindingLocked(slot, 0, 0, GetPresetParams(PresetId::Natural), false, true);
            slot.chain.ResetMeters();
        }
    }
}

void StreamPool::UnbindAll() {
    std::lock_guard<std::mutex> lock(controlMutex_);
    for (auto& slot : *slots_) {
        if (slot.active.load(std::memory_order_relaxed)) {
            WriteSlotBindingLocked(slot, 0, 0, GetPresetParams(PresetId::Natural), false, true);
            slot.chain.ResetMeters();
        }
    }
}

int StreamPool::FindSlotIndex(std::uint64_t schId, std::uint16_t clientId) const {
    std::lock_guard<std::mutex> lock(controlMutex_);
    for (std::size_t i = 0; i < kMaxStreamSlots; ++i) {
        const auto& slot = (*slots_)[i];
        if (slot.active.load(std::memory_order_relaxed)
            && slot.schId == schId && slot.clientId == clientId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool StreamPool::ProcessPlaybackPcm16(std::uint64_t schId,
                                      std::uint16_t clientId,
                                      std::int16_t* samples,
                                      int frameCount,
                                      int channels,
                                      std::uint64_t nowTickMs) noexcept {
    if (!samples || frameCount <= 0 || channels <= 0 || channels > kMaxChannels) {
        return false;
    }
    if (schId == 0 || clientId == 0) {
        return false;
    }

    const bool gEnabled = globalEnabled_.load(std::memory_order_relaxed);
    const bool gBypass = globalBypass_.load(std::memory_order_relaxed);

    for (std::size_t i = 0; i < kMaxStreamSlots; ++i) {
        auto& slot = (*slots_)[i];
        if (!slot.active.load(std::memory_order_acquire)) {
            continue;
        }

        const std::uint32_t b1 = slot.bindingSeq.load(std::memory_order_acquire);
        if ((b1 & 1u) != 0u) {
            continue;
        }

        const std::uint64_t sSch = slot.schId;
        const std::uint16_t sCid = slot.clientId;

        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint32_t b2 = slot.bindingSeq.load(std::memory_order_relaxed);
        if (b2 != b1 || sSch != schId || sCid != clientId) {
            continue;
        }

        // Prevent hypothetical re-entrant access on the same VoiceChain.
        if (slot.audioBusy.test_and_set(std::memory_order_acquire)) {
            return false;
        }

        // Confirm slot wasn't rebound after matching identity.
        if (slot.active.load(std::memory_order_acquire)
            && slot.bindingSeq.load(std::memory_order_acquire) == b1) {
            // Try a wait-free parameter snapshot; on writer collision keep cachedParams.
            const std::uint32_t p1 = slot.paramSeq.load(std::memory_order_acquire);
            if ((p1 & 1u) == 0u) {
                const EnhancerParams candidate = slot.params;
                std::atomic_thread_fence(std::memory_order_acquire);
                if (slot.paramSeq.load(std::memory_order_relaxed) == p1) {
                    slot.cachedParams = candidate;
                }
            }

            if (slot.resetRequested.exchange(false, std::memory_order_acq_rel)) {
                slot.chain.Reset();
            }

            EnhancerParams effective = slot.cachedParams;
            if (!gEnabled) {
                effective.enabled = false;
            }
            if (gBypass) {
                effective.bypass = true;
            }

            slot.chain.ProcessPcm16(samples, frameCount, channels, effective, nowTickMs);
            slot.audioBusy.clear(std::memory_order_release);
            return true;
        }

        slot.audioBusy.clear(std::memory_order_release);
        return false;
    }

    return false;
}

MeterSnapshot StreamPool::GetSlotMeters(int slotIndex) const noexcept {
    if (slotIndex < 0 || static_cast<std::size_t>(slotIndex) >= kMaxStreamSlots) {
        return MeterSnapshot{};
    }
    return (*slots_)[static_cast<std::size_t>(slotIndex)].chain.GetMeters();
}

bool StreamPool::IsSlotActive(int slotIndex) const noexcept {
    if (slotIndex < 0 || static_cast<std::size_t>(slotIndex) >= kMaxStreamSlots) {
        return false;
    }
    return (*slots_)[static_cast<std::size_t>(slotIndex)].active.load(std::memory_order_acquire);
}

void StreamPool::SetOutgoingParams(const EnhancerParams& params) noexcept {
    EnhancerParams clamped = params;
    ClampEnhancerParams(clamped);

    std::lock_guard<std::mutex> lock(controlMutex_);
    const std::uint32_t seq = outgoingSeq_.load(std::memory_order_relaxed);
    outgoingSeq_.store(seq + 1, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);
    outgoingParams_ = clamped;
    outgoingSeq_.store(seq + 2, std::memory_order_release);
}

bool StreamPool::ProcessOutgoingPcm16(std::int16_t* samples,
                                      int frameCount,
                                      int channels,
                                      std::uint64_t nowTickMs) noexcept {
    if (!samples || frameCount <= 0 || channels <= 0 || channels > kMaxChannels) {
        return false;
    }

    if (outgoingBusy_.test_and_set(std::memory_order_acquire)) {
        return false;
    }

    const std::uint32_t seq1 = outgoingSeq_.load(std::memory_order_acquire);
    if ((seq1 & 1u) == 0u) {
        const EnhancerParams candidate = outgoingParams_;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (outgoingSeq_.load(std::memory_order_relaxed) == seq1) {
            outgoingCachedParams_ = candidate;
        }
    }

    const EnhancerParams effective = outgoingCachedParams_;
    const bool wasWetBefore = (outgoingChain_.WetMix() > 1.0e-4f);
    // When disabled and fade-out finished, leave capture buffer completely untouched (*edited = 0).
    if (!effective.enabled && !wasWetBefore) {
        outgoingBusy_.clear(std::memory_order_release);
        return false;
    }

    outgoingChain_.ProcessPcm16(samples, frameCount, channels, effective, nowTickMs);
    const bool modifiedBuffer = effective.enabled || wasWetBefore || (outgoingChain_.WetMix() > 1.0e-4f);
    outgoingBusy_.clear(std::memory_order_release);
    return modifiedBuffer;
}

void StreamPool::BeginOutgoingCalibration(int sampleFrames) noexcept {
    outgoingChain_.BeginNoiseCalibration(sampleFrames);
}

bool StreamPool::IsOutgoingCalibrating() const noexcept {
    return outgoingChain_.IsCalibratingNoise();
}

MeterSnapshot StreamPool::GetOutgoingMeters() const noexcept {
    return outgoingChain_.GetMeters();
}

} // namespace ts3ve::dsp
