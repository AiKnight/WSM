#pragma once
#include <deque>
#include <string>
#include <vector>
#include <utility>
#include <set>
#include <cstdint>

namespace wsm::runtime {
inline std::string input_key_code(const std::string& events) {
    auto type = events.find("\"qcode\"");
    if (type == std::string::npos) return {};
    auto data = events.find("\"data\":\"", type);
    if (data == std::string::npos) return {};
    data += 8;
    const auto end = events.find('"', data);
    return end == std::string::npos ? std::string{} : events.substr(data, end - data);
}
inline std::string released_input_events(const std::set<std::string>& held_keys) {
    std::string out;
    for (auto button : {"left","right","middle"}) {
        if (!out.empty()) out += ',';
        out += "{\"type\":\"btn\",\"data\":{\"down\":false,\"button\":\"" + std::string(button) + "\"}}";
    }
    std::set<std::string> keys = held_keys;
    for (auto key : {"shift","shift_r","ctrl","ctrl_r","meta_l","meta_r","alt","alt_r"}) keys.insert(key);
    for (const auto& key : keys) out += ",{\"type\":\"key\",\"data\":{\"down\":false,\"key\":{\"type\":\"qcode\",\"data\":\"" + key + "\"}}}";
    return out;
}
// Pace only a burst which can overrun USB HID's 10 ms polling queue. Human
// input already spaced in time must not pay a sleep after every transition.
struct InputCadence {
    int64_t keyboard_due = 0, pointer_due = 0;
    static int interval(const std::string& events) {
        const auto key = input_key_code(events);
        if (!key.empty()) {
            // Extended PC scancodes occupy two entries in QEMU's HID queue.
            static const std::set<std::string> extended = {"ctrl_r", "alt_r", "meta_l", "meta_r",
                "insert", "delete", "home", "end", "pgup", "pgdn", "left", "right", "up", "down", "kp_divide"};
            return extended.count(key) ? 20 : 10;
        }
        return events.find("\"down\"") != std::string::npos ? 10 : 0;
    }
    int64_t wait_ms(const std::string& events, int64_t now) const {
        if (!interval(events)) return 0;
        const auto due = input_key_code(events).empty() ? pointer_due : keyboard_due;
        return due > now ? due - now : 0;
    }
    void delivered(const std::string& events, int64_t now) {
        const auto gap = interval(events);
        if (!gap) return;
        (input_key_code(events).empty() ? pointer_due : keyboard_due) = now + gap;
    }
};
// QEMU synchronizes HID state once per input-send-event command. A press and
// release in one command can collapse to no click. Coalesce only pointer moves.
inline std::vector<std::string> synchronized_input_batches(const std::deque<std::string>& events) {
    std::vector<std::string> batches;
    std::string movement;
    for (const auto& event : events) {
        if (event.empty()) continue;
        if (event[0] == 'M') { movement = event.substr(1); continue; }
        std::string batch = std::move(movement); movement.clear();
        if (!batch.empty()) batch += ',';
        batch += event[0] == 'E' ? event.substr(1) : event;
        batches.push_back(std::move(batch));
    }
    if (!movement.empty()) batches.push_back(std::move(movement));
    return batches;
}
}
