#include "network_policy.h"
#include "config.h"
#include <string.h>

void PortalClock::open(uint32_t now) {
    opened = idle = now;
}

bool PortalClock::tick(uint32_t now, bool client) {
    if (client) idle = now;
    return uint32_t(now - idle) >= WIFI_PORTAL_TIMEOUT_S * 1000UL ||
           uint32_t(now - opened) >= PORTAL_HARD_TIMEOUT_S * 1000UL;
}

unsigned PortalClock::seconds(uint32_t now) const {
    const uint32_t idle_ms = uint32_t(now - idle);
    const uint32_t hard_ms = uint32_t(now - opened);
    const uint32_t idle_left =
        idle_ms >= WIFI_PORTAL_TIMEOUT_S * 1000UL ? 0 : WIFI_PORTAL_TIMEOUT_S * 1000UL - idle_ms;
    const uint32_t hard_left =
        hard_ms >= PORTAL_HARD_TIMEOUT_S * 1000UL ? 0 : PORTAL_HARD_TIMEOUT_S * 1000UL - hard_ms;
    return unsigned(((idle_left < hard_left ? idle_left : hard_left) + 999) / 1000);
}

NetworkRetryAction NetworkRetry::step(uint32_t now, bool wifi, bool mqtt, bool has_wifi,
                                      bool has_mqtt, bool local, bool portal) {
    // Local control and an open AP are never reasons to reboot. WiFi association
    // and broker availability have separate retry clocks, in every mode.
    (void)local;
    (void)portal;
    NetworkRetryAction action;
    if (!wifi) {
        mqtt_attempted = false;
        if (has_wifi && (!wifi_attempted || uint32_t(now - last_wifi) >= NET_REDIAL_EVERY_MS)) {
            action.wifi = true;
            wifi_attempted = true;
            last_wifi = now;
        }
    } else {
        wifi_attempted = false;
        if (mqtt) mqtt_attempted = false;
        if (!mqtt && has_mqtt && (!mqtt_attempted || uint32_t(now - last_mqtt) >= 5000)) {
            action.mqtt = true;
            mqtt_attempted = true;
            last_mqtt = now;
        }
    }
    return action;
}

void NetworkRetry::reset() {
    wifi_attempted = mqtt_attempted = false;
}

uint32_t NetworkMailbox::generation() const {
    return generation_;
}
bool NetworkMailbox::local() const {
    return local_;
}
void NetworkMailbox::set_local(bool value) {
    if (local_ == value) return;
    local_ = value;
    invalidate();
}
void NetworkMailbox::invalidate() {
    invalidate_commands();
    event_pending_ = event_sent_ = false;
}
void NetworkMailbox::invalidate_commands() {
    ++generation_;
    command_head_ = command_count_ = 0;
}
bool NetworkMailbox::command(const char* text, size_t length, uint32_t generation) {
    if (local_ || generation != generation_ || !text || length >= sizeof(commands_[0].payload) ||
        command_count_ == 4) {
        return false;
    }
    NetworkCommand& command = commands_[(command_head_ + command_count_) % 4];
    memcpy(command.payload, text, length);
    command.payload[length] = '\0';
    command.length = length;
    command.generation = generation;
    ++command_count_;
    return true;
}
bool NetworkMailbox::take_command(NetworkCommand& out) {
    if (!command_count_) return false;
    out = commands_[command_head_];
    command_head_ = (command_head_ + 1) % 4;
    --command_count_;
    return !local_ && out.generation == generation_;
}
bool NetworkMailbox::copy(NetworkPayload& out, const char* json) {
    if (!json || strlen(json) >= sizeof(out.json)) return false;
    strcpy(out.json, json);
    out.sequence = ++sequence_;
    out.generation = generation_;
    return true;
}
bool NetworkMailbox::state(const char* json) {
    if (!copy(state_, json)) return false;
    state_valid_ = state_dirty_ = true;
    return true;
}
bool NetworkMailbox::take_state(NetworkPayload& out, bool reconnect) {
    if (!state_valid_ || (!state_dirty_ && !reconnect)) return false;
    out = state_;
    return true;
}
void NetworkMailbox::state_result(const NetworkPayload& out, bool sent) {
    if (out.sequence == state_.sequence) state_dirty_ = !sent;
}
bool NetworkMailbox::environment(const char* json) {
    if (!copy(env_, json)) return false;
    env_valid_ = env_dirty_ = true;
    return true;
}
bool NetworkMailbox::take_environment(NetworkPayload& out, bool reconnect) {
    if (!env_valid_ || (!env_dirty_ && !reconnect)) return false;
    out = env_;
    return true;
}
void NetworkMailbox::environment_result(const NetworkPayload& out, bool sent) {
    if (out.sequence == env_.sequence) env_dirty_ = !sent;
}
bool NetworkMailbox::event(const char* json) {
    if (local_) return false;
    if (event_pending_) {
        if (!event_sent_) return false;
        event_pending_ = event_sent_ = false;
        return true;
    }
    if (copy(event_, json)) event_pending_ = true;
    return false;
}
bool NetworkMailbox::take_event(NetworkPayload& out) {
    if (local_ || !event_pending_ || event_sent_) return false;
    out = event_;
    return true;
}
void NetworkMailbox::event_result(const NetworkPayload& out, bool sent) {
    if (sent && event_current(out)) event_sent_ = true;
}
bool NetworkMailbox::event_current(const NetworkPayload& out) const {
    // A brand change revokes commands. This report still belongs to the same
    // service until a full invalidation clears its slot or a new report replaces it.
    return !local_ && event_pending_ && !event_sent_ && out.generation == event_.generation &&
           out.sequence == event_.sequence;
}
