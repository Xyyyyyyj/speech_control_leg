#ifndef SERIAL_LOG_H
#define SERIAL_LOG_H

#include <Arduino.h>

void serial_log_init();
void serial_log_println(const char* msg);
void serial_log_printf(const char* fmt, ...);

#endif
