#pragma once
#include <ve/gfx/presenter.h>
#include <ve/platform/xr_frame.h>

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace ve::gfx { class device; }

namespace ve::platform {

// Phase 10.5 — the XR presenter: gfx::presenter over ONE view's
// xr_image_protocol (PLAN:130 Tier-3/mock path; the real runtime later puts
// OpenXR swapchains behind the same interface). Boundary 2 is structural:
// this class never names an XR API — it talks only to the engine's own
// protocol interface, so the identical presenter works against xr_mock and
// against a future platform/xr/ session.
//
// One presenter per eye (rig-of-eyes, VR rule): N presenters, N protocols,
// never one "backbuffer" (AGENTS boundary 3).
//
// Frame contract (mirrors real XR): acquire_and_wait -> begin_pass ->
// render -> end_pass -> present (== protocol release) -> end_frame. The
// protocol reference is BORROWED: the owning session/protocol must outlive
// the presenter.
//
// Layout ownership is the presenter's — same law as offscreen_presenter:
// passes may never barrier their own target. The mock's "compositor" reads
// pixels back, so end_pass parks slots TRANSFER_SRC (readback-ready). The
// real runtime instead transfers image ownership via wait_image/release_image
// around a PRESENT_SRC chain — same call sites, different internals.
class xr_presenter final : public ve::gfx::presenter {
public:
    // The protocol's slots must be REAL VkImages (xr_mock's
    // script_slot_images provisions them before create_image_protocol).
    // Views for every slot are built up front — with synthetic mock handles
    // this call fails validation, by design: logic-only tests drive the
    // protocol directly and never construct a presenter.
    static std::expected<xr_presenter, std::string> create(
        const ve::gfx::device& dev, xr_image_protocol& protocol);

    ~xr_presenter() override;
    xr_presenter(const xr_presenter&) = delete;
    xr_presenter& operator=(const xr_presenter&) = delete;
    xr_presenter(xr_presenter&& other) noexcept;
    xr_presenter& operator=(xr_presenter&& other) noexcept;

    // gfx::presenter surface: the CURRENT slot (the one acquire_and_wait
    // last took). Slot sizes are uniform per protocol (create_image_protocol
    // pins one size), so these answer without touching the slot index.
    VkImageView color_view() const override { return current_view_; }
    VkFormat color_format() const override { return format_; }
    std::uint32_t width() const override { return width_; }
    std::uint32_t height() const override { return height_; }

    // Read what the "display" currently shows: the LAST PRESENTED slot
    // (the analogue of offscreen_presenter's "golden image IS the frame" —
    // capture answers with what was shown, not with an in-flight target).
    // Nothing presented yet -> empty vector; hard Vulkan failure -> empty.
    std::vector<std::uint8_t> capture_rgba8() override;

    // --- protocol steps (errors are VALUES, never exceptions) ---
    // Take the next slot and make it ready. After success current_slot()
    // names it and color_view() is usable.
    std::expected<void, std::string> acquire_and_wait(std::int64_t timeout_ns);
    // Tracked layout -> COLOR_ATTACHMENT_OPTIMAL, recorded on cmd.
    bool begin_pass(VkCommandBuffer cmd);
    // COLOR_ATTACHMENT -> TRANSFER_SRC (mock readback), recorded on cmd.
    bool end_pass(VkCommandBuffer cmd);
    // Give the current slot to the "compositor" (release). The mock records
    // a presented() entry per successful release. No slot held -> error.
    std::expected<void, std::string> present();

    static constexpr std::uint32_t kNoSlot = 0xFFFFFFFFu;
    std::uint32_t current_slot() const { return current_slot_; }

private:
    xr_presenter() = default;

    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    xr_image_protocol* protocol_ = nullptr;  // borrowed
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    std::vector<VkImageView> views_{};       // one per slot, built at create
    std::vector<VkImageLayout> layouts_{};   // per-slot tracked layout
    VkImageView current_view_ = VK_NULL_HANDLE;  // views_[current_slot_]
    std::uint32_t current_slot_ = kNoSlot;
    // The slot the compositor holds after the newest present(): capture
    // reads THIS ("what the display shows"), never an in-flight target.
    std::uint32_t last_shown_ = kNoSlot;
    VkBuffer readback_ = VK_NULL_HANDLE;     // sized w*h*4 (uniform slots)
    VkDeviceMemory readback_memory_ = VK_NULL_HANDLE;
    VkCommandPool pool_ = VK_NULL_HANDLE;

    void teardown();  // destroy everything except borrowed protocol_
};

} // namespace ve::platform
