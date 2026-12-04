#include "relay_driver.h"

namespace mscb {
namespace pole {

RelayDriver::RelayDriver(IGpioHal& gpio, int8_t relayPin, bool relaysLockedDisabled)
    : gpio_(gpio),
      relayPin_(relayPin),
      relaysLockedDisabled_(relaysLockedDisabled) {}

void RelayDriver::initSafeOff() {
    commandedOn_ = false;
    gpio_.setOutputAndLevel(relayPin_, pins::PolePins::relayOffLevel);
    initialized_ = true;
}

protocol::GpioReadbackState RelayDriver::verifyReadback(uint8_t expectedLevel) const {
    const uint8_t actual = gpio_.readLevel(relayPin_);
    if (actual != expectedLevel) {
        return protocol::GpioReadbackState::kMismatch;
    }
    return (actual == pins::PolePins::relayOnLevel)
        ? protocol::GpioReadbackState::kLowOn
        : protocol::GpioReadbackState::kHighOff;
}

RelayActionOutcome RelayDriver::turnOn() {
    if (!initialized_) {
        initSafeOff();
    }

    RelayActionOutcome out{};
    out.safetyLocked = relaysLockedDisabled_;

    // Enforce production safety lock: keep relay OFF (HIGH) and reject ON actuation
    if (relaysLockedDisabled_) {
        commandedOn_ = false;
        gpio_.writeLevel(relayPin_, pins::PolePins::relayOffLevel);
        out.execResult = protocol::ExecResult::kBlockedBySafetyLock;
        out.outputState = protocol::GpioOutputState::kOffHigh;
        out.readbackState = verifyReadback(pins::PolePins::relayOffLevel);
        out.errorCode = protocol::ErrorCode::kSafetyLocked;
        out.outputApplied = false;
        return out;
    }

    const bool wasOn = commandedOn_;
    commandedOn_ = true;
    gpio_.writeLevel(relayPin_, pins::PolePins::relayOnLevel);

    out.outputState = protocol::GpioOutputState::kOnLow;
    out.readbackState = verifyReadback(pins::PolePins::relayOnLevel);
    if (out.readbackState == protocol::GpioReadbackState::kMismatch) {
        out.execResult = protocol::ExecResult::kHardwareError;
        out.errorCode = protocol::ErrorCode::kGpioReadbackMismatch;
        out.outputApplied = false;
        return out;
    }

    out.outputApplied = true;
    out.errorCode = protocol::ErrorCode::kNone;
    out.execResult = wasOn
        ? protocol::ExecResult::kIdempotentNoop
        : protocol::ExecResult::kSuccess;
    return out;
}

RelayActionOutcome RelayDriver::turnOff() {
    if (!initialized_) {
        initSafeOff();
    }

    const bool wasOff = !commandedOn_;
    commandedOn_ = false;
    gpio_.writeLevel(relayPin_, pins::PolePins::relayOffLevel);

    RelayActionOutcome out{};
    out.safetyLocked = relaysLockedDisabled_;
    out.outputState = protocol::GpioOutputState::kOffHigh;
    out.readbackState = verifyReadback(pins::PolePins::relayOffLevel);
    if (out.readbackState == protocol::GpioReadbackState::kMismatch) {
        out.execResult = protocol::ExecResult::kHardwareError;
        out.errorCode = protocol::ErrorCode::kGpioReadbackMismatch;
        out.outputApplied = false;
        return out;
    }

    out.outputApplied = true;
    out.errorCode = protocol::ErrorCode::kNone;
    out.execResult = wasOff
        ? protocol::ExecResult::kIdempotentNoop
        : protocol::ExecResult::kSuccess;
    return out;
}

RelayActionOutcome RelayDriver::queryState() const {
    RelayActionOutcome out{};
    out.safetyLocked = relaysLockedDisabled_;
    if (!initialized_) {
        out.execResult = protocol::ExecResult::kNone;
        out.outputState = protocol::GpioOutputState::kUnknown;
        out.readbackState = protocol::GpioReadbackState::kUnverified;
        out.outputApplied = false;
        return out;
    }

    const uint8_t expected = commandedOn_
        ? pins::PolePins::relayOnLevel
        : pins::PolePins::relayOffLevel;
    out.outputState = commandedOn_
        ? protocol::GpioOutputState::kOnLow
        : protocol::GpioOutputState::kOffHigh;
    out.readbackState = verifyReadback(expected);
    out.outputApplied = (out.readbackState != protocol::GpioReadbackState::kMismatch);
    out.execResult = (out.readbackState == protocol::GpioReadbackState::kMismatch)
        ? protocol::ExecResult::kHardwareError
        : protocol::ExecResult::kSuccess;
    out.errorCode = (out.readbackState == protocol::GpioReadbackState::kMismatch)
        ? protocol::ErrorCode::kGpioReadbackMismatch
        : protocol::ErrorCode::kNone;
    return out;
}

#if defined(ARDUINO)
} // namespace pole
} // namespace mscb

#include <Arduino.h>

namespace mscb {
namespace pole {

void Esp32GpioHal::setOutputAndLevel(int8_t pin, uint8_t level) {
    digitalWrite(pin, level);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, level);
}

void Esp32GpioHal::writeLevel(int8_t pin, uint8_t level) {
    digitalWrite(pin, level);
}

uint8_t Esp32GpioHal::readLevel(int8_t pin) const {
    return static_cast<uint8_t>(digitalRead(pin));
}
#endif

} // namespace pole
} // namespace mscb
