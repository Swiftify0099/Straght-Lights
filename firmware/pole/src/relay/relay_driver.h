#pragma once
/**
 * @file relay_driver.h
 * @brief Active-LOW GPIO26 relay driver with startup OFF enforcement,
 *        idempotency, readback check, and MSCB_RELAYS_LOCKED_DISABLED support.
 */

#include "protocol/protocol_types.h"
#include "config/board_pins.h"
#include "config/build_config.h"
#include <stdint.h>
#include <stdbool.h>

namespace mscb {
namespace pole {

class IGpioHal {
public:
    virtual ~IGpioHal() = default;
    virtual void setOutputAndLevel(int8_t pin, uint8_t level) = 0;
    virtual void writeLevel(int8_t pin, uint8_t level) = 0;
    virtual uint8_t readLevel(int8_t pin) const = 0;
};

struct RelayActionOutcome {
    protocol::ExecResult execResult = protocol::ExecResult::kNone;
    protocol::GpioOutputState outputState = protocol::GpioOutputState::kOffHigh;
    protocol::GpioReadbackState readbackState = protocol::GpioReadbackState::kUnverified;
    protocol::ErrorCode errorCode = protocol::ErrorCode::kNone;
    bool outputApplied = false;
    bool safetyLocked = false;
};

class RelayDriver {
public:
    RelayDriver(IGpioHal& gpio,
                int8_t relayPin = pins::PolePins::relay,
                bool relaysLockedDisabled = (MSCB_RELAYS_LOCKED_DISABLED != 0));

    // Must be called as early as possible during startup; forces GPIO26 = HIGH (OFF)
    void initSafeOff();

    // Explicit, idempotent ON / OFF commands (never toggle)
    RelayActionOutcome turnOn();
    RelayActionOutcome turnOff();

    // Snapshot of current GPIO26 state without mutating output
    RelayActionOutcome queryState() const;

    bool isSafetyLocked() const { return relaysLockedDisabled_; }
    bool isCommandedOn() const { return initialized_ && commandedOn_; }

private:
    protocol::GpioReadbackState verifyReadback(uint8_t expectedLevel) const;

    IGpioHal& gpio_;
    int8_t relayPin_;
    bool relaysLockedDisabled_;
    bool initialized_ = false;
    bool commandedOn_ = false;
};

#if defined(ARDUINO)
class Esp32GpioHal final : public IGpioHal {
public:
    void setOutputAndLevel(int8_t pin, uint8_t level) override;
    void writeLevel(int8_t pin, uint8_t level) override;
    uint8_t readLevel(int8_t pin) const override;
};
#endif

} // namespace pole
} // namespace mscb
