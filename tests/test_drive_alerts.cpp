#include "drive_alerts.h"
#include <cassert>
#include <cstdio>

using namespace driveAlerts;

namespace {
Input normal() { return {true, false, true, 3, true, 65, true}; }

void expect(Policy &policy, uint32_t now, Input in, Warning warning = Warning::None, bool sound = false) {
    const auto result = policy.update(now, in);
    assert(result.warning == warning);
    assert(result.chirp == sound);
}

void storageAndStop() {
    Policy policy;
    Input in = normal();
    in.active = false;
    in.storageError = true;
    in.batteryPercent = 0;
    expect(policy, 0, in);
    expect(policy, 60000, in);

    // Only the write result of an active trip, including its final save, counts.
    in = normal();
    expect(policy, 61000, in);
    in.monitorNodes = in.batteryKnown = false;
    in.storageError = true;
    expect(policy, 61001, in, Warning::Storage, true);
    expect(policy, 61002, in, Warning::Storage);
    in.storageError = false;
    expect(policy, 62000, in);
    in.storageError = true;
    expect(policy, 90000, in, Warning::Storage);
    in.active = false;
    expect(policy, 90001, in);
    in.active = true;
    expect(policy, 90002, in, Warning::Storage, true);
    policy.reset();
    in.soundEnabled = false;
    expect(policy, 90003, in, Warning::Storage);
    in.soundEnabled = true;
    expect(policy, 120000, in, Warning::Storage);
}

void nodeGrace() {
    Policy policy;
    Input in = normal();
    in.online = 0;
    expect(policy, 0, in);
    expect(policy, 30000, in); // Never heard a peer.
    in.online = 4;
    expect(policy, 31000, in);
    in.online = 0;
    expect(policy, 38999, in); // Brief contact cannot arm the alarm.
    expect(policy, 60000, in);
    in.online = 3;
    expect(policy, 61000, in);
    expect(policy, 69000, in);
    in.online = 2;
    expect(policy, 70000, in);
    in.online = 3;
    expect(policy, 79999, in); // Brief loss recovered.
    in.online = 2;
    expect(policy, 80000, in);
    in.online = 1;              // Counts can vary while still below baseline.
    expect(policy, 89999, in);
    expect(policy, 90000, in, Warning::Nodes, true);
    in.online = 3;
    expect(policy, 91000, in, Warning::Nodes);
    expect(policy, 93999, in, Warning::Nodes);
    expect(policy, 94000, in);
    in.online = 0;
    expect(policy, 96000, in);
    expect(policy, 106000, in, Warning::Nodes); // One audible warning per trip.
    in.monitorNodes = false;
    expect(policy, 106001, in);
    in.monitorNodes = true;
    expect(policy, 106002, in);
    expect(policy, 140000, in); // Intentional disconnect forgot the old count.
}

void intentionalChanges() {
    Policy policy;
    Input in = normal();
    expect(policy, 0, in);
    expect(policy, 8000, in);
    in.online = 5;
    expect(policy, 8100, in);
    in.online = 3;
    expect(policy, 16000, in);
    expect(policy, 31000, in); // A spike never raised the baseline.
    in.online = 0;
    expect(policy, 32000, in);
    in.monitorNodes = false;
    expect(policy, 41999, in);
    in.monitorNodes = true;
    expect(policy, 60000, in);
    in.online = 6;
    expect(policy, 70000, in);
    expect(policy, 90000, in);
    in.online = 0;
    expect(policy, 90001, in);
    expect(policy, 110000, in);
}

void battery() {
    Policy policy;
    Input in = normal();
    in.batteryKnown = false;
    in.batteryPercent = 0;
    expect(policy, 0, in);
    expect(policy, 20000, in);
    in.batteryKnown = true;
    in.batteryPercent = 15;
    expect(policy, 30000, in);
    expect(policy, 39999, in);
    in.batteryPercent = 16;
    expect(policy, 40000, in);
    in.batteryPercent = 14;
    expect(policy, 41000, in);
    in.batteryKnown = false;
    expect(policy, 50000, in);
    in.batteryKnown = true;
    expect(policy, 51000, in);
    expect(policy, 60999, in);
    expect(policy, 61000, in, Warning::Battery, true);
    in.batteryPercent = 19;
    expect(policy, 62000, in, Warning::Battery);
    in.batteryPercent = 20;
    expect(policy, 63000, in);
    in.batteryPercent = 0; // A valid depleted estimate differs from unknown.
    expect(policy, 70000, in);
    expect(policy, 80000, in, Warning::Battery);
    in.batteryPercent = 255;
    expect(policy, 80001, in);
}

void prioritiesAndRollover() {
    Policy policy;
    Input in = normal();
    const uint32_t start = UINT32_MAX - 20000u;
    expect(policy, start, in);
    expect(policy, start + 8000u, in);
    in.online = 0;
    expect(policy, start + 8100u, in);
    in.batteryPercent = 10;
    expect(policy, start + 11000u, in);
    expect(policy, start + 18100u, in, Warning::Nodes, true);
    expect(policy, start + 21000u, in, Warning::Battery);
    expect(policy, start + 33099u, in, Warning::Battery);
    expect(policy, start + 33100u, in, Warning::Battery, true);
    in.storageError = true;
    expect(policy, start + 33101u, in, Warning::Storage, true);
    expect(policy, start + 33102u, in, Warning::Storage);
    in.storageError = false;
    in.batteryKnown = false;
    expect(policy, start + 60000u, in, Warning::Nodes);
    policy.reset();
    expect(policy, start + 60001u, in);
}
} // namespace

int main() {
    storageAndStop();
    nodeGrace();
    intentionalChanges();
    battery();
    prioritiesAndRollover();
    puts("Drive alert grace periods, sound limits, disarming and rollover: PASS");
}
