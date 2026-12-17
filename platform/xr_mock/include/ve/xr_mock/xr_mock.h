#pragma once
#include <ve/platform/xr_session.h>

#include <cstdint>
#include <expected>
#include <array>
#include <memory>
#include <vector>

// Phase 10.2 — the Tier-3 headless XR fixture (PLAN:130). Tests build
// sessions through this factory; the scripted hooks below are how tests
// drive the lifecycle the 10.3 state machine will pin. No OpenXR anywhere in
// this target: the mock IS the stand-in behind the engine interface.
namespace ve::xr_mock {

// Scripted head rig: the mock serves these as the per-frame views, plus the
// per-view recommendations the frame loop must honour (10.4).
struct mock_eye_script {
    ve::platform::xr_view left{};
    ve::platform::xr_view right{};
    // Frame clock: frame n's predicted display time =
    // first_display_time_ns + n * frame_interval_ns (scripted, never wall
    // clock — determinism, AGENTS #5).
    std::int64_t first_display_time_ns = 0;
    std::int64_t frame_interval_ns = 11'111'111;  // ~90 Hz
};

class xr_mock_session;

// One successful release(): which slot the "compositor" took, on which frame.
struct mock_present_record {
    std::uint32_t slot = 0;
    std::uint64_t frame_id = 0;
};

// create() leaves the session in 'ready' with the state-change event already
// queued (idle->ready is what a real session's first poll shows). Scripted
// lifecycle steps below let a test walk the rest of the ladder.
std::unique_ptr<xr_mock_session> create_mock_session(
    const mock_eye_script& script = {});

class xr_mock_session : public ve::platform::xr_session {
public:
    xr_mock_session() = default;
    explicit xr_mock_session(const mock_eye_script& script);

    // Scripted lifecycle: legal transitions apply immediately (state +
    // queued event, in order). Illegal ones return an error value and change
    // nothing — no state move, no event (xr_state_machine.h is the law).
    std::expected<void, std::string> script_state(ve::platform::xr_session_state next);
    // Scripts a viewport scale copied into BOTH views at begin_frame
    // (clamped to [0,1] at copy — the raw script stays in the session).
    void script_viewport_scale(float scale);
    // 10.5: replaces the synthetic slot handles of the NEXT
    // create_image_protocol(kind) with real VkImages (the Tier-2 capture
    // path needs images a gfx::device can actually read). Must be called
    // BEFORE create_image_protocol for that kind; count must equal the
    // protocol slot count (3) — a wrong count is an error value and changes
    // nothing. Kinds without a script keep synthetic handles (10.2 pins).
    std::expected<void, std::string> script_slot_images(
        ve::platform::xr_view_kind kind, const std::vector<VkImage>& images);
    // Scripted head-pose move applied to the views of the NEXT frame
    // (10.4's predicted-pose pins ride on this).
    void script_head_move(const ve::core::math::trsd& rig_local);

    // Event log introspection for tests: every event the session has ever
    // emitted, in order (including undrained ones — the log is the record;
    // poll_events() only drains the pending tail).
    const std::vector<ve::platform::xr_event>& event_log() const;

    // Presents recorded by release() successes, in order (10.5's presenter
    // tests will count these against per-eye capture).
    const std::vector<mock_present_record>& presented() const;

    // xr_session interface.
    ve::platform::xr_session_state state() const override;
    std::vector<ve::platform::xr_event> poll_events() override;
    std::expected<ve::platform::xr_frame_context, std::string> wait_frame() override;
    std::expected<std::vector<ve::platform::xr_view>, std::string> begin_frame(
        const ve::platform::xr_frame_context& frame) override;
    std::expected<void, std::string> end_frame(
        const ve::platform::xr_frame_context& frame) override;
    std::expected<std::unique_ptr<ve::platform::xr_image_protocol>, std::string>
        create_image_protocol(ve::platform::xr_view_kind kind, std::uint32_t width,
                              std::uint32_t height, VkFormat format) override;

private:
    friend class mock_image_protocol;  // records presents through the session
    void record_present(std::uint32_t slot, std::uint64_t frame_id);
    // Scripted slot images for a kind (empty = keep synthetic handles).
    // Indexed by static_cast<size_t>(kind); xr_view_kind is {left_eye,
    // right_eye} — an array because the enum is closed and ordered.
    static constexpr std::size_t kKindCount = 2;
    std::array<std::vector<VkImage>, kKindCount> scripted_slot_images_{};

    mock_eye_script script_{};
    ve::platform::xr_session_state current_state_ = ve::platform::xr_session_state::idle;
    // Ordered queues (AGENTS #5): pending is drained by poll_events, the log
    // keeps everything ever emitted.
    std::vector<ve::platform::xr_event> pending_events_{};
    std::vector<ve::platform::xr_event> event_log_{};
    // Frame clock. Frame ids start at 1, so 0 means "no frame open".
    std::uint64_t frame_id_ = 0;
    std::uint64_t open_frame_id_ = 0;
    // begin_frame serves head_pose_; script_head_move stages next_head_pose_
    // and end_frame promotes it — "takes effect on the NEXT frame" is what
    // the 10.4 predicted-pose pins rely on.
    ve::core::math::trsd head_pose_{};
    ve::core::math::trsd next_head_pose_{};
    float viewport_scale_ = 1.0f;  // raw script value; clamp happens at copy
    std::vector<mock_present_record> presented_{};
};

} // namespace ve::xr_mock
