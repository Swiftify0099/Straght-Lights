#include "../native/test_harness.h"
#include "../native/mocks.h"
#include "wifi/wifi_manager.h"
#include "config/build_config.h"

using namespace mscb::gateway;
using namespace mscb::test;

MSCB_TEST(Wifi, ValidConfigConnectsAndTracksStatusWithoutPasswordLeak) {
    InMemoryGatewayStorage storage;
    MockWifiHal hal;
    hal.nextStatus = WifiHalStatus::kConnected;
    hal.rssi = -48;
    hal.ip = "10.0.0.25";

    WifiManager mgr(hal, storage);
    EXPECT_TRUE(mgr.begin(1000UL, "OfficeNet", "SuperSecretPass99", "MSCB-GW-SETUP", "SetupPass123"));
    mgr.update(1100UL);

    EXPECT_TRUE(mgr.isConnected());
    WifiStatusSnapshot snap = mgr.snapshot();
    EXPECT_TRUE(snap.state == WifiState::kConnected);
    EXPECT_STREQ(snap.ssid, "OfficeNet");
    EXPECT_EQ(snap.rssiDbm, -48);
    EXPECT_STREQ(snap.ipAddress, "10.0.0.25");
    EXPECT_NOT_CONTAINS(snap.lastError, "SuperSecretPass99");
}

MSCB_TEST(Wifi, InvalidPasswordAndTimeoutHandleGracefully) {
    InMemoryGatewayStorage storage;
    MockWifiHal hal;
    hal.nextStatus = WifiHalStatus::kAuthFailed;

    WifiManager mgr(hal, storage);
    mgr.begin(1000UL, "HomeWiFi", "WrongPass123", "MSCB-GW-SETUP", "SetupPass123");
    mgr.update(1050UL);

    EXPECT_FALSE(mgr.isConnected());
    WifiStatusSnapshot snap = mgr.snapshot();
    EXPECT_TRUE(snap.state == WifiState::kDisconnectedBackoff);
    EXPECT_STREQ(snap.lastError, "WIFI_AUTH_FAILED");
    EXPECT_NOT_CONTAINS(snap.lastError, "WrongPass123");

    // Timeout test
    hal.nextStatus = WifiHalStatus::kConnecting;
    mgr.begin(5000UL, "SlowNet", "ValidPass123", "MSCB-GW-SETUP", "SetupPass123");
    mgr.update(5000UL + MSCB_WIFI_CONNECT_TIMEOUT_MS + 10UL);
    snap = mgr.snapshot();
    EXPECT_TRUE(snap.state == WifiState::kDisconnectedBackoff);
    EXPECT_STREQ(snap.lastError, "WIFI_CONNECT_TIMEOUT");
}

MSCB_TEST(Wifi, DisconnectionAndNonBlockingReconnection) {
    InMemoryGatewayStorage storage;
    MockWifiHal hal;
    hal.nextStatus = WifiHalStatus::kConnected;

    WifiManager mgr(hal, storage);
    mgr.begin(1000UL, "PoleNet", "ValidPass123", "MSCB-GW-SETUP", "SetupPass123");
    mgr.update(1100UL);
    EXPECT_TRUE(mgr.isConnected());

    // Simulate Wi-Fi drop
    hal.nextStatus = WifiHalStatus::kDisconnected;
    mgr.update(2000UL);
    EXPECT_FALSE(mgr.isConnected());
    EXPECT_TRUE(mgr.snapshot().state == WifiState::kDisconnectedBackoff);

    // Before reconnect interval -> does not retry yet
    int callsBefore = hal.beginCalls;
    mgr.update(2000UL + MSCB_WIFI_RECONNECT_INTERVAL_MS - 100UL);
    EXPECT_EQ(hal.beginCalls, callsBefore);

    // After reconnect interval -> reconnects when Wi-Fi returns
    hal.nextStatus = WifiHalStatus::kConnected;
    mgr.update(2000UL + MSCB_WIFI_RECONNECT_INTERVAL_MS + 10UL);
    EXPECT_EQ(hal.beginCalls, callsBefore + 1);
    mgr.update(2000UL + MSCB_WIFI_RECONNECT_INTERVAL_MS + 20UL);
    EXPECT_TRUE(mgr.isConnected());
}

