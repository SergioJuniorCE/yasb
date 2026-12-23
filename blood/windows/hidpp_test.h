// A made up receiver with a mouse, a keyboard on Bluetooth and a headset on a cable.
#pragma once
#include "hidpp.h"
#include <cstring>

namespace hidpp {
struct Pretend final : Port {
    std::deque<Got> queue;
    std::set<std::string> here{"receiver", "bluetooth", "usb"};
    long long clock = 0;
    uint8_t charge = 80;
    bool asleep = false;
    long long now() override { return clock; }
    bool has(const std::string& endpoint) override { return here.count(endpoint) > 0; }
    std::optional<Got> wait(int ms) override {
        if (queue.empty()) { clock += ms < 0 ? 1 : ms; return {}; }
        const Got got = queue.front();
        queue.pop_front();
        return got;
    }
    void say(const std::string& from, Bytes report, size_t size) { report.resize(size); queue.push_back({from, report}); }
    bool write(const std::string& to, const Bytes& r) override {
        if (!has(to)) return false;
        const uint8_t index = r[1], at = r[2], call = r[3];
        if (r[0] == 0x10) {
            if (to != "receiver" || r.size() != Short) return false;
            if (at == 0x81) say(to, {0x10, 0xff, 0x81, call, 0, 0, 0}, Short);
            if (at == 0x80) {
                say(to, {0x10, 0xff, 0x80, call}, Short);
                if (call == 2) say(to, {0x10, 1, 0x41, 4, 0x02}, Short), say(to, {0x10, 2, 0x41, 4, 0x42}, Short);
            }
            return true;
        }
        if (r.size() != Long || r[0] != 0x11) return false;
        const auto reply = [&](Bytes data) { data.insert(data.begin(), {0x11, index, at, call}); say(to, data, Long); return true; };
        if (to == "receiver" && index == 0xff) { say(to, {0x10, index, 0x8f, at, call, 1}, Short); return true; }
        if (to == "receiver" && (index != 1 || asleep)) return true;
        // Every device here has the same place for these
        const int feature = at == 0 ? r[4] << 8 | r[5] : 0, function = call >> 4;
        const int battery = to == "receiver" ? 0x1004 : to == "usb" ? 0x1001 : 0x1000;
        if (at == 0) return reply({uint8_t(feature == Info ? 2 : feature == Name ? 3 : feature == battery ? 6 : 0)});
        if (at == 2) return reply({1, 9, 9, 9, uint8_t(to == "usb" ? 7 : 1)});
        const std::string name = to == "receiver" || to == "bluetooth" ? "MX Master 3S for Business" : "G Headset";
        if (at == 3 && function == 0) return reply({uint8_t(name.size())});
        if (at == 3 && function == 1) { const std::string part = name.substr(r[4], 16); return reply(Bytes(part.begin(), part.end())); }
        if (at == 3 && function == 2) return reply({uint8_t(to == "usb" ? 8 : 3)});
        if (battery == 0x1004) return function == 0 ? reply({0, 2}) : reply({charge, 8, 0});
        if (battery == 0x1001) return reply({0x0f, 0x13, 0x80});
        return function == 1 ? reply({4, 0}) : reply({50, 20, 0});
    }
};
// The first thing that went wrong, or nothing.
inline const char* check() {
    Pretend port;
    std::vector<Device> all;
    Devices devices(port, [&](const auto& now) { all.clear(); for (const auto& [slot, device] : now) all.push_back(device); });
    const auto settle = [&] { for (int i = 0; i < 60; ++i) devices.step(10); };
    const auto on = [&](const char* connection) -> const Device* { for (const Device& d : all) if (d.connection == connection) return &d; return nullptr; };
    devices.add("receiver", false);
    settle();
    const Device* mouse = on("receiver");
    if (all.size() != 1 || !mouse) return "the receiver's mouse is found";
    if (mouse->name != "MX Master 3S for Business" || mouse->kind != 3 || mouse->index != 1 || mouse->unit.size() != 4) return "its name and kind";
    if (mouse->feature != 0x1004 || !mouse->gauge || mouse->battery[0] != 80 || !mouse->online) return "its battery";
    port.charge = 30;
    devices.refresh();
    if (!devices.refreshing()) return "a refresh begins";
    settle();
    if (devices.refreshing() || on("receiver")->battery[0] != 30) return "a refresh";
    port.say("receiver", {0x11, 1, 6, 0, 29, 2, 1}, Long);
    settle();
    if (on("receiver")->battery[0] != 29 || on("receiver")->battery[2] != 1) return "what the device tells by itself";
    port.say("receiver", {0x10, 1, 0x41, 4, 0x42}, Short);
    settle();
    if (on("receiver")->online) return "a device goes";
    port.asleep = true;
    port.say("receiver", {0x10, 1, 0x41, 4, 0x02}, Short);
    settle();
    if (on("receiver")->online || all.size() != 1) return "a sleeping device is kept";
    port.asleep = false;
    // The same mouse, now over Bluetooth
    devices.add("bluetooth", true);
    settle();
    if (all.size() != 1 || !on("bluetooth") || on("bluetooth")->gauge || on("bluetooth")->feature != 0x1000) return "a device changes its connection";
    devices.add("usb", false);
    settle();
    if (all.size() != 2 || !on("usb") || on("usb")->kind != 8 || on("usb")->feature != 0x1001 || on("usb")->name != "G Headset") return "a device on a cable";
    port.here.erase("usb");
    devices.lost("usb");
    devices.refresh();
    settle();
    if (!on("usb") || on("usb")->online || !on("bluetooth")->online) return "a cable is pulled";
    return nullptr;
}
} // namespace hidpp
