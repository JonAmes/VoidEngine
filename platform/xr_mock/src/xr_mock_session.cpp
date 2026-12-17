// Phase 10.2 — scripted implementation of the engine XR interface for the
// Tier-3 test tier (PLAN:130). No OpenXR anywhere in this target: the mock
// implements ve::platform::xr_session directly, and everything it "recommends"
// comes from the script or the scripted frame clock — never wall time
// (AGENTS #5 determinism).
#include <ve/xr_mock/xr_mock.h>
#include <ve/platform/xr_state_machine.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <string>
#include <vector>

namespace ve::xr_mock {
namespace {

constexpr int kSlotCount = 3;

[[noreturn]] void panic([[maybe_unused]] const char* what) {
    assert(false && what);
    std::abort();  // unreachable in debug; release-build fallback
}

} // namespace

// --- xr_mock_session -------------------------------------------------------

xr_mock_session::xr_mock_session(const mock_eye_script& script)
    : script_(script) {
    // The factory opens in 'ready' with the idle->ready event queued — the
    // first thing a real session's poll shows.
    current_state_ = ve::platform::xr_session_state::ready;
    ve::platform::xr_event ev{};
    ev.kind = ve::platform::xr_event_kind::session_state_changed;
    ev.state = ve::platform::xr_session_state::ready;
    pending_events_.push_back(ev);
    event_log_.push_back(ev);
}

ve::platform::xr_session_state xr_mock_session::state() const {
    return current_state_;
}

std::vector<ve::platform::xr_event> xr_mock_session::poll_events() {
    // Emission order (8.21 doctrine), drained fully; the log keeps the record.
    std::vector<ve::platform::xr_event> out;
    out.swap(pending_events_);
    return out;
}

std::expected<void, std::string> xr_mock_session::script_state(ve::platform::xr_session_state next) {
    // The engine state machine is the law here too: the mock must reject the
    // same jumps the real session would, or state-machine tests (10.3) prove
    // nothing about real behaviour. Rejection changes NOTHING: no state move,
    // no event — a half-applied transition would desync every later pin.
    if (!ve::platform::xr_transition_legal(current_state_, next)) {
        return std::unexpected(std::string("illegal transition ") +
                               ve::platform::xr_state_name(current_state_) + "->" +
                               ve::platform::xr_state_name(next));
    }
    current_state_ = next;
    ve::platform::xr_event ev{};
    ev.kind = ve::platform::xr_event_kind::session_state_changed;
    ev.state = next;
    pending_events_.push_back(ev);
    event_log_.push_back(ev);
    return {};
}

void xr_mock_session::script_viewport_scale(float scale) {
    viewport_scale_ = scale;  // stored raw; the COPY into views clamps
}

void xr_mock_session::script_head_move(const ve::core::math::trsd& rig_local) {
    next_head_pose_ = rig_local;
}

const std::vector<ve::platform::xr_event>& xr_mock_session::event_log() const {
    return event_log_;
}

const std::vector<mock_present_record>& xr_mock_session::presented() const {
    return presented_;
}

void xr_mock_session::record_present(std::uint32_t slot, std::uint64_t frame_id) {
    presented_.push_back({slot, frame_id});
}

std::expected<void, std::string> xr_mock_session::script_slot_images(
    ve::platform::xr_view_kind kind, const std::vector<VkImage>& images) {
    // kSlotCount is the protocol's slot count; a script must cover exactly
    // it, else a later slot(i) would mix scripted and synthetic handles in
    // one protocol — the exact confusion the Tier-2 capture test must not
    // be able to hit.
    if (images.size() != static_cast<std::size_t>(kSlotCount)) {
        return std::unexpected("script_slot_images: expected " +
                               std::to_string(kSlotCount) + " images, got " +
                               std::to_string(images.size()));
    }
    scripted_slot_images_[static_cast<std::size_t>(kind)] = images;
    return {};
}

std::expected<ve::platform::xr_frame_context, std::string>
xr_mock_session::wait_frame() {
    if (open_frame_id_ != 0) {
        return std::unexpected("wait_frame: frame " + std::to_string(open_frame_id_) +
                               " still open (end_frame first)");
    }
    ++frame_id_;
    open_frame_id_ = frame_id_;
    ve::platform::xr_frame_context ctx{};
    ctx.frame_id = frame_id_;
    // Scripted clock: frame n displays at first + (n-1)*interval. Frame ids
    // start at 1, so the first frame lands exactly on first_display_time_ns.
    ctx.predicted_display_time_ns = script_.first_display_time_ns +
                                    static_cast<std::int64_t>(frame_id_ - 1) *
                                        script_.frame_interval_ns;
    return ctx;
}

std::expected<std::vector<ve::platform::xr_view>, std::string>
xr_mock_session::begin_frame(const ve::platform::xr_frame_context& frame) {
    if (open_frame_id_ == 0) {
        return std::unexpected("begin_frame: no open frame (wait_frame first)");
    }
    if (frame.frame_id != open_frame_id_) {
        return std::unexpected("begin_frame: frame " + std::to_string(frame.frame_id) +
                               " mismatch (open is " + std::to_string(open_frame_id_) + ")");
    }
    // The view list is always {left, right} in order; per-view fov and
    // recommended size are copied from that EYE's script entry, and the
    // served head pose is the currently applied one (script_head_move only
    // lands at end_frame).
    std::vector<ve::platform::xr_view> views;
    views.reserve(2);
    for (const ve::platform::xr_view& src : {script_.left, script_.right}) {
        ve::platform::xr_view v{};
        v.kind = static_cast<ve::platform::xr_view_kind>(views.size());
        v.head_rig_local = head_pose_;
        v.fov = src.fov;
        v.recommended_width = src.recommended_width;
        v.recommended_height = src.recommended_height;
        // Viewport scale is session-scripted (runtime hint in OpenXR is per
        // view config; one value keeps the mock honest at 10.4's granularity).
        // Clamp at COPY: an out-of-range script can never reach gfx.
        v.recommended_viewport_scale = std::clamp(viewport_scale_, 0.0f, 1.0f);
        views.push_back(v);
    }
    return views;
}

std::expected<void, std::string> xr_mock_session::end_frame(
    const ve::platform::xr_frame_context& frame) {
    if (open_frame_id_ == 0) {
        return std::unexpected("end_frame: no open frame");
    }
    if (frame.frame_id != open_frame_id_) {
        return std::unexpected("end_frame: frame " + std::to_string(frame.frame_id) +
                               " mismatch (open is " + std::to_string(open_frame_id_) + ")");
    }
    open_frame_id_ = 0;
    head_pose_ = next_head_pose_;  // staged move lands for the NEXT frame
    return {};
}

// --- mock_image_protocol ----------------------------------------------------
// The per-view swapchain stand-in. Images are SYNTHETIC non-zero handles —
// encodable as (kind, slot) so a 10.5 capture test can tell which eye's
// which slot it drew into, mirroring how real swapchain images will identify
// themselves.

class mock_image_protocol : public ve::platform::xr_image_protocol {
public:
    mock_image_protocol(xr_mock_session& session, ve::platform::xr_view_kind kind,
                        std::uint32_t width, std::uint32_t height, VkFormat format)
        : session_(session), kind_(kind), width_(width), height_(height), format_(format) {
        for (int i = 0; i < kSlotCount; ++i) {
            slots_[i].image = image_handle(kind, i);
            slots_[i].format = format;
            slots_[i].width = width;
            slots_[i].height = height;
        }
        // Script overrides (10.5): Tier-2 tests pre-provision real VkImages
        // via script_slot_images; size was validated there, so consume
        // unconditionally. Unscripted kinds keep the synthetic handles.
        const auto& scripted =
            session_.scripted_slot_images_[static_cast<std::size_t>(kind_)];
        if (!scripted.empty()) {
            for (int i = 0; i < kSlotCount; ++i) {
                slots_[i].image = scripted[static_cast<std::size_t>(i)];
            }
        }
    }

