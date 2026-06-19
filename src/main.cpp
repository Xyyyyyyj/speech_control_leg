#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "config.h"
#include "audio_module.h"
#include "http_client_module.h"
#include "network_module.h"
#include "serial_log.h"

static volatile bool s_busy = false;
static volatile bool s_lastUploadOk = false;

static void setBoardLed(bool on) {
#if defined(BUILTIN_LED_GPIO) && (BUILTIN_LED_GPIO >= 0)
    digitalWrite(
        BUILTIN_LED_GPIO,
#if BOARD_LED_ACTIVE_LOW
        on ? LOW : HIGH
#else
        on ? HIGH : LOW
#endif
    );
#endif
}

static void printHelp() {
    serial_log_println("Speech Control - legged_backend uploader");
    serial_log_println("  help   -> print this help");
    serial_log_println("  status -> WiFi / upload status");
    serial_log_println("  record -> record and upload now");
    serial_log_printf(
        "  upload -> http://%s:%d%s",
        HTTP_BACKEND_HOST,
        HTTP_BACKEND_PORT,
        HTTP_AUDIO_UPLOAD_PATH
    );
    serial_log_println("  Boot button -> VAD record (stop when you finish speaking)");
}

static void handleSerialCommands() {
    static String line;

    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\r') {
            continue;
        }

        if (c != '\n') {
            if (line.length() < 64) {
                line += c;
            }
            continue;
        }

        String cmd = line;
        line = "";
        cmd.trim();
        if (cmd.length() == 0) {
            continue;
        }

        String lower = cmd;
        lower.toLowerCase();

        if (lower == "help" || lower == "h" || lower == "?") {
            printHelp();
            continue;
        }

        if (lower == "status") {
            serial_log_printf(
                "WiFi=%s IP=%s busy=%s last_upload=%s",
                network_sta_connected() ? "up" : "down",
                network_sta_local_ip().c_str(),
                s_busy ? "yes" : "no",
                s_lastUploadOk ? "ok" : "fail"
            );
            continue;
        }

        if (lower == "record" || lower == "rec") {
            if (!s_busy) {
                s_busy = true;
            }
            continue;
        }

        serial_log_println("Unknown command. Type: help");
    }
}

static bool recordAndUpload() {
    serial_log_println("Upload: start");

    if (!network_sta_connected()) {
        serial_log_println("Upload: FAIL step=wifi (not connected)");
        return false;
    }
    serial_log_printf(
        "Upload: wifi ok IP=%s backend=http://%s:%d%s",
        network_sta_local_ip().c_str(),
        HTTP_BACKEND_HOST,
        HTTP_BACKEND_PORT,
        HTTP_AUDIO_UPLOAD_PATH
    );

    if (!audio_init()) {
        serial_log_println("Upload: FAIL step=audio_init (I2S mic)");
        return false;
    }
    serial_log_println("Upload: audio init ok, VAD listening...");

    uint8_t* wav = nullptr;
    size_t wav_len = 0;
    if (!audio_record_wav(&wav, &wav_len)) {
        serial_log_println("Upload: FAIL step=record (timeout/no speech/I2S error)");
        return false;
    }
    serial_log_printf("Upload: record ok wav_len=%u bytes", static_cast<unsigned>(wav_len));

    const bool ok = http_client_upload_wav(wav, wav_len);
    free(wav);
    if (!ok) {
        serial_log_println("Upload: FAIL step=http (see HTTP log above)");
    }
    return ok;
}

static void wifiTask(void* arg) {
    (void)arg;

    for (;;) {
        if (!network_sta_connected()) {
            serial_log_println("WiFi: connecting...");
            if (network_sta_connect()) {
                serial_log_printf(
                    "WiFi: connected IP=%s backend=http://%s:%d%s",
                    network_sta_local_ip().c_str(),
                    HTTP_BACKEND_HOST,
                    HTTP_BACKEND_PORT,
                    HTTP_AUDIO_UPLOAD_PATH
                );
            } else {
                serial_log_println("WiFi: connect failed, retry in 5s");
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

static void recordTask(void* arg) {
    (void)arg;

    for (;;) {
        if (!s_busy) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        setBoardLed(true);
        s_lastUploadOk = recordAndUpload();
        setBoardLed(s_lastUploadOk);

        if (s_lastUploadOk) {
            serial_log_println("Done: upload ok");
        } else {
            serial_log_println("Done: upload failed (see Upload:/Audio:/HTTP: lines above)");
        }

        s_busy = false;
        vTaskDelay(pdMS_TO_TICKS(300));
        setBoardLed(false);
    }
}

static void buttonTask(void* arg) {
    (void)arg;

    bool lastPressed = false;
    uint32_t lastEdgeMs = 0;

    for (;;) {
        const bool pressed = (digitalRead(BOOT_BUTTON_GPIO) == LOW);
        const uint32_t nowMs = millis();

        if (pressed && !lastPressed && (nowMs - lastEdgeMs > 300)) {
            lastEdgeMs = nowMs;
            if (!s_busy) {
                serial_log_println("Button: start VAD listen");
                s_busy = true;
            } else {
                serial_log_println("Button: busy, ignored");
            }
        }

        lastPressed = pressed;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

static void controlTask(void* arg) {
    (void)arg;

    for (;;) {
        handleSerialCommands();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void setup() {
    pinMode(BUILTIN_LED_GPIO, OUTPUT);
    setBoardLed(false);

    serial_log_init();
    serial_log_println("");
    serial_log_println("=== Speech Control ESP32-S3 ===");
    serial_log_printf("Build: %s %s", __DATE__, __TIME__);

    for (int i = 0; i < 3; ++i) {
        setBoardLed(true);
        delay(150);
        setBoardLed(false);
        delay(150);
    }

    pinMode(BOOT_BUTTON_GPIO, INPUT_PULLUP);

    http_client_init();
    printHelp();

    xTaskCreatePinnedToCore(wifiTask, "wifi_task", 4096, nullptr, 1, nullptr, 0);
    xTaskCreatePinnedToCore(recordTask, "record_task", 8192, nullptr, 2, nullptr, 1);
    xTaskCreatePinnedToCore(buttonTask, "button_task", 2048, nullptr, 1, nullptr, 1);
    xTaskCreatePinnedToCore(controlTask, "control_task", 4096, nullptr, 1, nullptr, 0);

    serial_log_println("Init: tasks started (WiFi/audio on demand)");
}

void loop() {
    static uint32_t lastBeatMs = 0;
    static bool beatOn = false;
    const uint32_t nowMs = millis();

    if (nowMs - lastBeatMs >= 1000) {
        lastBeatMs = nowMs;
        beatOn = !beatOn;
        setBoardLed(beatOn);
        serial_log_printf("heartbeat uptime=%lus", nowMs / 1000);
    }

    vTaskDelay(pdMS_TO_TICKS(50));
}
