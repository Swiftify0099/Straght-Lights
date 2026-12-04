#pragma once
/**
 * @file replay_protection.h
 * @brief Anti-replay sliding window and monotonic epoch validation.
 */

#include <stdint.h>
#include <stdbool.h>

namespace mscb {
namespace security {

class ReplayWindow {
public:
    ReplayWindow() = default;

    void reset(uint32_t persistedMinEpoch = 0U);

    // Read-only pre-check before AEAD verification (never mutates state)
    bool canAccept(uint32_t bootEpoch, uint32_t seqNum) const;

    // Commit sequence/epoch AFTER AEAD tag verification succeeded.
    // Sets outEpochAdvanced = true if bootEpoch > lastEpoch (caller should persist).
    bool commitAccepted(uint32_t bootEpoch, uint32_t seqNum, bool* outEpochAdvanced = nullptr);

    uint32_t lastEpoch() const { return lastEpoch_; }
    uint32_t highestSeq() const { return highestSeq_; }
    uint64_t bitmap() const { return windowBitmap_; }

private:
    uint32_t lastEpoch_ = 0U;
    uint32_t highestSeq_ = 0U;
    uint64_t windowBitmap_ = 0ULL;
    bool initialized_ = false;
};

} // namespace security
} // namespace mscb
