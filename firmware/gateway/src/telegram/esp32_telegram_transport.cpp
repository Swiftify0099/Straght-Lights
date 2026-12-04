#include "esp32_telegram_transport.h"

#if defined(ARDUINO)
#include "telegram_root_ca.h"
#include "config/build_config.h"
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <string.h>
#include <stdio.h>

namespace mscb {
namespace gateway {

namespace {
void serializeKeyboard(JsonObject parent, const InlineKeyboard* kb) {
    if (!kb || !kb->validateAll()) {
        return;
    }
    JsonObject markup = parent["reply_markup"].to<JsonObject>();
    JsonArray rows = markup["inline_keyboard"].to<JsonArray>();
    for (size_t r = 0; r < kb->numRows; ++r) {
        JsonArray row = rows.add<JsonArray>();
        for (size_t c = 0; c < kb->rowCounts[r]; ++c) {
            JsonObject btn = row.add<JsonObject>();
            btn["text"] = kb->rows[r][c].text;
            btn["callback_data"] = kb->rows[r][c].callbackData;
        }
    }
}

void parseErrorFields(JsonDocument& doc, TelegramApiResult& res) {
    res.errorCode = doc["error_code"] | 0;
    const char* desc = doc["description"] | "";
    snprintf(res.description, sizeof(res.description), "%s", desc);
    if (doc["parameters"].is<JsonObject>()) {
        res.retryAfterSec = doc["parameters"]["retry_after"] | 0;
    }
}
} // namespace

Esp32TelegramTransport::Esp32TelegramTransport(const char* botToken) {
    if (botToken) {
        snprintf(botToken_, sizeof(botToken_), "%s", botToken);
    }
}

bool Esp32TelegramTransport::hasValidToken() const {
    if (botToken_[0] == '\0') {
        return false;
    }
    if (strncmp(botToken_, "000000000:", 10) == 0 ||
        strstr(botToken_, "REPLACE_WITH") != nullptr) {
        return false;
    }
    return strchr(botToken_, ':') != nullptr;
}

TelegramApiResult Esp32TelegramTransport::performRequest(const char* method,
                                                         const char* jsonBody,
                                                         String& outResponseBody) {
    TelegramApiResult res{};
    outResponseBody = "";

    if (!hasValidToken()) {
        snprintf(res.description, sizeof(res.description), "BOT_TOKEN_NOT_CONFIGURED");
        return res;
    }

    if (time(nullptr) < 1704067200L) {
        snprintf(res.description, sizeof(res.description), "SYSTEM_TIME_INVALID_FOR_TLS");
        return res;
    }

    WiFiClientSecure tlsClient;
    tlsClient.setCACert(kTelegramRootCaPem); // Verified TLS chain; NEVER setInsecure()
    tlsClient.setHandshakeTimeout(MSCB_TG_HTTP_TIMEOUT_MS / 1000UL);

    char url[192];
    snprintf(url, sizeof(url), "https://api.telegram.org/bot%s/%s", botToken_, method);

    HTTPClient http;
    http.setTimeout(MSCB_TG_HTTP_TIMEOUT_MS);
    http.setReuse(false);
    if (!http.begin(tlsClient, url)) {
        // Clear url buffer so token never lingers on stack
        memset(url, 0, sizeof(url));
        snprintf(res.description, sizeof(res.description), "HTTP_BEGIN_FAILED");
        return res;
    }

    http.addHeader("Content-Type", "application/json");
    const int code = (jsonBody != nullptr)
        ? http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(jsonBody)), strlen(jsonBody))
        : http.GET();

    // Clear URL buffer immediately after request setup
    memset(url, 0, sizeof(url));

    res.httpCode = code;
    if (code <= 0) {
        snprintf(res.description, sizeof(res.description), "TLS_OR_NETWORK_ERR_%d", code);
        http.end();
        return res;
    }

    outResponseBody = http.getString();
    http.end();

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, outResponseBody);
    if (err) {
        snprintf(res.description, sizeof(res.description), "JSON_PARSE_ERR");
        return res;
    }

    const bool okFlag = doc["ok"] | false;
    if (!okFlag || code != 200) {
        parseErrorFields(doc, res);
        res.ok = false;
        return res;
    }

    res.ok = true;
    return res;
}

TelegramApiResult Esp32TelegramTransport::getMe(TelegramBotIdentity& outIdentity) {
    outIdentity = TelegramBotIdentity{};
    String body;
    TelegramApiResult res = performRequest("getMe", nullptr, body);
    if (!res.ok) {
        return res;
    }
    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) {
        res.ok = false;
        snprintf(res.description, sizeof(res.description), "GETME_JSON_ERR");
        return res;
    }
    JsonObject r = doc["result"];
    outIdentity.ok = doc["ok"] | false;
    outIdentity.isBot = r["is_bot"] | false;
    outIdentity.botId = r["id"] | 0LL;
    const char* uname = r["username"] | "";
    snprintf(outIdentity.username, sizeof(outIdentity.username), "%s", uname);
    return res;
}

