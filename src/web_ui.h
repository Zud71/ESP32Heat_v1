#pragma once
#include <ESPAsyncWebServer.h>

void web_ui_register(AsyncWebServer& srv);
bool web_ui_ready();