#include <Arduino.h>
#include <WiFi.h>

#include "config.h"
#include "network_module.h"
#include "serial_log.h"

static bool s_staConnected = false;

static const char* wifiStatusText(wl_status_t status) {
    switch (status) {
        case WL_IDLE_STATUS: return "IDLE";
        case WL_NO_SSID_AVAIL: return "NO_SSID_AVAIL";
        case WL_SCAN_COMPLETED: return "SCAN_COMPLETED";
        case WL_CONNECTED: return "CONNECTED";
        case WL_CONNECT_FAILED: return "CONNECT_FAILED";
        case WL_CONNECTION_LOST: return "CONNECTION_LOST";
        case WL_DISCONNECTED: return "DISCONNECTED";
        default: return "UNKNOWN";
    }
}

static void logWifiScan() {
    serial_log_println("WiFi: scanning nearby APs...");
    const int count = WiFi.scanNetworks(false, true);
    if (count <= 0) {
        serial_log_println("WiFi: scan found no APs");
        return;
    }

    bool foundTarget = false;
    for (int i = 0; i < count; ++i) {
        const String ssid = WiFi.SSID(i);
        serial_log_printf(
            "WiFi: [%d] %s RSSI=%d ch=%d",
            i,
            ssid.c_str(),
            WiFi.RSSI(i),
            WiFi.channel(i)
        );
        if (ssid == WIFI_SSID) {
            foundTarget = true;
        }
    }

    if (foundTarget) {
        serial_log_printf("WiFi: target SSID '%s' is visible (check password)", WIFI_SSID);
    } else {
        serial_log_printf("WiFi: target SSID '%s' NOT found (typo? 5GHz-only?)", WIFI_SSID);
    }
    WiFi.scanDelete();
}

bool network_sta_connect() {
    if (WiFi.status() == WL_CONNECTED) {
        s_staConnected = true;
        return true;
    }

    s_staConnected = false;
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.disconnect(true, true);
    delay(100);

    serial_log_printf("WiFi: connecting to '%s'...", WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    const uint32_t startMs = millis();
    wl_status_t lastStatus = WL_IDLE_STATUS;

    while (WiFi.status() != WL_CONNECTED) {
        const wl_status_t status = WiFi.status();
        if (status != lastStatus) {
            serial_log_printf("WiFi: status=%s (%d)", wifiStatusText(status), status);
            lastStatus = status;
        }

        if (status == WL_NO_SSID_AVAIL || status == WL_CONNECT_FAILED) {
            break;
        }

        if (millis() - startMs > WIFI_CONNECT_TIMEOUT_MS) {
            serial_log_println("WiFi: connect timeout");
            logWifiScan();
            return false;
        }
        delay(200);
    }

    if (WiFi.status() != WL_CONNECTED) {
        serial_log_printf(
            "WiFi: connect failed status=%s (%d)",
            wifiStatusText(WiFi.status()),
            WiFi.status()
        );
        logWifiScan();
        return false;
    }

    s_staConnected = true;
    serial_log_printf(
        "WiFi: connected IP=%s RSSI=%d",
        WiFi.localIP().toString().c_str(),
        WiFi.RSSI()
    );
    return true;
}

bool network_sta_connected() {
    return s_staConnected && (WiFi.status() == WL_CONNECTED);
}

String network_sta_local_ip() {
    if (!network_sta_connected()) {
        return String("0.0.0.0");
    }
    return WiFi.localIP().toString();
}