MSCB_TEST(Wifi, PendingCredentialReplacementCommitsOnlyAfterVerification) {
    InMemoryGatewayStorage storage;
    MockWifiHal hal;
    hal.statusBySsid["OldNet"] = WifiHalStatus::kConnected;
    hal.statusBySsid["NewNet"] = WifiHalStatus::kConnected;

    WifiManager mgr(hal, storage);
    mgr.begin(1000UL, "OldNet", "OldPassword1", "MSCB-GW-SETUP", "SetupPass123");
    mgr.update(1100UL);
    EXPECT_TRUE(mgr.isConnected());

    char err[64]{};
    EXPECT_TRUE(mgr.beginPendingReplacement("NewNet", "NewPassword2", 2000UL, err, sizeof(err)));
    EXPECT_TRUE(mgr.isVerifyingPending());

    // Active storage MUST still hold OldNet until verification completes!
    WifiCredentials storedActive{};
    EXPECT_TRUE(storage.loadActiveWifi(storedActive));
    EXPECT_STREQ(storedActive.ssid, "OldNet");

    mgr.update(2100UL);
    EXPECT_TRUE(mgr.isConnected());
    mgr.notifyPendingVerificationResult(true, "OK", 2200UL);
    EXPECT_FALSE(mgr.isVerifyingPending());

    // Now committed to NewNet and pending cleared
    EXPECT_TRUE(storage.loadActiveWifi(storedActive));
    EXPECT_STREQ(storedActive.ssid, "NewNet");
    WifiCredentials pendingCheck{};
    EXPECT_FALSE(storage.loadPendingWifi(pendingCheck));

    char resMsg[128]{};
    EXPECT_TRUE(mgr.consumePendingResult(resMsg, sizeof(resMsg)) == PendingCommitResult::kCommitted);
}

MSCB_TEST(Wifi, RollbackToOldCredentialsOnFailureOrTimeout) {
    InMemoryGatewayStorage storage;
    MockWifiHal hal;
    hal.statusBySsid["GoodNet"] = WifiHalStatus::kConnected;
    hal.statusBySsid["BadNet"] = WifiHalStatus::kAuthFailed;

    WifiManager mgr(hal, storage);
    mgr.begin(1000UL, "GoodNet", "GoodPass123", "MSCB-GW-SETUP", "SetupPass123");
    mgr.update(1100UL);
    EXPECT_TRUE(mgr.isConnected());

    char err[64]{};
    EXPECT_TRUE(mgr.beginPendingReplacement("BadNet", "WrongPass999", 2000UL, err, sizeof(err)));
    mgr.update(2100UL); // triggers AuthFailed rollback

    EXPECT_FALSE(mgr.isVerifyingPending());
    char resMsg[128]{};
    EXPECT_TRUE(mgr.consumePendingResult(resMsg, sizeof(resMsg)) == PendingCommitResult::kRolledBack);
    EXPECT_NOT_CONTAINS(resMsg, "WrongPass999");

    // Reconnects back to GoodNet!
    EXPECT_STREQ(hal.lastSsid.c_str(), "GoodNet");
    mgr.update(2200UL);
    EXPECT_TRUE(mgr.isConnected());
    EXPECT_STREQ(mgr.snapshot().ssid, "GoodNet");

    // Also test rollback when Wi-Fi connects to an AP without Internet / Telegram API failure
    hal.statusBySsid["NoInternetNet"] = WifiHalStatus::kConnected;
    EXPECT_TRUE(mgr.beginPendingReplacement("NoInternetNet", "ValidPass123", 3000UL, err, sizeof(err)));
    mgr.update(3100UL);
    mgr.notifyPendingVerificationResult(false, "TLS_OR_NETWORK_ERR", 3200UL);
    EXPECT_TRUE(mgr.consumePendingResult(resMsg, sizeof(resMsg)) == PendingCommitResult::kRolledBack);
    EXPECT_STREQ(hal.lastSsid.c_str(), "GoodNet");
}

MSCB_TEST(Wifi, UnprovisionedBootStartsProtectedSetupPortal) {
    InMemoryGatewayStorage storage;
    MockWifiHal hal;
    WifiManager mgr(hal, storage);

    mgr.begin(1000UL, "REPLACE_WITH_WIFI_SSID", "REPLACE_WITH_WIFI_PASSWORD",
              "MSCB-GW-SETUP", "PortalPass123");
    EXPECT_TRUE(mgr.isSetupPortalActive());
    EXPECT_TRUE(hal.portalStarted);
    EXPECT_TRUE(mgr.snapshot().state == WifiState::kUnprovisionedPortal);
}
