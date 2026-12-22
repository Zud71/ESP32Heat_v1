#pragma once
#include <stdint.h>
#include <ESPAsyncWebServer.h>

void http_init();
void http_ws_poll();
uint32_t http_sessions();

// Хелперы для модулей-расширений (OTA и последующих).
bool http_auth(AsyncWebServerRequest* req, bool need_csrf);
void http_send_err(AsyncWebServerRequest* req, int code, const char* err, const char* msg);

// Реализуется в http_ota.cpp.
void http_register_ota(AsyncWebServer& srv);