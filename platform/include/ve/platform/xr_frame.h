#pragma once
#include <volk.h>

#include <cstdint>
#include <expected>
#include <string>

// Phase 10.2 — the frame context and the swapchain-like image protocol: the
// seam 10.5's XR presenter sits on. Deliberately no XR types: the image
// handles are plain VkImage (volk) because that is the handle type gfx
// already consumes as a render target (boundary 3: a target, not a
// backbuffer). The mock starts with SYNTHETIC non-zero handles per slot;
// 10.5 swaps in real swapchain images whose capture must match the Tier-2
// contract (xr_present_per_eye golden). Timeouts are values, not exceptions.
namespace ve::platform {

// One XR frame: monotonic frame id + the runtime clock's predicted display
// time (ns). The 10.4 frame loop schedules against this clock; determinism
// in tests comes from the mock scripting it, never from wall-clock reads
// (AGENTS #5).
struct xr_frame_context {
    std::uint64_t frame_id = 0;
    std::int64_t predicted_display_time_ns = 0;
};

// Swapchain-like protocol (PLAN:130 "swapchain acquire/release"):
// acquire -> render -> wait_ready -> release.
class xr_image_protocol {
public:
    virtual ~xr_image_protocol() = default;

    struct slot_info {
        VkImage image = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };

    virtual std::uint32_t image_count() const = 0;
    // i >= image_count() is a programming error; implementations assert.
    virtual slot_info slot(std::uint32_t i) const = 0;

    // Next writable slot index. timeout_ns <= 0 means non-blocking. A
    // timeout is an expected-error carrying a message (the 10.5 test pins
    // both the success and the timeout paths).
    virtual std::expected<std::uint32_t, std::string> acquire(std::int64_t timeout_ns) = 0;
    // Slot ready to render into (mock: immediate).
    virtual std::expected<void, std::string> wait_ready(std::int64_t timeout_ns) = 0;
    // Hand the slot back to the "compositor" (mock: recorded present).
    virtual std::expected<void, std::string> release(std::uint32_t index) = 0;
};

} // namespace ve::platform
