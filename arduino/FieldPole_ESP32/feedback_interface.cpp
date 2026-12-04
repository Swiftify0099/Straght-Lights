#include "feedback_interface.h"

namespace mscb {
namespace pole {

FeedbackSnapshot UnconfiguredFeedbackProvider::sample() const {
    FeedbackSnapshot snap{};
    snap.configured = false;
    snap.relayContactConfirmed = false;
    snap.loadCurrentConfirmed = false;
    snap.feedbackState = protocol::FeedbackState::kNotConfigured;
    return snap;
}

} // namespace pole
} // namespace mscb
