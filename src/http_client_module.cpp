#include <HTTPClient.h>
#include <WiFiClient.h>

#include "config.h"
#include "http_client_module.h"
#include "network_module.h"

static WiFiClient s_wifiClient;
static HTTPClient s_http;

static String uploadUrl() {
    return String("http://") + HTTP_BACKEND_HOST + ":" + String(HTTP_BACKEND_PORT) +
           HTTP_AUDIO_UPLOAD_PATH;
}

void http_client_init() {
    s_http.setReuse(HTTP_KEEP_ALIVE != 0);
    s_http.setTimeout(HTTP_UPLOAD_TIMEOUT_MS);
}

void http_client_reset() {
    s_http.end();
    s_wifiClient.stop();
}

static void drainResponseBody() {
    WiFiClient* stream = s_http.getStreamPtr();
    if (!stream) {
        return;
    }

    int remaining = s_http.getSize();
    const uint32_t deadline = millis() + HTTP_UPLOAD_TIMEOUT_MS;
    while (remaining > 0 && static_cast<int32_t>(deadline - millis()) > 0) {
        if (stream->available() > 0) {
            stream->read();
            remaining--;
            continue;
        }
        if (!stream->connected()) {
            break;
        }
        delay(1);
    }

    while (stream->available() > 0) {
        stream->read();
    }
}

bool http_client_upload_wav(const uint8_t* wav, size_t len) {
    if (!wav || len == 0) {
        return false;
    }
    if (!network_sta_connected()) {
        http_client_reset();
        return false;
    }

    http_client_reset();
    if (!s_http.begin(s_wifiClient, uploadUrl())) {
        Serial.println("HTTP: begin failed");
        return false;
    }

    s_http.addHeader("Content-Type", "audio/wav", false, true);
    const int code = s_http.POST(const_cast<uint8_t*>(wav), len);

    if (code >= 200 && code < 300) {
        drainResponseBody();
        http_client_reset();
        Serial.printf("HTTP: upload ok code=%d len=%u\n", code, len);
        return true;
    }

    Serial.printf(
        "HTTP: upload failed code=%d (%s)\n",
        code,
        HTTPClient::errorToString(code).c_str()
    );
    http_client_reset();
    return false;
}
