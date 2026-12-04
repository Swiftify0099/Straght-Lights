#include "replay_protection.h"

namespace mscb {
namespace security {

void ReplayWindow::reset(uint32_t persistedMinEpoch) {
    lastEpoch_ = persistedMinEpoch;
    highestSeq_ = 0U;
    windowBitmap_ = 0ULL;
    initialized_ = (persistedMinEpoch > 0U);
}

bool ReplayWindow::canAccept(uint32_t bootEpoch, uint32_t seqNum) const {
    if (bootEpoch == 0U || seqNum == 0U) {
        return false;
    }
    if (!initialized_) {
        return true;
    }
    if (bootEpoch < lastEpoch_) {
        return false;
    }
    if (bootEpoch > lastEpoch_) {
        return true;
    }
    // Same epoch
    if (highestSeq_ == 0U) {
        return true;
    }
    if (seqNum > highestSeq_) {
        return true;
    }
    const uint32_t delta = highestSeq_ - seqNum;
    if (delta >= 64U) {
        return false;
    }
    return (windowBitmap_ & (1ULL << delta)) == 0ULL;
}

bool ReplayWindow::commitAccepted(uint32_t bootEpoch, uint32_t seqNum, bool* outEpochAdvanced) {
    if (outEpochAdvanced) {
        *outEpochAdvanced = false;
    }
    if (!canAccept(bootEpoch, seqNum)) {
        return false;
    }

    if (!initialized_ || bootEpoch > lastEpoch_) {
        if (outEpochAdvanced && (!initialized_ || bootEpoch > lastEpoch_)) {
            *outEpochAdvanced = true;
        }
        lastEpoch_ = bootEpoch;
        highestSeq_ = seqNum;
        windowBitmap_ = 1ULL;
        initialized_ = true;
        return true;
    }

    if (highestSeq_ == 0U) {
        highestSeq_ = seqNum;
        windowBitmap_ = 1ULL;
        return true;
    }

    if (seqNum > highestSeq_) {
        const uint32_t shift = seqNum - highestSeq_;
        if (shift >= 64U) {
            windowBitmap_ = 1ULL;
        } else {
            windowBitmap_ = (windowBitmap_ << shift) | 1ULL;
        }
        highestSeq_ = seqNum;
        return true;
    }

    const uint32_t delta = highestSeq_ - seqNum;
    windowBitmap_ |= (1ULL << delta);
    return true;
}

} // namespace security
} // namespace mscb
