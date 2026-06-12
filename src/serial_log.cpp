#include "serial_log.h"

#include <cstdarg>
#include <cstdio>
#include <esp_log.h>

static const char* TAG = "serial";
static bool s_uart0Ready = false;

void serial_log_init() {
    Serial.begin(115200);
    delay(100);

    // 4D GEN4 模块 UART0: TX=GPIO43, RX=GPIO44（接 USB 转串口时可看到日志）
    Serial0.begin(115200, SERIAL_8N1, 44, 43);
    s_uart0Ready = true;
    delay(100);
}

void serial_log_println(const char* msg) {
    ESP_LOGI(TAG, "%s", msg);
    Serial.println(msg);
    if (s_uart0Ready) {
        Serial0.println(msg);
    }
}

void serial_log_printf(const char* fmt, ...) {
    char buf[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    ESP_LOGI(TAG, "%s", buf);
    Serial.println(buf);
    if (s_uart0Ready) {
        Serial0.println(buf);
    }
}
