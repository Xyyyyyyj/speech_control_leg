#ifndef NETWORK_MODULE_H
#define NETWORK_MODULE_H

#include <Arduino.h>

bool network_sta_connect();
bool network_sta_connected();
String network_sta_local_ip();

#endif
