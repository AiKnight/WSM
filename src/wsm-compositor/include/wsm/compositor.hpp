#pragma once
#include "wsm/protocol.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace wsm::compositor {

struct WindowSummary {
    uint64_t window_id = 0;
    uint32_t pid = 0;
    std::string title;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    bool visible = false;
    bool focused = false;
    uint64_t frames_presented = 0;
};

struct InputCallbacks {
    std::function<void(const proto::InputKeyEvent&)> on_key;
    std::function<void(const proto::InputMouseMoveEvent&)> on_mouse_move;
    std::function<void(const proto::InputMouseButtonEvent&)> on_mouse_button;
    std::function<void(const proto::InputScrollEvent&)> on_scroll;
    std::function<void(const proto::WindowActionEvent&)> on_window_action;
    // For popup (guest-drawn) windows: a Win32 hit-test code for client point (x, y), e.g.
    // HTCAPTION for empty title bar (native drag) or HTMINBUTTON for the guest's minimize
    // button; 0 sends the point to the guest as normal input.
    std::function<int(uint64_t window_id, int x, int y)> hit_caption;
};

// Translates a Windows VK code to a macOS Carbon/CGKeyCode virtual keycode
uint32_t vk_to_mac_keycode(uint32_t vk_code) noexcept;

class RootlessCompositor {
public:
    RootlessCompositor();
    ~RootlessCompositor();

    RootlessCompositor(const RootlessCompositor&) = delete;
    RootlessCompositor& operator=(const RootlessCompositor&) = delete;

    // Initializes D3D11 + DXGI + DirectComposition on the host GPU and starts the HWND message pump thread
    bool start(InputCallbacks callbacks, std::string& err);
    void stop();

    bool is_running() const noexcept;
    std::string gpu_adapter_name() const;

    // Guest -> Host window lifecycle & frame submission
    bool create_or_update_window(const proto::WindowDescriptor& desc, const std::string& title);
    bool destroy_window(uint64_t window_id);
    // Supports full-frame or partial dirty-rect upload + DXGI Present1 damage tracking
    bool present_bgra_frame(uint64_t window_id, uint32_t width, uint32_t height,
                            uint32_t stride, const uint8_t* bgra_pixels,
                            uint32_t dirty_x = 0, uint32_t dirty_y = 0,
                            uint32_t dirty_w = 0, uint32_t dirty_h = 0);

    // Benchmarks real DirectComposition hardware frame submission latency (microseconds)
    struct PerfMetrics {
        uint64_t frames = 0;
        double avg_us = 0.0;
        double p50_us = 0.0;
        double p99_us = 0.0;
        double fps = 0.0;
    };
    PerfMetrics benchmark_present(uint32_t width, uint32_t height, uint32_t frame_count, bool dirty_rect_only);

    std::vector<WindowSummary> list_windows() const;

    // Groups the window on the taskbar with its app's shortcut (AppUserModelID) and sets its icon.
    bool set_window_identity(uint64_t window_id, const std::string& app_user_model_id,
                             const std::string& icon_path);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace wsm::compositor
