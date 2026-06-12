#ifndef CONFIG_H
#define CONFIG_H

// ── Audio (bread-compact-wifi-lcd Simplex I2S) ──────────────────────────────
#define AUDIO_INPUT_SAMPLE_RATE   16000
#define AUDIO_OUTPUT_SAMPLE_RATE  24000
#define AUDIO_I2S_METHOD_SIMPLEX

#define AUDIO_I2S_MIC_GPIO_WS     4
#define AUDIO_I2S_MIC_GPIO_SCK      5
#define AUDIO_I2S_MIC_GPIO_DIN      6
#define AUDIO_I2S_SPK_GPIO_DOUT     7
#define AUDIO_I2S_SPK_GPIO_BCLK    15
#define AUDIO_I2S_SPK_GPIO_LRCK    16

#define AUDIO_I2S_DMA_DESC_NUM      6
#define AUDIO_I2S_DMA_FRAME_NUM    240

// ── VAD（说完即停，不再固定 3s）────────────────────────────────────────────
// 每帧分析时长（ms）
#define AUDIO_VAD_FRAME_MS           30
// 判定“开始说话”的能量阈值（环境吵就调高，默认 500~1500）
#define AUDIO_VAD_START_THRESHOLD    800
// 判定“静音”的能量阈值（应低于 START）
#define AUDIO_VAD_SILENCE_THRESHOLD  400
// 连续静音多久视为说完（ms）
#define AUDIO_VAD_SILENCE_MS         700
// 开录前保留的预滚动缓冲（ms），避免切掉首字
#define AUDIO_VAD_PRE_ROLL_MS        300
// 最短有效语音（ms），太短则丢弃重听
#define AUDIO_VAD_MIN_SPEECH_MS      300
// 最长录音（ms），防止一直录
#define AUDIO_VAD_MAX_RECORD_MS      10000
// 按键后等待开口的最长时间（ms）
#define AUDIO_VAD_LISTEN_TIMEOUT_MS  8000

// ── Board ───────────────────────────────────────────────────────────────────
#define BOOT_BUTTON_GPIO         0
#define BUILTIN_LED_GPIO        48
#define BOARD_LED_ACTIVE_LOW     0

// ── WiFi ────────────────────────────────────────────────────────────────────
#define WIFI_SSID               "MyPhone"
#define WIFI_PASSWORD           "Myphone123"
#define WIFI_CONNECT_TIMEOUT_MS 30000

// ── HTTP backend (legged_backend) ───────────────────────────────────────────
#define HTTP_BACKEND_HOST       "192.168.15.175"
#define HTTP_BACKEND_PORT       8080
#define HTTP_AUDIO_UPLOAD_PATH  "/api/audio/upload"
#define HTTP_UPLOAD_TIMEOUT_MS  8000
#define HTTP_KEEP_ALIVE         0

#endif
