#include "web_ui.h"
#include <Arduino.h>
#include <LittleFS.h>

static bool s_ready = false;

bool web_ui_ready() { return s_ready; }

static void send_file(AsyncWebServerRequest* req, const char* path, const char* type,
                      const char* cache) {
  if (!LittleFS.exists(path)) {
    req->send(404, "text/plain; charset=utf-8", "UI file missing. Run: pio run -t uploadfs");
    return;
  }
  AsyncWebServerResponse* r = req->beginResponse(LittleFS, path, type);
  r->addHeader("Cache-Control", cache);
  r->addHeader("X-Content-Type-Options", "nosniff");
  req->send(r);
}

void web_ui_register(AsyncWebServer& srv) {
  s_ready = LittleFS.begin(true);
  if (!s_ready) {
    srv.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
      req->send(503, "text/plain; charset=utf-8",
                "LittleFS mount failed. Upload UI: pio run -t uploadfs");
    });
    return;
  }

  srv.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_file(req, "/www/index.html", "text/html; charset=utf-8", "no-cache");
  });
  srv.on("/index.html", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_file(req, "/www/index.html", "text/html; charset=utf-8", "no-cache");
  });
  srv.on("/app.js", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_file(req, "/www/app.js", "application/javascript; charset=utf-8", "public, max-age=3600");
  });
  srv.on("/styles.css", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_file(req, "/www/styles.css", "text/css; charset=utf-8", "public, max-age=3600");
  });
  srv.on("/manifest.webmanifest", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_file(req, "/www/manifest.webmanifest", "application/manifest+json", "public, max-age=86400");
  });
  srv.on("/icon.svg", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_file(req, "/www/icon.svg", "image/svg+xml", "public, max-age=86400");
  });
  srv.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest* req) {
    send_file(req, "/www/icon.svg", "image/svg+xml", "public, max-age=86400");
  });
}