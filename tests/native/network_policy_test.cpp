#include <cstdio>
#include <cstring>
#include "network_policy.h"
#include "wifi_policy.h"

static int failures = 0;
static void expect(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) ++failures;
}

int main() {
    PortalClock portal;
    portal.open(1000);
    expect("idle window remains open before 180s", !portal.tick(180999, false));
    expect("idle deadline closes without reboot", portal.tick(181000, false));
    portal.open(1000);
    expect("attached client refreshes idle deadline", !portal.tick(181000, true));
    expect("hard deadline wins over attached client", portal.tick(901000, true));
    portal.open(0xfffffff0U);
    expect("portal countdown wraps at 32 bits", portal.seconds(0x000003d8U) == 179);
    expect("idle expiry wraps at 32 bits", portal.tick(0x0002bf10U, false));
    expect("legacy countdown wraps on a 64-bit host",
           portal_seconds_left(0x000003d8U, 0xfffffff0U, 180) == 179);

    NetworkRetry retry;
    auto action = retry.step(100, true, false, true, true, false, false);
    expect("MQTT failure retries broker, never WiFi",
           action.mqtt && !action.wifi && !action.reboot);
    action = retry.step(5099, true, false, true, true, false, false);
    expect("broker backoff is independent", !action.mqtt && !action.wifi);
    action = retry.step(5100, true, false, true, true, false, false);
    expect("broker retries at five seconds", action.mqtt && !action.wifi);
    action = retry.step(5200, false, false, true, true, true, true);
    expect("local plus portal still retries station without reboot", action.wifi && !action.reboot);
    action = retry.step(7200000, false, false, true, true, true, false);
    expect("long offline local session never reboots", action.wifi && !action.reboot);
    action = retry.step(7300000, false, false, false, true, false, true);
    expect("unprovisioned portal never dials or reboots",
           !action.wifi && !action.mqtt && !action.reboot);

    NetworkMailbox box;
    char command[] = "{\"temp\":23}";
    box.command(command, std::strlen(command), box.generation());
    command[2] = 'X';
    NetworkCommand incoming;
    expect("incoming command is copied",
           box.take_command(incoming) && std::strcmp(incoming.payload, "{\"temp\":23}") == 0);
    box.command("first", 5, box.generation());
    box.command("second", 6, box.generation());
    expect("burst commands retain arrival order",
           box.take_command(incoming) && std::strcmp(incoming.payload, "first") == 0);
    expect("burst commands are not silently overwritten",
           box.take_command(incoming) && std::strcmp(incoming.payload, "second") == 0);
    auto old_generation = box.generation();
    box.command("old", 3, old_generation);
    box.set_local(true);
    expect("mode transition discards queued remote command", !box.take_command(incoming));
    box.set_local(false);
    expect("old callback cannot cross mode generation", !box.command("old", 3, old_generation));
    char oversized[256] = {};
    expect("oversized incoming command rejected instead of truncated",
           !box.command(oversized, sizeof(oversized), box.generation()));

    box.state("{\"temp\":22}");
    NetworkPayload payload;
    expect("latest state available on first connection", box.take_state(payload, false));
    box.state_result(payload, true);
    expect("sent state not repeated on every tick", !box.take_state(payload, false));
    expect("latest state survives reconnect",
           box.take_state(payload, true) && std::strcmp(payload.json, "{\"temp\":22}") == 0);
    box.state("{\"temp\":24}");
    box.state_result(payload, true);
    expect("old send acknowledgment cannot erase newer state",
           box.take_state(payload, false) && std::strcmp(payload.json, "{\"temp\":24}") == 0);
    box.state_result(payload, true);
    box.take_state(payload, true);
    box.state_result(payload, false);
    expect("failed reconnect publication retries latest state", box.take_state(payload, false));
    box.environment("{\"temp\":20}");
    box.take_environment(payload, false);
    box.environment_result(payload, true);
    box.take_environment(payload, true);
    box.environment_result(payload, false);
    expect("failed reconnect publication retries latest environment",
           box.take_environment(payload, false));

    expect("event enqueue is not an actual send acknowledgment",
           !box.event("{\"type\":\"failsafe_off\"}"));
    NetworkPayload event;
    expect("event delivered to worker", box.take_event(event));
    box.event_result(event, false);
    expect("failed event remains retryable", box.take_event(event));
    box.event_result(event, true);
    expect("successful worker send acknowledged once", box.event("{\"type\":\"failsafe_off\"}"));
    expect("ack is consumed without duplicating event", !box.take_event(event));
    box.event("old");
    box.take_event(event);
    box.set_local(true);
    box.set_local(false);
    box.event_result(event, true);
    expect("late event acknowledgment cannot leak across control modes", !box.event("new"));
    expect("new mode event has current payload",
           box.take_event(event) && std::strcmp(event.json, "new") == 0);

    std::printf("network_policy: %d failure(s)\n", failures);
    return failures ? 1 : 0;
}
