#include "telegram_ui.h"
#include "config/build_config.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace mscb {
namespace gateway {

namespace {
InlineButton makeBtn(const char* text, const char* cb) {
    InlineButton b{};
    snprintf(b.text, sizeof(b.text), "%s", text);
    snprintf(b.callbackData, sizeof(b.callbackData), "%s", cb);
    return b;
}

const char* lightStateSummary(const protocol::AckPayload& ack) {
    const protocol::LightState ls = protocol::deriveLightState(ack);
    switch (ls) {
        case protocol::LightState::kConfirmedOn:
            return "CONFIRMED ON (Load verified)";
        case protocol::LightState::kConfirmedOff:
            return "CONFIRMED OFF (Load verified)";
        case protocol::LightState::kOutputOnUnverified:
            return "GPIO26 ON APPLIED (Load NOT VERIFIED)";
        case protocol::LightState::kOutputOffUnverified:
            return "GPIO26 OFF APPLIED (Load NOT VERIFIED)";
        default:
            return "UNKNOWN";
    }
}
} // namespace

void TelegramUi::formatTimestampUtc(uint32_t utcEpochSec, uint32_t lastAckUptimeMs,
                                    char* outBuf, size_t maxLen) {
    if (!outBuf || maxLen == 0) {
        return;
    }
    if (utcEpochSec >= 1704067200UL) {
        time_t t = static_cast<time_t>(utcEpochSec);
        struct tm tmUtc{};
        struct tm* pTm = gmtime(&t);
        if (pTm) {
            tmUtc = *pTm;
            snprintf(outBuf, maxLen, "%04d-%02d-%02d %02d:%02d:%02d UTC",
                     tmUtc.tm_year + 1900, tmUtc.tm_mon + 1, tmUtc.tm_mday,
                     tmUtc.tm_hour, tmUtc.tm_min, tmUtc.tm_sec);
            return;
        }
    }
    if (lastAckUptimeMs > 0U) {
        snprintf(outBuf, maxLen, "Uptime +%lus (NTP unsynced)",
                 static_cast<unsigned long>(lastAckUptimeMs / 1000UL));
    } else {
        snprintf(outBuf, maxLen, "Never");
    }
}

InlineKeyboard TelegramUi::mainMenuKeyboard() {
    InlineKeyboard kb;
    kb.addRow(makeBtn("\xF0\x9F\x92\xA1 Light Control", tg_cb::kMenuLight),
              makeBtn("\xF0\x9F\x93\xA1 Pole Connection", tg_cb::kMenuPole));
    kb.addRow(makeBtn("\xF0\x9F\x93\xB6 Wi-Fi Settings", tg_cb::kMenuWifi),
              makeBtn("\xF0\x9F\x93\x8A System Status", tg_cb::kMenuStatus));
    kb.addRow(makeBtn("\xF0\x9F\x94\x84 Refresh", tg_cb::kRefreshMain),
              makeBtn("\xE2\x84\xB9\xEF\xB8\x8F Help", tg_cb::kMenuHelp));
    return kb;
}

InlineKeyboard TelegramUi::lightControlKeyboard() {
    InlineKeyboard kb;
    kb.addRow(makeBtn("\xF0\x9F\x9F\xA2 LIGHT ON", tg_cb::kLightOn),
              makeBtn("\xF0\x9F\x94\xB4 LIGHT OFF", tg_cb::kLightOff));
    kb.addRow(makeBtn("\xF0\x9F\x94\x84 REFRESH STATUS", tg_cb::kLightRefresh),
              makeBtn("\xE2\xAC\x85\xEF\xB8\x8F BACK", tg_cb::kMenuMain));
    return kb;
}

InlineKeyboard TelegramUi::poleConnectionKeyboard() {
    InlineKeyboard kb;
    kb.addRow(makeBtn("\xF0\x9F\x93\xA1 Connection Status", tg_cb::kPoleStatus),
              makeBtn("\xF0\x9F\x94\x8D Test Communication", tg_cb::kPoleTest));
    kb.addRow(makeBtn("\xF0\x9F\x94\x84 Refresh", tg_cb::kPoleRefresh),
              makeBtn("\xE2\xAC\x85\xEF\xB8\x8F BACK", tg_cb::kMenuMain));
    return kb;
}

InlineKeyboard TelegramUi::wifiSettingsKeyboard() {
    InlineKeyboard kb;
    kb.addRow(makeBtn("\xF0\x9F\x93\xB6 Wi-Fi Status", tg_cb::kWifiStatus),
              makeBtn("\xF0\x9F\x94\x84 Change Wi-Fi", tg_cb::kWifiChangeAll));
    kb.addRow(makeBtn("\xE2\x9C\x8F\xEF\xB8\x8F Change SSID", tg_cb::kWifiChangeSsid),
              makeBtn("\xF0\x9F\x94\x90 Change Password", tg_cb::kWifiChangePass));
    kb.addRow(makeBtn("\xE2\xAC\x85\xEF\xB8\x8F BACK", tg_cb::kMenuMain));
    return kb;
}

InlineKeyboard TelegramUi::wifiConfirmKeyboard() {
    InlineKeyboard kb;
    kb.addRow(makeBtn("\xE2\x9C\x85 Confirm & Apply", tg_cb::kWifiConfirm),
              makeBtn("\xE2\x9D\x8C Cancel", tg_cb::kWifiCancel));
    return kb;
}

InlineKeyboard TelegramUi::backOnlyKeyboard() {
    InlineKeyboard kb;
    kb.addRow(makeBtn("\xE2\xAC\x85\xEF\xB8\x8F BACK", tg_cb::kMenuMain));
    return kb;
}

InlineKeyboard TelegramUi::statusScreenKeyboard() {
    InlineKeyboard kb;
    kb.addRow(makeBtn("\xF0\x9F\x94\x84 Refresh", tg_cb::kMenuStatus),
              makeBtn("\xE2\xAC\x85\xEF\xB8\x8F BACK", tg_cb::kMenuMain));
    return kb;
}

void TelegramUi::renderMainMenu(const SystemUiContext& ctx, char* outText, size_t maxLen) {
    char ts[48];
    formatTimestampUtc(ctx.pole.lastAckEpochSec, ctx.pole.lastAckUptimeMs, ts, sizeof(ts));

    snprintf(outText, maxLen,
        "\xF0\x9F\x8F\xA0 MAIN MENU — MSCB SMART POLE (Phase 1)\n\n"
        "Gateway: %s\n"
        "Wi-Fi: %s (%s)\n"
        "Telegram API: %s\n"
        "Pole: %s (%s)\n"
        "Last Communication: %s\n\n"
        "Select an option below:",
        MSCB_GATEWAY_ID_STR,
        WifiManager::stateToStr(ctx.wifi.state),
        ctx.wifi.ssid,
        ctx.telegramVerified ? "ONLINE (getMe OK)" : "ERROR / OFFLINE",
        MSCB_POLE_ID_STR,
        ctx.pole.online ? "ONLINE" : (ctx.pole.everCommunicated ? "OFFLINE" : "UNKNOWN"),
        ts);
}

void TelegramUi::renderOnlineNotificationMenu(const SystemUiContext& ctx,
                                              bool isReconnect,
                                              uint32_t outageDurationSec,
                                              const char* outageReason,
                                              char* outText,
                                              size_t maxLen) {
    if (!outText || maxLen == 0) {
        return;
    }
    char menuBuf[512] = {0};
    renderMainMenu(ctx, menuBuf, sizeof(menuBuf));

    const char* reasonStr = (outageReason && outageReason[0] != '\0') ? outageReason : "UNKNOWN";
    if (isReconnect) {
        char outageLine[128] = {0};
        if (outageDurationSec > 0U) {
            snprintf(outageLine, sizeof(outageLine),
                     "Outage Duration: %lus (Reason: %s)\n",
                     static_cast<unsigned long>(outageDurationSec),
                     reasonStr);
        } else {
            snprintf(outageLine, sizeof(outageLine),
                     "Outage Recovered (Reason: %s)\n",
                     reasonStr);
        }
        snprintf(outText, maxLen,
            "\xF0\x9F\x9F\xA2 MSCB SMART POLE \xE2\x80\x94 GATEWAY RECONNECTED\n\n"
            "Gateway: %s\n"
            "Wi-Fi: CONNECTED\n"
            "Telegram API: VERIFIED\n"
            "IP Address: %s\n"
            "Signal Strength: %ld dBm\n"
            "Uptime: %lus\n"
            "%s"
            "Status: Gateway RECONNECTED and ready.\n\n"
            "%s",
            MSCB_GATEWAY_ID_STR,
            ctx.wifi.ipAddress,
            static_cast<long>(ctx.wifi.rssiDbm),
            static_cast<unsigned long>(ctx.uptimeSec),
            outageLine,
            menuBuf);
    } else {
        snprintf(outText, maxLen,
            "\xF0\x9F\x9F\xA2 MSCB SMART POLE \xE2\x80\x94 GATEWAY ONLINE\n\n"
            "Gateway: %s\n"
            "Wi-Fi: CONNECTED\n"
            "Telegram API: VERIFIED\n"
            "IP Address: %s\n"
            "Signal Strength: %ld dBm\n"
            "Uptime: %lus\n"
            "Status: Gateway is ONLINE and ready.\n\n"
            "%s",
            MSCB_GATEWAY_ID_STR,
            ctx.wifi.ipAddress,
            static_cast<long>(ctx.wifi.rssiDbm),
            static_cast<unsigned long>(ctx.uptimeSec),
            menuBuf);
    }
}

void TelegramUi::renderLightControlScreen(const SystemUiContext& ctx,
                                          const CompletedLoraResult* latestCmd,
                                          const char* inFlightStatus,
                                          char* outText, size_t maxLen) {
    char ts[48];
    formatTimestampUtc(ctx.pole.lastAckEpochSec, ctx.pole.lastAckUptimeMs, ts, sizeof(ts));

    const char* connStr = ctx.pole.online ? "ONLINE" : (ctx.pole.everCommunicated ? "OFFLINE" : "UNKNOWN");

    if (inFlightStatus && inFlightStatus[0] != '\0') {
        snprintf(outText, maxLen,
            "\xF0\x9F\x92\xA1 LIGHT CONTROL\n\n"
            "Pole: %s\n"
            "Connection: %s\n"
            "Last Communication: %s\n\n"
            "State: %s\n"
            "Waiting for authenticated Pole acknowledgement over LoRa (SF%u)...",
            MSCB_POLE_ID_STR,
            connStr,
            ts,
            inFlightStatus,
            static_cast<unsigned>(MSCB_LORA_SPREADING_FACTOR));
        return;
    }

    if (latestCmd && latestCmd->valid) {
        if (!latestCmd->hasAck) {
            snprintf(outText, maxLen,
                "\xF0\x9F\x92\xA1 LIGHT CONTROL\n\n"
                "Pole: %s\n"
                "Connection: %s\n"
                "Last Communication: %s\n\n"
                "Command: %s (ID #%lu)\n"
                "State: %s\n"
                "LoRa: NO VALID ACK (%s)\n"
                "Relay Output: UNKNOWN\n"
                "Load Feedback: NOT CONFIGURED\n\n"
                "Result:\n"
                "\xE2\x9A\xA0\xEF\xB8\x8F Pole did not acknowledge the command. Actual relay/load state is UNKNOWN.",
                MSCB_POLE_ID_STR,
                connStr,
                ts,
                protocol::commandCodeToStr(latestCmd->cmdCode),
                static_cast<unsigned long>(latestCmd->commandId),
                protocol::responseStateToStr(latestCmd->finalState),
                protocol::errorCodeToStr(latestCmd->errorCode));
            return;
        }

        const auto& ack = latestCmd->ack;
        const auto gpioOut = static_cast<protocol::GpioOutputState>(ack.gpioOutputState);
        const auto fbState = static_cast<protocol::FeedbackState>(ack.feedbackState);
        const bool safetyLocked = (ack.statusFlags & protocol::status_flags::kSafetyLockActive) != 0U;
        const bool blocked = (ack.execResult == static_cast<uint8_t>(protocol::ExecResult::kBlockedBySafetyLock));

        const char* resultNarrative = "";
        if (blocked || (safetyLocked && ack.originalCmd == static_cast<uint8_t>(protocol::CommandCode::kLightOn))) {
            resultNarrative =
                "\xF0\x9F\x94\x92 Pole authenticated command, but relay actuation is BLOCKED by production safety lock (MSCB_RELAYS_LOCKED_DISABLED=1). GPIO26 remains HIGH (OFF).";
        } else if (ack.execResult == static_cast<uint8_t>(protocol::ExecResult::kHardwareError)) {
            resultNarrative =
                "\xE2\x9D\x8C Pole reported a GPIO26 readback mismatch / hardware error.";
        } else if ((ack.statusFlags & protocol::status_flags::kLoadCurrentConfirmed) != 0U &&
                   (ack.statusFlags & protocol::status_flags::kRelayContactConfirmed) != 0U) {
            resultNarrative = "Pole acknowledged the command and physical load feedback confirmed state.";
        } else if ((ack.statusFlags & protocol::status_flags::kGpioOutputApplied) != 0U) {
            if (ack.gpioOutputState == static_cast<uint8_t>(protocol::GpioOutputState::kOnLow)) {
                resultNarrative =
                    "Pole ACK received. GPIO26 ON output applied. Actual lamp/load state is NOT VERIFIED because feedback hardware is not configured.";
            } else {
                resultNarrative =
                    "Pole ACK received. GPIO26 OFF output applied. Actual lamp/load state is NOT VERIFIED because feedback hardware is not configured.";
            }
        } else {
            resultNarrative = "Pole ACK received. Actual lamp/load state is NOT VERIFIED.";
        }

        snprintf(outText, maxLen,
            "\xF0\x9F\x92\xA1 LIGHT CONTROL\n\n"
            "Pole: %s\n"
            "Connection: %s\n"
            "Last Communication: %s\n\n"
            "Command: %s (ID #%lu)\n"
            "State: %s\n"
            "LoRa: ACK RECEIVED (RSSI %.1f dBm, SNR %.1f dB, Seq %lu)\n"
            "Relay Output: %s\n"
            "Load Feedback: %s\n"
            "Light State: %s\n\n"
            "Result:\n%s",
            MSCB_POLE_ID_STR,
            connStr,
            ts,
            protocol::commandCodeToStr(latestCmd->cmdCode),
            static_cast<unsigned long>(latestCmd->commandId),
            protocol::responseStateToStr(latestCmd->finalState),
            static_cast<double>(latestCmd->rssiDbm),
            static_cast<double>(latestCmd->snrDb),
            static_cast<unsigned long>(ack.poleSeqNum),
            protocol::gpioOutputStateToStr(gpioOut),
            protocol::feedbackStateToStr(fbState),
            lightStateSummary(ack),
            resultNarrative);
        return;
    }

    // No command in this view yet: show last known verified Pole state if any
    const char* gpioStr = ctx.pole.hasLastAck
        ? protocol::gpioOutputStateToStr(static_cast<protocol::GpioOutputState>(ctx.pole.lastAck.gpioOutputState))
        : "UNKNOWN";
    const char* fbStr = ctx.pole.hasLastAck
        ? protocol::feedbackStateToStr(static_cast<protocol::FeedbackState>(ctx.pole.lastAck.feedbackState))
        : "NOT CONFIGURED";
    const char* lsStr = ctx.pole.hasLastAck
        ? lightStateSummary(ctx.pole.lastAck)
        : "UNKNOWN";

    snprintf(outText, maxLen,
        "\xF0\x9F\x92\xA1 LIGHT CONTROL\n\n"
        "Pole: %s\n"
        "Connection: %s\n"
        "Last Communication: %s\n\n"
        "Relay Output: %s\n"
        "Load Feedback: %s\n"
        "Light State: %s\n\n"
        "Use LIGHT ON / LIGHT OFF or REFRESH STATUS.",
        MSCB_POLE_ID_STR,
        connStr,
        ts,
        gpioStr,
        fbStr,
        lsStr);
}

void TelegramUi::renderPoleConnectionScreen(const SystemUiContext& ctx,
                                            const CompletedLoraResult* testResult,
                                            const char* inFlightStatus,
                                            char* outText, size_t maxLen) {
    char ts[48];
    formatTimestampUtc(ctx.pole.lastAckEpochSec, ctx.pole.lastAckUptimeMs, ts, sizeof(ts));

    const char* connStr = ctx.pole.online ? "ONLINE" : (ctx.pole.everCommunicated ? "OFFLINE" : "UNKNOWN");

    if (inFlightStatus && inFlightStatus[0] != '\0') {
        snprintf(outText, maxLen,
            "\xF0\x9F\x93\xA1 POLE CONNECTION\n\n"
            "Pole: %s (0x%04X)\n"
            "State: %s\n"
            "LoRa Config: %.3f MHz | SF%u | BW %lu kHz | CR 4/%u\n"
            "Testing authenticated LoRa communication...",
            MSCB_POLE_ID_STR,
            static_cast<unsigned>(MSCB_POLE_NODE_ID),
            inFlightStatus,
            static_cast<double>(MSCB_LORA_FREQ_HZ) / 1e6,
            static_cast<unsigned>(MSCB_LORA_SPREADING_FACTOR),
            static_cast<unsigned long>(MSCB_LORA_BANDWIDTH_HZ / 1000UL),
            static_cast<unsigned>(MSCB_LORA_CODING_RATE));
        return;
    }

    const char* extraLine = "";
    if (testResult && testResult->valid) {
        extraLine = testResult->hasAck
            ? "\nTest Result: Authenticated Pole ACK received."
            : "\nTest Result: ⚠️ Pole did not acknowledge (ACK_TIMEOUT).";
    }

    snprintf(outText, maxLen,
        "\xF0\x9F\x93\xA1 POLE CONNECTION\n\n"
        "Pole: %s (0x%04X)\n"
        "Connection: %s\n"
        "Last Communication: %s\n"
        "RSSI: %.1f dBm | SNR: %.1f dB\n"
        "TX Packets: %lu | Valid ACKs: %lu\n"
        "Invalid/Rejected ACKs: %lu | Timeouts: %lu\n"
        "LoRa RF: %.3f MHz | SF%u | BW %lu kHz | CR 4/%u%s",
        MSCB_POLE_ID_STR,
        static_cast<unsigned>(MSCB_POLE_NODE_ID),
        connStr,
        ts,
        static_cast<double>(ctx.pole.lastRssiDbm),
        static_cast<double>(ctx.pole.lastSnrDb),
        static_cast<unsigned long>(ctx.pole.txCount),
        static_cast<unsigned long>(ctx.pole.validAckCount),
        static_cast<unsigned long>(ctx.pole.invalidAckCount),
        static_cast<unsigned long>(ctx.pole.timeoutCount),
        static_cast<double>(MSCB_LORA_FREQ_HZ) / 1e6,
        static_cast<unsigned>(MSCB_LORA_SPREADING_FACTOR),
        static_cast<unsigned long>(MSCB_LORA_BANDWIDTH_HZ / 1000UL),
        static_cast<unsigned>(MSCB_LORA_CODING_RATE),
        extraLine);
}

void TelegramUi::renderWifiSettingsScreen(const WifiStatusSnapshot& wifi,
                                          const char* note,
                                          char* outText, size_t maxLen) {
    snprintf(outText, maxLen,
        "\xF0\x9F\x93\xB6 WI-FI SETTINGS\n\n"
        "State: %s\n"
        "SSID: %s\n"
        "Signal (RSSI): %ld dBm\n"
        "IP Address: %s\n"
        "Reconnects: %lu\n"
        "Last Error: %s\n"
        "%s%s",
        WifiManager::stateToStr(wifi.state),
        wifi.ssid,
        static_cast<long>(wifi.rssiDbm),
        wifi.ipAddress,
        static_cast<unsigned long>(wifi.reconnectCount),
        wifi.lastError,
        (note && note[0] != '\0') ? "\nNote: " : "",
        (note && note[0] != '\0') ? note : "");
}

void TelegramUi::renderWifiConfirmPrompt(const char* pendingSsid,
                                         bool passwordProvided,
                                         char* outText, size_t maxLen) {
    snprintf(outText, maxLen,
        "\xF0\x9F\x94\x90 CONFIRM WI-FI CHANGE\n\n"
        "New SSID: %s\n"
        "New Password: %s\n\n"
        "Safe replacement will keep your current Wi-Fi as fallback, "
        "verify Internet & Telegram API connectivity, and roll back automatically on failure.",
        pendingSsid ? pendingSsid : "",
        passwordProvided ? "******** (hidden, not echoed)" : "(open network / empty)");
}

void TelegramUi::renderSystemStatusScreen(const SystemUiContext& ctx, char* outText, size_t maxLen) {
    char ts[48];
    formatTimestampUtc(ctx.pole.lastAckEpochSec, ctx.pole.lastAckUptimeMs, ts, sizeof(ts));

    snprintf(outText, maxLen,
        "\xF0\x9F\x93\x8A SYSTEM STATUS\n\n"
        "Firmware: %s\n"
        "Gateway ID: %s (0x%04X)\n"
        "Uptime: %lus\n"
        "Wi-Fi: %s | SSID: %s | RSSI: %ld dBm | IP: %s\n"
        "Telegram: %s (%s%s)\n"
        "LoRa Radio: %s (SF%u, %.3f MHz)\n"
        "LoRa Crypto (AES-256-GCM): %s\n"
        "Pole %s: %s | Last Comm: %s",
        MSCB_PHASE1_VERSION_STR,
        MSCB_GATEWAY_ID_STR,
        static_cast<unsigned>(MSCB_GATEWAY_NODE_ID),
        static_cast<unsigned long>(ctx.uptimeSec),
        WifiManager::stateToStr(ctx.wifi.state),
        ctx.wifi.ssid,
        static_cast<long>(ctx.wifi.rssiDbm),
        ctx.wifi.ipAddress,
        ctx.telegramVerified ? "ONLINE" : "OFFLINE/ERROR",
        ctx.telegramVerified ? "@" : "",
        ctx.telegramVerified ? ctx.botUsername : ctx.lastTgError,
        ctx.loraReady ? "READY" : "NOT_READY",
        static_cast<unsigned>(MSCB_LORA_SPREADING_FACTOR),
        static_cast<double>(MSCB_LORA_FREQ_HZ) / 1e6,
        ctx.cryptoReady ? "ACTIVE" : "UNPROVISIONED",
        MSCB_POLE_ID_STR,
        ctx.pole.online ? "ONLINE" : (ctx.pole.everCommunicated ? "OFFLINE" : "UNKNOWN"),
        ts);
}

void TelegramUi::renderHelpScreen(char* outText, size_t maxLen) {
    snprintf(outText, maxLen,
        "\xE2\x84\xB9\xEF\xB8\x8F HELP — MSCB SMART POLE (Phase 1)\n\n"
        "Commands:\n"
        "/start - Open Main Menu\n"
        "/status - Show Gateway, Wi-Fi, Telegram & Pole status\n"
        "/wifi - Open Wi-Fi Settings\n"
        "/help - Show this help message\n\n"
        "Notes:\n"
        "- Only authorized administrators in private chat can operate controls or change Wi-Fi.\n"
        "- Light ON/OFF results reflect actual authenticated Pole LoRa ACKs.\n"
        "- Lamp/load state is reported NOT VERIFIED until independent load feedback hardware is connected.");
}

} // namespace gateway
} // namespace mscb