    std::uint32_t image_count() const override { return kSlotCount; }

    slot_info slot(std::uint32_t i) const override {
        if (i >= slots_.size()) panic("slot index out of range");
        return slots_[i];
    }

    std::expected<std::uint32_t, std::string> acquire(std::int64_t /*timeout_ns*/) override {
        // Round-robin from the cursor, skipping outstanding slots: mirrors
        // real swapchain rotation (never re-issue the same slot twice while
        // the compositor still holds it).
        for (int step = 0; step < kSlotCount; ++step) {
            const int idx = (cursor_ + step) % kSlotCount;
            if (!outstanding_[idx]) {
                outstanding_[idx] = true;
                cursor_ = static_cast<std::uint32_t>((idx + 1) % kSlotCount);
                return static_cast<std::uint32_t>(idx);
            }
        }
        return std::unexpected("acquire: timeout (all slots outstanding)");
    }

    std::expected<void, std::string> wait_ready(std::int64_t /*timeout_ns*/) override {
        for (int i = 0; i < kSlotCount; ++i) {
            if (outstanding_[i]) return {};  // mock images are always ready
        }
        return std::unexpected("wait_ready: no slot acquired");
    }

    std::expected<void, std::string> release(std::uint32_t index) override {
        if (index >= slots_.size() || !outstanding_[index]) {
            return std::unexpected("release: slot " + std::to_string(index) +
                                   " not acquired");
        }
        outstanding_[index] = false;
        session_.record_present(index, session_.frame_id_);
        return {};
    }

private:
    static VkImage image_handle(ve::platform::xr_view_kind kind, int slot) {
        // High bit marks synthetic mock images; eye and slot are recoverable
        // from the handle alone (0x4000000000000001 = left slot 0).
        const std::uint64_t k = static_cast<std::uint64_t>(kind);
        return reinterpret_cast<VkImage>(
            (1ULL << 62) | (k << 32) | static_cast<std::uint64_t>(slot + 1));
    }

    xr_mock_session& session_;
    ve::platform::xr_view_kind kind_;
    std::uint32_t width_;
    std::uint32_t height_;
    VkFormat format_;
    std::array<slot_info, kSlotCount> slots_{};
    std::array<bool, kSlotCount> outstanding_{};
    std::uint32_t cursor_ = 0;
};

std::expected<std::unique_ptr<ve::platform::xr_image_protocol>, std::string>
xr_mock_session::create_image_protocol(ve::platform::xr_view_kind kind,
                                       std::uint32_t width, std::uint32_t height,
                                       VkFormat format) {
    if (width == 0 || height == 0) {
        return std::unexpected("create_image_protocol: zero size");
    }
    return std::make_unique<mock_image_protocol>(*this, kind, width, height, format);
}

std::unique_ptr<xr_mock_session> create_mock_session(const mock_eye_script& script) {
    return std::make_unique<xr_mock_session>(script);
}

} // namespace ve::xr_mock
