#include "pole_storage.h"

#if defined(ARDUINO)
#include <stdio.h>

namespace mscb {
namespace pole {

bool NvsPoleStorage::begin() {
    return prefs_.begin("mscb_pole", false);
}

bool NvsPoleStorage::incrementAndGetBootEpoch(uint32_t& outEpoch) {
    uint32_t current = prefs_.getULong("boot_ep", 0U);
    if (current == 0xFFFFFFFFUL) {
        return false;
    }
    const uint32_t next = current + 1U;
    if (prefs_.putULong("boot_ep", next) != sizeof(uint32_t)) {
        return false;
    }
    outEpoch = next;
    return true;
}

bool NvsPoleStorage::getPeerMinEpoch(uint16_t peerId, uint32_t& outEpoch) {
    char key[16];
    snprintf(key, sizeof(key), "pe_%04X", static_cast<unsigned>(peerId));
    outEpoch = prefs_.getULong(key, 0U);
    return true;
}

bool NvsPoleStorage::setPeerMinEpoch(uint16_t peerId, uint32_t epoch) {
    char key[16];
    snprintf(key, sizeof(key), "pe_%04X", static_cast<unsigned>(peerId));
    return prefs_.putULong(key, epoch) == sizeof(uint32_t);
}

} // namespace pole
} // namespace mscb
#endif
