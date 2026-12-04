#pragma once
/**
 * @file esp32_telegram_transport.h
 * @brief TLS-verified HTTPS Telegram Bot API client for ESP32-S3.
 */

#include "telegram_protocol.h"

#if defined(ARDUINO)
#include <Arduino.h>
namespace mscb {
namespace gateway {

class Esp32TelegramTransport final : public ITelegramTransport {
public:
    explicit Esp32TelegramTransport(const char* botToken);

    TelegramApiResult getMe(TelegramBotIdentity& outIdentity) override;

    TelegramApiResult getUpdates(int64_t offset,
                                 TelegramUpdate* outUpdates,
                                 size_t maxUpdates,
                                 size_t& outCount) override;

    TelegramApiResult sendMessage(int64_t chatId,
                                  const char* text,
                                  const InlineKeyboard* keyboard) override;

    TelegramApiResult editMessageText(int64_t chatId,
                                      int32_t messageId,
                                      const char* text,
                                      const InlineKeyboard* keyboard) override;

    TelegramApiResult answerCallbackQuery(const char* callbackQueryId,
                                          const char* text,
                                          bool showAlert) override;

    TelegramApiResult deleteMessage(int64_t chatId, int32_t messageId) override;

private:
    TelegramApiResult performRequest(const char* method,
                                     const char* jsonBody,
                                     String& outResponseBody);
    bool hasValidToken() const;

    char botToken_[96] = {0};
};

} // namespace gateway
} // namespace mscb
#endif
