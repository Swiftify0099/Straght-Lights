#pragma once
/**
 * @file feedback_interface.h
 * @brief Abstract hardware feedback interface for relay contact and load verification.
 *
 * Phase 1 uses UnconfiguredFeedbackProvider because no independent lamp/load
 * feedback sensor or pin is specified yet. GPIO26 readback is NEVER treated as
 * physical load confirmation.
 */

#include "protocol/protocol_types.h"
#include <stdbool.h>

namespace mscb {
namespace pole {

struct FeedbackSnapshot {
    bool configured = false;
    bool relayContactConfirmed = false;
    bool loadCurrentConfirmed = false;
    protocol::FeedbackState feedbackState = protocol::FeedbackState::kNotConfigured;
};

class ILoadFeedbackProvider {
public:
    virtual ~ILoadFeedbackProvider() = default;
    virtual FeedbackSnapshot sample() const = 0;
};

class UnconfiguredFeedbackProvider final : public ILoadFeedbackProvider {
public:
    FeedbackSnapshot sample() const override;
};

} // namespace pole
} // namespace mscb
