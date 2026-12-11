#pragma once
#include "WiFi.h"
#include <memory>
#include <map>
#include <vector>
#include <functional>
constexpr int HTTP_ANY = 0, HTTP_POST = 1;
class FakeWebServer {
  public:
    std::map<std::string, std::string> arguments;
    std::vector<std::pair<std::string, std::function<void()>>> routes;
    std::string response;
    std::string content_type;
    int response_code = 0;
    unsigned flash_responses = 0;
    void on(const char* path, std::function<void()> handler) {
        routes.push_back({path, handler});
    }
    void on(const char* path, int, std::function<void()> handler) {
        on(path, handler);
    }
    bool hasArg(const char* key) const {
        return arguments.count(key);
    }
    String arg(const char* key) const {
        auto it = arguments.find(key);
        return it == arguments.end() ? String() : String(it->second);
    }
    void send(int code, const char* type, const String& text) {
        response_code = code;
        content_type = type;
        response = text.c_str();
    }
    void send_P(int code, const char* type, const char* text) {
        ++flash_responses;
        send(code, type, text);
    }
    void sendHeader(const char*, const char*) {}
    void request(const char* path, std::map<std::string, std::string> values = {}) {
        arguments = std::move(values);
        for (auto& route : routes)
            if (route.first == path) {
                route.second();
                return;
            }
        send(404, "text/plain", "Not found");
    }
};
class WiFiManager {
  public:
    static inline WiFiManager* instance = nullptr;
    bool active = false;
    std::unique_ptr<FakeWebServer> server;
    std::function<void()> started;
    WiFiManager() {
        instance = this;
    }
    void setDebugOutput(bool) {}
    void setConfigPortalBlocking(bool) {}
    void setConfigPortalTimeout(unsigned) {}
    void setRestorePersistent(bool) {}
    void setShowPassword(bool) {}
    void setShowInfoErase(bool) {}
    void setShowInfoUpdate(bool) {}
    void setDisableConfigPortal(bool) {}
    void setWebServerCallback(std::function<void()> callback) {
        started = callback;
    }
    bool startConfigPortal(const char*, const char*) {
        active = true;
        server.reset(new FakeWebServer);
        if (started) started();
        return false;
    }
    bool stopConfigPortal() {
        active = false;
        return true;
    }
    bool getConfigPortalActive() const {
        return active;
    }
    bool process() {
        return false;
    }
};
