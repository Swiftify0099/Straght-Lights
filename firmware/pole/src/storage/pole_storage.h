#pragma once
/**
 * @file pole_storage.h
 * @brief Persistent storage abstraction for Field Pole monotonic boot epoch
 *        and Gateway anti-replay minimum epoch.
 */

#include <stdint.h>
#include <stdbool.h>

namespace mscb {
namespace pole {

class IPoleStorage {
public:
    virtual ~IPoleStorage() = default;

    virtual bool begin() = 0;
    virtual bool incrementAndGetBootEpoch(uint32_t& outEpoch) = 0;
    virtual bool getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) = 0;
    virtual bool setPeerMinEpoch(uint16_t peerId, uint32_t epoch) = 0;
};

} // namespace pole
} // namespace mscb

#if defined(ARDUINO)
#include <Preferences.h>

namespace mscb {
namespace pole {

class NvsPoleStorage final : public IPoleStorage {
public:
    bool begin() override;
    bool incrementAndGetBootEpoch(uint32_t& outEpoch) override;
    bool getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) override;
    bool setPeerMinEpoch(uint16_t peerId, uint32_t epoch) override;

private:
    Preferences prefs_;
};

} // namespace pole
} // namespace mscb
#endif
