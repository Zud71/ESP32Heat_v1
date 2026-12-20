#pragma once
#include <stdint.h>

void http_init();
void http_ws_poll();       // вызывать из loop(): единственная точка вызова ws
uint32_t http_sessions();  // число активных сессий (для /system/metrics)