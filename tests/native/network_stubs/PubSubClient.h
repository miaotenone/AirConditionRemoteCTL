#pragma once
#include "WiFi.h"
#include <vector>
constexpr int MQTT_CONNECTION_LOST = -3, MQTT_CONNECTION_TIMEOUT = -4;
constexpr int MQTT_CONNECT_FAILED = -2, MQTT_DISCONNECTED = -1;
struct Published {
    std::string topic, payload;
    bool retained;
};
class PubSubClient {
  public:
    explicit PubSubClient(WiFiClient& client) : client_(client) {
        instance = this;
    }
    static inline PubSubClient* instance = nullptr;
    bool connected_value = false, connect_ok = true, publish_ok = true;
    bool short_connack = false;
    int connect_error = -2;
    unsigned connect_calls = 0, loop_calls = 0;
    std::string server;
    uint16_t port = 0;
    std::vector<Published> published;
    std::function<void(char*, byte*, unsigned)> callback;
    std::function<void()> on_connect;
    std::function<void()> on_loop;
    std::function<bool(const Published&)> allow_publish;
    void setServer(const char* host, uint16_t value) {
        server = host;
        port = value;
    }
    bool setBufferSize(unsigned) {
        return true;
    }
    void setCallback(void (*value)(char*, byte*, unsigned)) {
        callback = value;
    }
    void setSocketTimeout(unsigned) {}
    bool connect(const char*, const char* topic, uint8_t, bool retained, const char* payload) {
        ++connect_calls;
        if (on_connect) on_connect();
        client_.stopped = false;
        connected_value = connect_ok;
        if (connect_ok || !short_connack) state_ = connect_ok ? 0 : connect_error;
        client_.on_stop = [this, will = Published{topic, payload, retained}]() {
            if (connected_value) published.push_back(will); // broker LWT without MQTT DISCONNECT
            connected_value = false;
        };
        return connect_ok;
    }
    bool connect(const char* id, const char*, const char*, const char* topic, uint8_t qos,
                 bool retained, const char* payload) {
        return connect(id, topic, qos, retained, payload);
    }
    bool connected() {
        const bool up = connected_value && !client_.stopped;
        if (!up && state_ == 0) state_ = MQTT_CONNECTION_LOST;
        return up;
    }
    bool subscribe(const char*) {
        return true;
    }
    bool publish(const char* topic, const char* payload, bool retained) {
        return publish(topic, reinterpret_cast<const uint8_t*>(payload), std::strlen(payload),
                       retained);
    }
    bool publish(const char* topic, const uint8_t* payload, unsigned length, bool retained) {
        Published message{topic, std::string(reinterpret_cast<const char*>(payload), length),
                          retained};
        if (!connected() || !publish_ok || (allow_publish && !allow_publish(message))) return false;
        published.push_back(message);
        return true;
    }
    void disconnect() {
        state_ = -1;
        connected_value = false;
    }
    void expire_keepalive() {
        state_ = MQTT_CONNECTION_TIMEOUT;
        client_.stop();
    }
    bool loop() {
        ++loop_calls;
        if (on_loop) on_loop();
        return connected_value;
    }
    int state() const {
        return state_;
    }

  private:
    WiFiClient& client_;
    int state_ = -1;
};
