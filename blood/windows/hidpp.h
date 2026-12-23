// HID++, what Logitech's devices and receivers speak. Without Windows, so it is tested with made up devices.
// Requests to a sleeping device can take over a second, so this has a thread of its own.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace hidpp {
using Bytes = std::vector<uint8_t>;
constexpr size_t Short = 7, Long = 20;
constexpr int Receiver = 0xff, Root = 0, Info = 0x0003, Name = 0x0005;
// The first one a device has is used
constexpr int Batteries[] = {0x1004, 0x1000, 0x1001};

struct Got { std::string from; Bytes report; };
struct Port {
    virtual ~Port() = default;
    // To a collection that takes reports of this length
    virtual bool write(const std::string& endpoint, const Bytes& report) = 0;
    // The next report; none after so many milliseconds, or when woken. Below 0 waits for as long as it takes.
    virtual std::optional<Got> wait(int ms) = 0;
    virtual bool has(const std::string& endpoint) = 0;
    virtual long long now() = 0;
};
struct Device {
    std::string endpoint, connection, name, unit;
    int index = 0, kind = -1, feature = 0, at = 0;
    bool gauge = true, online = true;
    // As it was last sent; Blood reads it
    std::array<uint8_t, 3> battery{};
    bool known = false;
    bool same(const Device& other) const { return !unit.empty() && !other.unit.empty() ? unit == other.unit : name == other.name; }
};

class Devices {
    using Slot = std::pair<std::string, int>;
    enum class Task { Probe, Battery };
    struct Job { Task task; Slot slot; bool operator==(const Job&) const = default; };
    Port& port;
    std::function<void(const std::map<Slot, Device>&)> changed;
    std::map<std::string, std::string> connections;
    std::map<Slot, Device> devices;
    std::set<Slot> without;
    std::deque<Job> jobs;
    int sender = 0;

    void schedule(Task task, const Slot& slot) {
        // A probe reads the battery as well
        for (const Job& job : jobs) if (job.slot == slot && (job.task == task || job.task == Task::Probe)) return;
        jobs.push_back({task, slot});
    }
    std::optional<Bytes> answer(const std::string& endpoint, int ms, const std::function<int(const Bytes&)>& match) {
        const long long end = port.now() + ms;
        for (;;) {
            const long long left = end - port.now();
            if (left <= 0 || !port.has(endpoint)) return {};
            const auto got = port.wait(int(left) + 1);
            if (!got) continue;
            // 1 for the answer, and -1 for an error
            const int found = got->from == endpoint ? match(got->report) : 0;
            if (found > 0) return Bytes(got->report.begin() + 4, got->report.end());
            if (found < 0) return {};
            hear(*got);
        }
    }
    std::optional<Bytes> request(const Slot& slot, int feature, int function, Bytes params = {}) {
        // Notifications have 0
        sender = sender % 15 + 1;
        const uint8_t index = uint8_t(slot.second), call = uint8_t(function << 4 | sender), at = uint8_t(feature);
        Bytes report{0x11, index, at, call};
        report.insert(report.end(), params.begin(), params.end());
        report.resize(Long);
        if (!port.write(slot.first, report)) return {};
        return answer(slot.first, 2000, [=](const Bytes& r) {
            if (r.size() < 5 || r[1] != index) return 0;
            if (r[0] == 0x11 && r[2] == at && r[3] == call) return 1;
            return (r[2] == 0xff || (r[0] == 0x10 && r[2] == 0x8f)) && r[3] == at && r[4] == call ? -1 : 0;
        });
    }
    // Asks the receiver itself, in the older version of the protocol.
    std::optional<Bytes> ask(const std::string& endpoint, uint8_t call, uint8_t place, Bytes params = {}) {
        Bytes report{0x10, uint8_t(Receiver), call, place};
        report.insert(report.end(), params.begin(), params.end());
        report.resize(Short);
        if (!port.write(endpoint, report)) return {};
        return answer(endpoint, 1000, [=](const Bytes& r) {
            if (r.size() < Short || r[1] != Receiver) return 0;
            if (r[2] == call && r[3] == place) return 1;
            return r[2] == 0x8f && r[3] == call && r[4] == place ? -1 : 0;
        });
    }
    // Where a feature is on this device: 0 when it has none, and nothing when it doesn't answer.
    std::optional<int> find(const Slot& slot, int feature) {
        const auto reply = request(slot, Root, 0, {uint8_t(feature >> 8), uint8_t(feature)});
        return reply && !reply->empty() ? std::optional<int>((*reply)[0]) : std::nullopt;
    }
    void publish() { changed(devices); }
    bool take(Device& device, const uint8_t* data) {
        const std::array<uint8_t, 3> now{data[0], data[1], data[2]};
        if (device.known && device.online && device.battery == now) return false;
        device.battery = now;
        device.known = device.online = true;
        return true;
    }
    static int batteryCall(int feature) { return feature == 0x1004 ? 1 : 0; }

