#pragma once
#include <ve/platform/xr_frame.h>
#include <ve/platform/xr_view.h>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <vector>

// Phase 10.2 — the engine-side XR session interface (AGENTS boundary 2's
// consumer seam): the frame loop (10.4) and the XR presenter (10.5) speak
// ONLY through this class. Implementations: platform/xr/ (real runtime,
// 10.7+) and platform/xr_mock/ (headless Tier-3 fixture — ctest runs
// against it with no loader, no runtime, no display).
//
// Ordering doctrines ride here: poll_events returns the queue in emission
// order (8.21 first-wins/order), and begin_frame's view list is ordered
// left-eye-first — the same semantic eye-index order camera_rig uses.
namespace ve::platform {

// The PLAN:130 ladder: idle -> ready -> synchronized -> visible -> focused.
// Transition legality and exit paths are pinned by 10.3; this enum is the
// 10.2 vocabulary. 'exiting' is the teardown state every exit path passes
// through.
enum class xr_session_state { idle, ready, synchronized, visible, focused, exiting };

enum class xr_event_kind { session_state_changed };

struct xr_event {
    xr_event_kind kind = xr_event_kind::session_state_changed;
    xr_session_state state = xr_session_state::idle;
};

class xr_session {
public:
    virtual ~xr_session() = default;

    virtual xr_session_state state() const = 0;

    // Drain pending events in emission order. Deterministic vector —
    // implementations keep an ordered queue, never an unordered container
    // (AGENTS #5).
    virtual std::vector<xr_event> poll_events() = 0;

    // Frame loop (10.4 pins the full behaviour): wait_frame blocks until the
    // next predicted frame and returns its context; begin_frame activates the
    // frame and returns this frame's recommended views; end_frame closes it.
    // A frame not ended before the next wait_frame is a caller error —
    // implementations fail loud rather than silently recovering.
    virtual std::expected<xr_frame_context, std::string> wait_frame() = 0;
    virtual std::expected<std::vector<xr_view>, std::string> begin_frame(
        const xr_frame_context& frame) = 0;
    virtual std::expected<void, std::string> end_frame(const xr_frame_context& frame) = 0;

    // One swapchain-like image protocol per view (10.5 builds the XR
    // presenter on these). Sizes come from xr_view's recommended_* (#6 law).
    virtual std::expected<std::unique_ptr<xr_image_protocol>, std::string>
        create_image_protocol(xr_view_kind kind, std::uint32_t width,
                              std::uint32_t height, VkFormat format) = 0;
};

} // namespace ve::platform
