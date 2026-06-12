#ifndef AUDIO_MODULE_H
#define AUDIO_MODULE_H

#include <cstddef>
#include <cstdint>

bool audio_init();
void audio_deinit();

// VAD 录音：检测到说话开始，静音结束后自动停止，封装为 WAV。
// Caller must free(*out_buf) with free().
bool audio_record_wav(uint8_t** out_buf, size_t* out_len);

#endif
