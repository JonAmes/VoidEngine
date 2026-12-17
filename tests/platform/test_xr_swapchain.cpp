// Phase 10.5 — xr_image_protocol on the mock: acquire/release rotation,
// exhaustion as ERROR VALUES (never a hang, never an exception — AGENTS #5
// determinism: the mock has no async compositor to wait on), and the
// script_slot_images hook that lets Tier-2 tests put real VkImages behind
// the slot handles.
#include <doctest/doctest.h>
#include <ve/xr_mock/xr_mock.h>

#include <cstdint>
#include <string>
#include <vector>

using ve::platform::xr_view_kind;

TEST_CASE("xr_swapchain_acquire_release") {
    auto session = ve::xr_mock::create_mock_session();
    auto proto = session->create_image_protocol(xr_view_kind::left_eye, 160, 120,
                                                VK_FORMAT_B8G8R8A8_UNORM);
    REQUIRE(proto.has_value());
    ve::platform::xr_image_protocol& p = **proto;

    CHECK(p.image_count() == 3u);
    // Unscripted kind: synthetic (kind,slot) handles — 10.2's encoding,
    // high bit set, left_eye=0, slot index +1.
    const auto s0 = p.slot(0);
    CHECK(reinterpret_cast<std::uint64_t>(s0.image) == 0x4000000000000001ULL);
    CHECK(s0.width == 160u);
    CHECK(s0.height == 120u);
    CHECK(s0.format == VK_FORMAT_B8G8R8A8_UNORM);
    CHECK(reinterpret_cast<std::uint64_t>(p.slot(2).image) == 0x4000000000000003ULL);

    // wait_ready with nothing outstanding is an error value, not a hang.
    CHECK_FALSE(p.wait_ready(0).has_value());
    CHECK(p.wait_ready(0).error().find("no slot acquired") != std::string::npos);

    // Full rotation: 0,1,2 (cursor round-robin), each waitable.
    for (std::uint32_t expect = 0; expect < 3; ++expect) {
        auto got = p.acquire(0);
        REQUIRE(got.has_value());
        CHECK(*got == expect);
        CHECK(p.wait_ready(0).has_value());
    }

    // Exhausted: timeout is an error VALUE, for both non-blocking and a
    // positive timeout (the mock never blocks — determinism).
    for (const std::int64_t t : {std::int64_t{0}, std::int64_t{1'000'000'000}}) {
        auto got = p.acquire(t);
        CHECK_FALSE(got.has_value());
        CHECK(got.error().find("all slots outstanding") != std::string::npos);
    }

    // release(1) frees exactly that slot; the next acquire may take it.
    CHECK(p.release(1).has_value());
    auto recycled = p.acquire(0);
    REQUIRE(recycled.has_value());
    CHECK(*recycled == 1u);

    // release misuse: out of range, and double-release of the same slot —
    // both "not acquired" error values.
    CHECK_FALSE(p.release(3).has_value());
    CHECK(p.release(3).error().find("not acquired") != std::string::npos);
    CHECK(p.release(2).has_value());
    CHECK_FALSE(p.release(2).has_value());
    CHECK(p.release(2).error().find("not acquired") != std::string::npos);

    // presented() records: each SUCCESSFUL release logged one entry (failed
    // releases change nothing), tagged with the frame that was current.
    // Successful releases here: release(1), release(2). The recycled
    // slot-1 acquire is still outstanding when the test ends.
    const auto& rec = session->presented();
    REQUIRE(rec.size() == 2u);
    CHECK(rec[0].slot == 1u);
    CHECK(rec[0].frame_id == 0u);  // no frame was open in this test
    CHECK(rec[1].slot == 2u);
}

TEST_CASE("xr_swapchain_script_slot_images") {
    auto session = ve::xr_mock::create_mock_session();

    // Wrong count is an error value and changes nothing.
    std::vector<VkImage> two{reinterpret_cast<VkImage>(0x10),
                             reinterpret_cast<VkImage>(0x20)};
    auto bad = session->script_slot_images(xr_view_kind::left_eye, two);
    CHECK_FALSE(bad.has_value());
    CHECK(bad.error().find("expected 3 images, got 2") != std::string::npos);

    std::vector<VkImage> three{reinterpret_cast<VkImage>(0xA1),
                               reinterpret_cast<VkImage>(0xB2),
                               reinterpret_cast<VkImage>(0xC3)};
    REQUIRE(session->script_slot_images(xr_view_kind::left_eye, three).has_value());

    auto left = session->create_image_protocol(xr_view_kind::left_eye, 64, 64,
                                               VK_FORMAT_B8G8R8A8_UNORM);
    REQUIRE(left.has_value());
    for (std::uint32_t i = 0; i < 3; ++i) {
        CHECK((*left)->slot(i).image == three[i]);  // scripted, not synthetic
    }

    // The OTHER kind is unscripted: synthetic handles untouched. Independence
    // of the per-eye scripts is what the Tier-2 per-eye capture test leans on.
    auto right = session->create_image_protocol(xr_view_kind::right_eye, 64, 64,
                                                VK_FORMAT_B8G8R8A8_UNORM);
    REQUIRE(right.has_value());
    // right_eye=1: (1<<62)|(1<<32)|(0+1)
    CHECK(reinterpret_cast<std::uint64_t>((*right)->slot(0).image) == 0x4000000100000001ULL);
}
