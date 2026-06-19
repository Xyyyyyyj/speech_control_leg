#include "audio_module.h"

#include <Arduino.h>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <driver/i2s_common.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>

#include "config.h"
#include "serial_log.h"

static i2s_chan_handle_t s_rx_handle = nullptr;
static bool s_ready = false;

enum VadState : uint8_t {
    VAD_WAIT_SPEECH = 0,
    VAD_RECORDING = 1,
};

static bool init_mic_i2s() {
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = AUDIO_I2S_DMA_DESC_NUM;
    chan_cfg.dma_frame_num = AUDIO_I2S_DMA_FRAME_NUM;
    chan_cfg.auto_clear = true;

    if (i2s_new_channel(&chan_cfg, nullptr, &s_rx_handle) != ESP_OK) {
        serial_log_println("Audio: i2s_new_channel failed");
        return false;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_INPUT_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(AUDIO_I2S_MIC_GPIO_SCK),
            .ws = static_cast<gpio_num_t>(AUDIO_I2S_MIC_GPIO_WS),
            .dout = I2S_GPIO_UNUSED,
            .din = static_cast<gpio_num_t>(AUDIO_I2S_MIC_GPIO_DIN),
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;

    if (i2s_channel_init_std_mode(s_rx_handle, &std_cfg) != ESP_OK) {
        serial_log_println("Audio: i2s_channel_init_std_mode failed");
        return false;
    }

    if (i2s_channel_enable(s_rx_handle) != ESP_OK) {
        serial_log_println("Audio: i2s_channel_enable failed");
        return false;
    }

    serial_log_printf(
        "Audio: mic I2S ready %d Hz WS=%d SCK=%d DIN=%d",
        AUDIO_INPUT_SAMPLE_RATE,
        AUDIO_I2S_MIC_GPIO_WS,
        AUDIO_I2S_MIC_GPIO_SCK,
        AUDIO_I2S_MIC_GPIO_DIN
    );
    return true;
}

static void write_wav_header(uint8_t* hdr, uint32_t pcm_bytes) {
    const uint32_t sample_rate = AUDIO_INPUT_SAMPLE_RATE;
    const uint16_t channels = 1;
    const uint16_t bits = 16;
    const uint32_t byte_rate = sample_rate * channels * bits / 8;
    const uint16_t block_align = channels * bits / 8;
    const uint32_t riff_size = 36 + pcm_bytes;

    auto put32 = [&](int off, uint32_t v) {
        hdr[off + 0] = static_cast<uint8_t>(v);
        hdr[off + 1] = static_cast<uint8_t>(v >> 8);
        hdr[off + 2] = static_cast<uint8_t>(v >> 16);
        hdr[off + 3] = static_cast<uint8_t>(v >> 24);
    };
    auto put16 = [&](int off, uint16_t v) {
        hdr[off + 0] = static_cast<uint8_t>(v);
        hdr[off + 1] = static_cast<uint8_t>(v >> 8);
    };

    hdr[0] = 'R'; hdr[1] = 'I'; hdr[2] = 'F'; hdr[3] = 'F';
    put32(4, riff_size);
    hdr[8] = 'W'; hdr[9] = 'A'; hdr[10] = 'V'; hdr[11] = 'E';
    hdr[12] = 'f'; hdr[13] = 'm'; hdr[14] = 't'; hdr[15] = ' ';
    put32(16, 16);
    put16(20, 1);
    put16(22, channels);
    put32(24, sample_rate);
    put32(28, byte_rate);
    put16(32, block_align);
    put16(34, bits);
    hdr[36] = 'd'; hdr[37] = 'a'; hdr[38] = 't'; hdr[39] = 'a';
    put32(40, pcm_bytes);
}

static int16_t i2s_sample_to_pcm(int32_t raw) {
    int32_t value = raw >> 12;
    if (value > INT16_MAX) {
        return INT16_MAX;
    }
    if (value < INT16_MIN) {
        return INT16_MIN;
    }
    return static_cast<int16_t>(value);
}

static int32_t frame_energy(const int16_t* samples, size_t count) {
    if (count == 0) {
        return 0;
    }
    int64_t sum = 0;
    for (size_t i = 0; i < count; ++i) {
        const int32_t s = samples[i];
        sum += (s >= 0) ? s : -s;
    }
    return static_cast<int32_t>(sum / static_cast<int64_t>(count));
}

static int16_t* alloc_pcm_buffer(size_t samples) {
    int16_t* buf = static_cast<int16_t*>(
        heap_caps_malloc(samples * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!buf) {
        buf = static_cast<int16_t*>(malloc(samples * sizeof(int16_t)));
    }
    return buf;
}

static bool read_i2s_frame(int16_t* out, size_t count, size_t* out_read) {
    int32_t bit32_buf[512];
    const size_t chunk = min(count, static_cast<size_t>(512));
    size_t bytes_read = 0;

    const esp_err_t err = i2s_channel_read(
        s_rx_handle,
        bit32_buf,
        chunk * sizeof(int32_t),
        &bytes_read,
        pdMS_TO_TICKS(500));

    if (err != ESP_OK || bytes_read == 0) {
        return false;
    }

    const size_t got = bytes_read / sizeof(int32_t);
    for (size_t i = 0; i < got; ++i) {
        out[i] = i2s_sample_to_pcm(bit32_buf[i]);
    }
    *out_read = got;
    return true;
}

struct PreRollBuffer {
    int16_t* data = nullptr;
    size_t capacity = 0;
    size_t write_idx = 0;
    size_t count = 0;

    bool init(size_t samples) {
        data = alloc_pcm_buffer(samples);
        capacity = samples;
        write_idx = 0;
        count = 0;
        return data != nullptr;
    }

    void free_buffer() {
        if (data) {
            free(data);
            data = nullptr;
        }
        capacity = 0;
        write_idx = 0;
        count = 0;
    }

    void push(int16_t sample) {
        if (!data || capacity == 0) {
            return;
        }
        data[write_idx] = sample;
        write_idx = (write_idx + 1) % capacity;
        if (count < capacity) {
            count++;
        }
    }

    void append_to(int16_t* dst, size_t& offset) const {
        if (!data || count == 0) {
            return;
        }
        const size_t start = (write_idx + capacity - count) % capacity;
        for (size_t i = 0; i < count; ++i) {
            dst[offset++] = data[(start + i) % capacity];
        }
    }
};

bool audio_init() {
    if (s_ready) {
        return true;
    }
    s_ready = init_mic_i2s();
    return s_ready;
}

void audio_deinit() {
    if (s_rx_handle != nullptr) {
        i2s_channel_disable(s_rx_handle);
        i2s_del_channel(s_rx_handle);
        s_rx_handle = nullptr;
    }
    s_ready = false;
}

bool audio_record_wav(uint8_t** out_buf, size_t* out_len) {
    if (!out_buf || !out_len) {
        return false;
    }
    *out_buf = nullptr;
    *out_len = 0;

    if (!s_ready && !audio_init()) {
        return false;
    }

    const size_t frame_samples =
        static_cast<size_t>(AUDIO_INPUT_SAMPLE_RATE) * AUDIO_VAD_FRAME_MS / 1000;
    const size_t max_samples =
        static_cast<size_t>(AUDIO_INPUT_SAMPLE_RATE) * AUDIO_VAD_MAX_RECORD_MS / 1000;
    const size_t pre_roll_samples =
        static_cast<size_t>(AUDIO_INPUT_SAMPLE_RATE) * AUDIO_VAD_PRE_ROLL_MS / 1000;

    int16_t* pcm = alloc_pcm_buffer(max_samples);
    if (!pcm) {
        serial_log_println("Audio: PCM alloc failed");
        return false;
    }

    PreRollBuffer pre_roll;
    if (!pre_roll.init(pre_roll_samples)) {
        serial_log_println("Audio: pre-roll alloc failed");
        free(pcm);
        return false;
    }

    int16_t* frame = static_cast<int16_t*>(malloc(frame_samples * sizeof(int16_t)));
    if (!frame) {
        pre_roll.free_buffer();
        free(pcm);
        serial_log_println("Audio: frame alloc failed");
        return false;
    }

    serial_log_println("Audio: VAD listening, speak now...");

    VadState state = VAD_WAIT_SPEECH;
    size_t pcm_count = 0;
    const uint32_t listen_start_ms = millis();
    uint32_t record_start_ms = 0;
    uint32_t last_voice_ms = 0;

    bool done = false;
    bool success = false;

    while (!done) {
        size_t got = 0;
        if (!read_i2s_frame(frame, frame_samples, &got) || got == 0) {
            serial_log_println("Audio: i2s read failed");
            break;
        }

        const int32_t energy = frame_energy(frame, got);
        const uint32_t now_ms = millis();

        if (state == VAD_WAIT_SPEECH) {
            for (size_t i = 0; i < got; ++i) {
                pre_roll.push(frame[i]);
            }

            if (energy >= AUDIO_VAD_START_THRESHOLD) {
                state = VAD_RECORDING;
                record_start_ms = now_ms;
                last_voice_ms = now_ms;
                pre_roll.append_to(pcm, pcm_count);
                for (size_t i = 0; i < got; ++i) {
                    if (pcm_count >= max_samples) {
                        break;
                    }
                    pcm[pcm_count++] = frame[i];
                }
                serial_log_printf("Audio: speech start (energy=%ld)", static_cast<long>(energy));
            } else if (now_ms - listen_start_ms >= AUDIO_VAD_LISTEN_TIMEOUT_MS) {
                serial_log_printf(
                    "Audio: listen timeout, no speech (last_energy=%ld threshold=%d)",
                    static_cast<long>(energy),
                    AUDIO_VAD_START_THRESHOLD
                );
                done = true;
            }
            continue;
        }

        // VAD_RECORDING
        for (size_t i = 0; i < got; ++i) {
            if (pcm_count >= max_samples) {
                done = true;
                success = true;
                serial_log_println("Audio: max duration reached");
                break;
            }
            pcm[pcm_count++] = frame[i];
        }

        if (energy >= AUDIO_VAD_SILENCE_THRESHOLD) {
            last_voice_ms = now_ms;
        }

        const uint32_t speech_ms = now_ms - record_start_ms;
        const uint32_t silence_ms = now_ms - last_voice_ms;

        if (speech_ms >= AUDIO_VAD_MAX_RECORD_MS) {
            serial_log_println("Audio: max record time");
            done = true;
            success = pcm_count > 0;
        } else if (
            speech_ms >= AUDIO_VAD_MIN_SPEECH_MS &&
            silence_ms >= AUDIO_VAD_SILENCE_MS) {
            serial_log_printf("Audio: speech end after %lu ms (silence %u ms)", speech_ms, AUDIO_VAD_SILENCE_MS);
            done = true;
            success = true;
        }
    }

    free(frame);
    pre_roll.free_buffer();

    if (!success || pcm_count == 0) {
        serial_log_println("Audio: no valid speech captured");
        free(pcm);
        return false;
    }

    const size_t actual_pcm_bytes = pcm_count * sizeof(int16_t);
    const size_t actual_wav_bytes = 44 + actual_pcm_bytes;

    uint8_t* wav = static_cast<uint8_t*>(
        heap_caps_malloc(actual_wav_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!wav) {
        wav = static_cast<uint8_t*>(malloc(actual_wav_bytes));
    }
    if (!wav) {
        serial_log_println("Audio: WAV alloc failed");
        free(pcm);
        return false;
    }

    write_wav_header(wav, static_cast<uint32_t>(actual_pcm_bytes));
    memcpy(wav + 44, pcm, actual_pcm_bytes);
    free(pcm);

    *out_buf = wav;
    *out_len = actual_wav_bytes;

    const uint32_t duration_ms = static_cast<uint32_t>(pcm_count * 1000 / AUDIO_INPUT_SAMPLE_RATE);
    serial_log_printf("Audio: WAV ready %u bytes, %u ms", actual_wav_bytes, duration_ms);
    return true;
}