    void probe(const Slot& slot) {
        Device device;
        device.endpoint = slot.first;
        device.index = slot.second;
        device.connection = connections[slot.first];
        for (const int feature : Batteries) {
            const auto at = find(slot, feature);
            // An empty place, or asleep
            if (!at) return;
            if (*at) { device.feature = feature; device.at = *at; break; }
        }
        if (!device.at) { without.insert(slot); return; }
        if (device.feature != 0x1001)
            if (const auto can = request(slot, device.at, device.feature == 0x1000 ? 1 : 0); can && can->size() > 1)
                device.gauge = ((*can)[1] & 2) && (device.feature == 0x1004 || (*can)[0] >= 10);
        const auto old = devices.find(slot);
        if (const auto battery = request(slot, device.at, batteryCall(device.feature)); battery && battery->size() > 2) take(device, battery->data());
        else if (old != devices.end()) { device.battery = old->second.battery; device.known = old->second.known; }
        if (const auto at = find(slot, Info); at && *at)
            if (const auto info = request(slot, *at, 0); info && info->size() > 4 && std::any_of(info->begin() + 1, info->begin() + 5, [](uint8_t b) { return b; }))
                device.unit.assign(info->begin() + 1, info->begin() + 5);
        if (const auto at = find(slot, Name); at && *at) {
            const auto size = request(slot, *at, 0);
            while (size && !size->empty() && device.name.size() < (*size)[0]) {
                const auto part = request(slot, *at, 1, {uint8_t(device.name.size())});
                if (!part || part->empty()) break;
                device.name.append(part->begin(), part->begin() + long(std::min(part->size(), (*size)[0] - device.name.size())));
            }
            if (const auto kind = request(slot, *at, 2); kind && !kind->empty()) device.kind = (*kind)[0];
        }
        device.name.erase(std::remove(device.name.begin(), device.name.end(), '\0'), device.name.end());
        if (device.name.empty()) device.name = "Logitech device";
        // It may have been here in another way before
        std::erase_if(devices, [&](const auto& other) { return other.first != slot && !other.second.online && other.second.same(device); });
        devices[slot] = device;
        publish();
    }
    void hear(const Got& got) {
        const Bytes& r = got.report;
        if (r.size() < Short || (r[0] != 0x10 && r[0] != 0x11)) return;
        const Slot slot{got.from, r[1]};
        if (r[2] == 0x41 && r[1] >= 1 && r[1] <= 6) {
            // A device of a receiver came, or with this bit went
            if (r[4] & 0x40) offline([&](const Slot& other) { return other == slot; });
            else schedule(Task::Probe, slot);
            return;
        }
        // Without a sender, so not an answer that came late
        if (r[0] != 0x11 || r[2] == Root || r[2] == 0xff || r[3] & 0x0f) return;
        if (r[1] == Receiver && connections[got.from] == "receiver") return;
        const auto device = devices.find(slot);
        if (device == devices.end()) {
            // Awake now
            if (!without.count(slot)) schedule(Task::Probe, slot);
        } else if (r[2] == device->second.at && r[3] >> 4 == 0 && take(device->second, r.data() + 4)) publish();
    }
    void offline(const std::function<bool(const Slot&)>& which) {
        bool any = false;
        for (auto it = devices.begin(); it != devices.end();) {
            auto& [slot, device] = *it;
            if (!which(slot) || !device.online) { ++it; continue; }
            any = true;
            const bool elsewhere = std::any_of(devices.begin(), devices.end(), [&](const auto& other) { return other.first != slot && other.second.online && other.second.same(device); });
            if (elsewhere) { it = devices.erase(it); continue; }
            device.online = false;
            ++it;
        }
        if (any) publish();
    }

public:
    Devices(Port& p, std::function<void(const std::map<Slot, Device>&)> c) : port(p), changed(std::move(c)) {}
    void add(const std::string& endpoint, bool bluetooth) {
        const Slot self{endpoint, Receiver};
        std::erase_if(without, [&](const Slot& slot) { return slot.first == endpoint; });
        if (bluetooth) { connections[endpoint] = "bluetooth"; schedule(Task::Probe, self); return; }
        connections[endpoint] = "usb";
        // Only a device on a cable answers this for itself
        if (find(self, Name)) { schedule(Task::Probe, self); return; }
        connections[endpoint] = "receiver";
        if (const auto flags = ask(endpoint, 0x81, 0); flags && flags->size() > 2 && !((*flags)[1] & 1))
            ask(endpoint, 0x80, 0, {(*flags)[0], uint8_t((*flags)[1] | 1), (*flags)[2]});
        // Has each paired device say it is here
        if (!ask(endpoint, 0x80, 2, {2})) for (int i = 1; i <= 6; ++i) schedule(Task::Probe, {endpoint, i});
    }
    void lost(const std::string& endpoint) {
        std::erase_if(jobs, [&](const Job& job) { return job.slot.first == endpoint; });
        connections.erase(endpoint);
        offline([&](const Slot& slot) { return slot.first == endpoint; });
    }
    void refresh() { for (const auto& [slot, device] : devices) if (device.online) schedule(Task::Battery, slot); }
    bool refreshing() const { return std::any_of(jobs.begin(), jobs.end(), [](const Job& job) { return job.task == Task::Battery; }); }
    // One task, or the next report.
    void step(int ms) {
        if (jobs.empty()) { if (const auto got = port.wait(ms)) hear(*got); return; }
        const Job job = jobs.front();
        jobs.pop_front();
        if (!port.has(job.slot.first)) return;
        if (job.task == Task::Probe) { probe(job.slot); return; }
        const auto device = devices.find(job.slot);
        if (device == devices.end()) return;
        const auto battery = request(job.slot, device->second.at, batteryCall(device->second.feature));
        // Gone, maybe, while it waited
        const auto still = devices.find(job.slot);
        if (battery && battery->size() > 2 && still != devices.end() && take(still->second, battery->data())) publish();
    }
};
} // namespace hidpp
