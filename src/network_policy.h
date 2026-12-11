#pragma once
#include <stddef.h>
#include <stdint.h>

// Pure worker policy. Call the mailbox only while holding the adapter's lock;
// its contents are POD so nothing managed by Arduino String crosses tasks.
struct PortalClock {
    uint32_t opened = 0, idle = 0;
    void open(uint32_t now);
    bool tick(uint32_t now, bool client);
    unsigned seconds(uint32_t now) const;
};

struct NetworkRetryAction {
    bool wifi = false, mqtt = false, reboot = false;
};
struct NetworkRetry {
    uint32_t last_wifi = 0, last_mqtt = 0;
    bool wifi_attempted = false, mqtt_attempted = false;
    NetworkRetryAction step(uint32_t now, bool wifi, bool mqtt, bool has_wifi, bool has_mqtt,
                            bool local, bool portal);
    void reset();
};

struct NetworkCommand {
    char payload[256] = {};
    size_t length = 0;
    uint32_t generation = 0;
};
struct NetworkPayload {
    char json[256] = {};
    uint32_t sequence = 0, generation = 0;
};
class NetworkMailbox {
  public:
    uint32_t generation() const;
    bool local() const;
    void set_local(bool local);
    void invalidate();
    void invalidate_commands();
    bool command(const char* text, size_t length, uint32_t generation);
    bool take_command(NetworkCommand& command);
    bool state(const char* json);
    bool take_state(NetworkPayload& payload, bool reconnect);
    void state_result(const NetworkPayload& payload, bool sent);
    bool environment(const char* json);
    bool take_environment(NetworkPayload& payload, bool reconnect);
    void environment_result(const NetworkPayload& payload, bool sent);
    bool event(const char* json);
    bool take_event(NetworkPayload& payload);
    bool event_current(const NetworkPayload& payload) const;
    void event_result(const NetworkPayload& payload, bool sent);

  private:
    uint32_t generation_ = 1, sequence_ = 0;
    bool local_ = false;
    unsigned command_head_ = 0, command_count_ = 0;
    bool state_valid_ = false, state_dirty_ = false, env_valid_ = false, env_dirty_ = false;
    bool event_pending_ = false, event_sent_ = false;
    NetworkCommand commands_[4];
    NetworkPayload state_, env_, event_;
    bool copy(NetworkPayload& out, const char* json);
};
