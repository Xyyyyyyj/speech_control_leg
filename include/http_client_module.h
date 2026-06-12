#ifndef HTTP_CLIENT_MODULE_H
#define HTTP_CLIENT_MODULE_H

#include <cstddef>
#include <cstdint>

void http_client_init();
void http_client_reset();
bool http_client_upload_wav(const uint8_t* wav, size_t len);

#endif
