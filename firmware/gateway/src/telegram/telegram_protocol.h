#pragma once
/**
 * @file telegram_protocol.h
 * @brief Transport-independent Telegram Bot API models and constraints.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

namespace mscb {
namespace gateway {

static constexpr size_t kTgMaxButtonsPerRow = 2;
static constexpr size_t kTgMaxRows = 4;
static constexpr size_t kTgMaxCallbackBytes = 64; // Telegram Bot API strict limit

struct InlineButton {
    char text[48] = {0};
    char callbackData[kTgMaxCallbackBytes + 1] = {0};
};

struct InlineKeyboard {
    InlineButton rows[kTgMaxRows][kTgMaxButtonsPerRow]{};
    size_t rowCounts[kTgMaxRows] = {0};
    size_t numRows = 0;

    bool addRow(const InlineButton& b1);
    bool addRow(const InlineButton& b1, const InlineButton& b2);
    bool validateAll() const;
};

inline bool validateCallbackData(const char* data) {
    if (!data) {
        return false;
    }
    const size_t len = strlen(data);
    return len >= 1U && len <= kTgMaxCallbackBytes;
}

inline bool InlineKeyboard::addRow(const InlineButton& b1) {
    if (numRows >= kTgMaxRows || !validateCallbackData(b1.callbackData)) {
        return false;
    }
    rows[numRows][0] = b1;
    rowCounts[numRows] = 1;
    ++numRows;
    return true;
}

inline bool InlineKeyboard::addRow(const InlineButton& b1, const InlineButton& b2) {
    if (numRows >= kTgMaxRows ||
        !validateCallbackData(b1.callbackData) ||
        !validateCallbackData(b2.callbackData)) {
        return false;
    }
    rows[numRows][0] = b1;
    rows[numRows][1] = b2;
    rowCounts[numRows] = 2;
    ++numRows;
    return true;
}

inline bool InlineKeyboard::validateAll() const {
    if (numRows == 0 || numRows > kTgMaxRows) {
        return false;
    }
    for (size_t r = 0; r < numRows; ++r) {
        if (rowCounts[r] == 0 || rowCounts[r] > kTgMaxButtonsPerRow) {
            return false;
        }
        for (size_t c = 0; c < rowCounts[r]; ++c) {
            if (rows[r][c].text[0] == '\0' || !validateCallbackData(rows[r][c].callbackData)) {
                return false;
            }
        }
    }
    return true;
}

enum class TelegramUpdateType : uint8_t {
    kNone = 0,
    kMessage,
    kCallbackQuery
};

struct TelegramUpdate {
    int64_t updateId = 0;
    TelegramUpdateType type = TelegramUpdateType::kNone;
    int64_t chatId = 0;
    int64_t fromUserId = 0;
    int32_t messageId = 0;
    bool isPrivateChat = false;
    char callbackQueryId[65] = {0};
    char text[192] = {0}; // Command text, user input, or callback_data
};

struct TelegramApiResult {
    bool ok = false;
    int httpCode = 0;
    int errorCode = 0;
    uint32_t retryAfterSec = 0;
    char description[128] = {0};
    int32_t messageId = 0;
};

struct TelegramBotIdentity {
    bool ok = false;
    bool isBot = false;
    int64_t botId = 0;
    char username[48] = {0};
};

class ITelegramTransport {
public:
    virtual ~ITelegramTransport() = default;

    virtual TelegramApiResult getMe(TelegramBotIdentity& outIdentity) = 0;

    virtual TelegramApiResult getUpdates(int64_t offset,
                                         TelegramUpdate* outUpdates,
                                         size_t maxUpdates,
                                         size_t& outCount) = 0;

    virtual TelegramApiResult sendMessage(int64_t chatId,
                                          const char* text,
                                          const InlineKeyboard* keyboard) = 0;

    virtual TelegramApiResult editMessageText(int64_t chatId,
                                              int32_t messageId,
                                              const char* text,
                                              const InlineKeyboard* keyboard) = 0;

    virtual TelegramApiResult answerCallbackQuery(const char* callbackQueryId,
                                                  const char* text,
                                                  bool showAlert) = 0;

    virtual TelegramApiResult deleteMessage(int64_t chatId, int32_t messageId) = 0;
};

} // namespace gateway
} // namespace mscb