TelegramApiResult Esp32TelegramTransport::getUpdates(int64_t offset,
                                                     TelegramUpdate* outUpdates,
                                                     size_t maxUpdates,
                                                     size_t& outCount) {
    outCount = 0;
    JsonDocument reqDoc;
    reqDoc["offset"] = offset;
    reqDoc["limit"] = static_cast<int>(maxUpdates);
    reqDoc["timeout"] = 0; // Non-blocking poll
    JsonArray allowed = reqDoc["allowed_updates"].to<JsonArray>();
    allowed.add("message");
    allowed.add("callback_query");

    String reqBody;
    serializeJson(reqDoc, reqBody);

    String respBody;
    TelegramApiResult res = performRequest("getUpdates", reqBody.c_str(), respBody);
    if (!res.ok) {
        return res;
    }

    JsonDocument respDoc;
    if (deserializeJson(respDoc, respBody) != DeserializationError::Ok) {
        res.ok = false;
        snprintf(res.description, sizeof(res.description), "UPDATES_JSON_ERR");
        return res;
    }

    JsonArray arr = respDoc["result"].as<JsonArray>();
    for (JsonObject item : arr) {
        if (outCount >= maxUpdates) {
            break;
        }
        TelegramUpdate& u = outUpdates[outCount];
        u = TelegramUpdate{};
        u.updateId = item["update_id"] | 0LL;

        if (item["callback_query"].is<JsonObject>()) {
            JsonObject cb = item["callback_query"];
            u.type = TelegramUpdateType::kCallbackQuery;
            u.fromUserId = cb["from"]["id"] | 0LL;
            const char* cbId = cb["id"] | "";
            snprintf(u.callbackQueryId, sizeof(u.callbackQueryId), "%s", cbId);
            const char* data = cb["data"] | "";
            snprintf(u.text, sizeof(u.text), "%s", data);

            if (cb["message"].is<JsonObject>()) {
                u.chatId = cb["message"]["chat"]["id"] | 0LL;
                u.messageId = cb["message"]["message_id"] | 0;
                const char* chatType = cb["message"]["chat"]["type"] | "";
                u.isPrivateChat = (strcmp(chatType, "private") == 0);
            }
            ++outCount;
        } else if (item["message"].is<JsonObject>()) {
            JsonObject msg = item["message"];
            u.type = TelegramUpdateType::kMessage;
            u.fromUserId = msg["from"]["id"] | 0LL;
            u.chatId = msg["chat"]["id"] | 0LL;
            u.messageId = msg["message_id"] | 0;
            const char* chatType = msg["chat"]["type"] | "";
            u.isPrivateChat = (strcmp(chatType, "private") == 0);
            const char* txt = msg["text"] | "";
            snprintf(u.text, sizeof(u.text), "%s", txt);
            ++outCount;
        }
    }

    return res;
}

TelegramApiResult Esp32TelegramTransport::sendMessage(int64_t chatId,
                                                      const char* text,
                                                      const InlineKeyboard* keyboard) {
    JsonDocument reqDoc;
    reqDoc["chat_id"] = chatId;
    reqDoc["text"] = text ? text : "";
    serializeKeyboard(reqDoc.as<JsonObject>(), keyboard);

    String reqBody;
    serializeJson(reqDoc, reqBody);

    String respBody;
    TelegramApiResult res = performRequest("sendMessage", reqBody.c_str(), respBody);
    if (res.ok) {
        JsonDocument respDoc;
        if (deserializeJson(respDoc, respBody) == DeserializationError::Ok) {
            res.messageId = respDoc["result"]["message_id"] | 0;
        }
    }
    return res;
}

TelegramApiResult Esp32TelegramTransport::editMessageText(int64_t chatId,
                                                          int32_t messageId,
                                                          const char* text,
                                                          const InlineKeyboard* keyboard) {
    JsonDocument reqDoc;
    reqDoc["chat_id"] = chatId;
    reqDoc["message_id"] = messageId;
    reqDoc["text"] = text ? text : "";
    serializeKeyboard(reqDoc.as<JsonObject>(), keyboard);

    String reqBody;
    serializeJson(reqDoc, reqBody);

    String respBody;
    return performRequest("editMessageText", reqBody.c_str(), respBody);
}

TelegramApiResult Esp32TelegramTransport::answerCallbackQuery(const char* callbackQueryId,
                                                              const char* text,
                                                              bool showAlert) {
    JsonDocument reqDoc;
    reqDoc["callback_query_id"] = callbackQueryId ? callbackQueryId : "";
    if (text && text[0] != '\0') {
        reqDoc["text"] = text;
    }
    reqDoc["show_alert"] = showAlert;

    String reqBody;
    serializeJson(reqDoc, reqBody);

    String respBody;
    return performRequest("answerCallbackQuery", reqBody.c_str(), respBody);
}

TelegramApiResult Esp32TelegramTransport::deleteMessage(int64_t chatId, int32_t messageId) {
    JsonDocument reqDoc;
    reqDoc["chat_id"] = chatId;
    reqDoc["message_id"] = messageId;

    String reqBody;
    serializeJson(reqDoc, reqBody);

    String respBody;
    return performRequest("deleteMessage", reqBody.c_str(), respBody);
}

} // namespace gateway
} // namespace mscb
#endif
