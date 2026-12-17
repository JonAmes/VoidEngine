// Phase 10.5 — Tier-2 proof of the XR presenter: mock swapchain images are
// REAL VkImages (script_slot_images) and capture_rgba8 matches the Tier-2
// contract through the full acquire->begin->render->end->release protocol,
// per eye. Rig-of-eyes law (VR rule): two presenters, two protocols,
// different per-eye sizes — identical pins per eye would be the vacuous
// version of this test.
#include <doctest/doctest.h>
#include <ve/gfx/presenter.h>

#include "gfx_test_env.h"

#include <ve/platform/xr_presenter.h>
#include <ve/xr_mock/xr_mock.h>

#include <cstdint>
#include <vector>

namespace {

// Test-local one-shot command plumbing: begin_pass/end_pass RECORD onto a
// caller-owned buffer, so the test drives its own pool (mirrors what the
// renderer will do; the presenter owns only its capture plumbing).
struct test_cmds {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer alloc(VkDevice device) {
        const VkCommandBufferAllocateInfo ai{
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .pNext = nullptr,
            .commandPool = pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        REQUIRE(vkAllocateCommandBuffers(device, &ai, &cmd) == VK_SUCCESS);
        const VkCommandBufferBeginInfo bi{
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        };
        REQUIRE(vkBeginCommandBuffer(cmd, &bi) == VK_SUCCESS);
        return cmd;
    }
    void submit_wait(VkQueue queue, VkCommandBuffer cmd) {
        vkEndCommandBuffer(cmd);
        const VkSubmitInfo si{
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .pNext = nullptr,
            .waitSemaphoreCount = 0,
            .pWaitSemaphores = nullptr,
            .pWaitDstStageMask = nullptr,
            .commandBufferCount = 1,
            .pCommandBuffers = &cmd,
            .signalSemaphoreCount = 0,
            .pSignalSemaphores = nullptr,
        };
        REQUIRE(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE) == VK_SUCCESS);
        REQUIRE(vkQueueWaitIdle(queue) == VK_SUCCESS);
    }
};

// Real swapchain-style slot images: OPTIMAL tiling, attachment + readback
// usage, device memory. Created UNDEFINED — the presenter's begin_pass owns
// the first transition (content-discard is legal: the pass writes the slot
// before any read).
VkImage make_slot_image(const ve::gfx::device& dev, std::uint32_t w, std::uint32_t h,
                        VkDeviceMemory& out_mem) {
    const VkImageCreateInfo ci{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_B8G8R8A8_UNORM,
        .extent = {w, h, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage image = VK_NULL_HANDLE;
    REQUIRE(vkCreateImage(dev.handle(), &ci, nullptr, &image) == VK_SUCCESS);
    VkMemoryRequirements reqs{};
    vkGetImageMemoryRequirements(dev.handle(), image, &reqs);
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(dev.physical(), &props);
    std::uint32_t mt = 0;
    bool found = false;
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i) {
        if ((reqs.memoryTypeBits & (1u << i)) &&
            (props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ==
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {
            mt = i;
            found = true;
            break;
        }
    }
    REQUIRE(found);
    const VkMemoryAllocateInfo alloc{
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = nullptr,
        .allocationSize = reqs.size,
        .memoryTypeIndex = mt,
    };
    REQUIRE(vkAllocateMemory(dev.handle(), &alloc, nullptr, &out_mem) == VK_SUCCESS);
    REQUIRE(vkBindImageMemory(dev.handle(), image, out_mem, 0) == VK_SUCCESS);
    return image;
}

constexpr std::size_t kSlotCount = 3;

} // namespace

TEST_CASE("xr_present_per_eye") {
    if (!gfx_test::force_lvp_icd()) {
        MESSAGE("no lavapipe ICD on this box — Tier-2 xr presenter test skipped");
        return;
    }

    auto inst = ve::gfx::instance::create("ve-tests");
    REQUIRE(inst.has_value());
    auto dev = ve::gfx::device::create(*inst);
    REQUIRE(dev.has_value());

    // Per-eye sizes DIFFER on purpose: 160x120 left, 80x64 right. A
    // presenter that mixed up eyes would capture the wrong byte count or
    // the wrong extent.
    constexpr std::uint32_t lw = 160, lh = 120, rw = 80, rh = 64;

    auto session = ve::xr_mock::create_mock_session();
    // wait_frame only runs where a real frame loop would: climb the legal
    // state ladder first (same walk as the 10.4 frame-loop test).
    using ve::platform::xr_session_state;
    REQUIRE(session->script_state(xr_session_state::synchronized).has_value());
    REQUIRE(session->script_state(xr_session_state::visible).has_value());
    REQUIRE(session->script_state(xr_session_state::focused).has_value());

    std::vector<VkDeviceMemory> left_mem(kSlotCount), right_mem(kSlotCount);
    std::vector<VkImage> left_imgs(kSlotCount), right_imgs(kSlotCount);
    for (std::size_t i = 0; i < kSlotCount; ++i) {
        left_imgs[i] = make_slot_image(*dev, lw, lh, left_mem[i]);
        right_imgs[i] = make_slot_image(*dev, rw, rh, right_mem[i]);
    }
    REQUIRE(session->script_slot_images(ve::platform::xr_view_kind::left_eye, left_imgs)
                .has_value());
    REQUIRE(session->script_slot_images(ve::platform::xr_view_kind::right_eye, right_imgs)
                .has_value());

    auto left_proto = session->create_image_protocol(ve::platform::xr_view_kind::left_eye,
                                                     lw, lh, VK_FORMAT_B8G8R8A8_UNORM);
    auto right_proto = session->create_image_protocol(
        ve::platform::xr_view_kind::right_eye, rw, rh, VK_FORMAT_B8G8R8A8_UNORM);
    REQUIRE(left_proto.has_value());
    REQUIRE(right_proto.has_value());
    // The protocol slots ARE the provisioned images (no copy, no surrogate).
    for (std::size_t i = 0; i < kSlotCount; ++i) {
        CHECK((*left_proto)->slot(i).image == left_imgs[i]);
        CHECK((*right_proto)->slot(i).image == right_imgs[i]);
    }

    auto left = ve::platform::xr_presenter::create(*dev, **left_proto);
    auto right = ve::platform::xr_presenter::create(*dev, **right_proto);
    REQUIRE(left.has_value());
    REQUIRE(right.has_value());
    CHECK(left->width() == lw);
    CHECK(right->height() == rh);

    const VkCommandPoolCreateInfo pool_ci{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .pNext = nullptr,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = dev->graphics_queue_family(),
    };
    test_cmds cmds;
    REQUIRE(vkCreateCommandPool(dev->handle(), &pool_ci, nullptr, &cmds.pool) == VK_SUCCESS);

    // Two scripted frames, full protocol each eye. Clear colors differ per
    // eye: left RED, right GREEN. clearValue is LOGICAL RGBA regardless of
    // the format's byte order, so red={1,0,0,1} lands as bytes 0,0,255,255
    // in B8G8R8A8 memory (this distinction, mis-pinned once, is exactly
    // what the capture proof catches).
    struct eye {
        ve::platform::xr_presenter* pres;
        ve::platform::xr_image_protocol* proto;
        VkClearColorValue color;
    };
    const eye eyes[2]{{&*left, &**left_proto, {1.0f, 0.0f, 0.0f, 1.0f}},
                      {&*right, &**right_proto, {0.0f, 1.0f, 0.0f, 1.0f}}};
    for (int frame = 0; frame < 2; ++frame) {
        auto ctx = session->wait_frame();
        REQUIRE(ctx.has_value());
        CHECK(ctx->frame_id == static_cast<std::uint64_t>(frame + 1));
        auto views = session->begin_frame(*ctx);
        REQUIRE(views.has_value());
        REQUIRE(views->size() == 2u);

        for (const eye& e : eyes) {
            auto got = e.pres->acquire_and_wait(0);
            REQUIRE(got.has_value());
            const std::uint32_t slot = e.pres->current_slot();

            VkCommandBuffer cmd = cmds.alloc(dev->handle());
            REQUIRE(e.pres->begin_pass(cmd));
            // The repo's real pass shape (2.12+): dynamic rendering whose
            // color attachment CLEARs on load — legal in COLOR_ATTACHMENT
            // layout (a raw vkCmdClearColorImage there is a validation
            // error, caught live by this test's layer).
            const std::uint32_t w = e.proto->slot(slot).width;
            const std::uint32_t h = e.proto->slot(slot).height;
            const VkRenderingAttachmentInfo att{
                .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
                .pNext = nullptr,
                .imageView = e.pres->color_view(),
                .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .resolveMode = VK_RESOLVE_MODE_NONE,
                .resolveImageView = VK_NULL_HANDLE,
                .resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                .clearValue = VkClearColorValue{e.color},
            };
            const VkRenderingInfo ri{
                .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
                .pNext = nullptr,
                .flags = 0,
                .renderArea = {{0, 0}, {w, h}},  // VkOffset2D + VkExtent2D (2D, not 3D)
                .layerCount = 1,
                .viewMask = 0,
                .colorAttachmentCount = 1,
                .pColorAttachments = &att,
                .pDepthAttachment = nullptr,
                .pStencilAttachment = nullptr,
            };
            vkCmdBeginRendering(cmd, &ri);
            vkCmdEndRendering(cmd);
            REQUIRE(e.pres->end_pass(cmd));
            cmds.submit_wait(dev->graphics_queue(), cmd);
            vkFreeCommandBuffers(dev->handle(), cmds.pool, 1, &cmd);

            auto shown = e.pres->present();  // release to the mock compositor
            REQUIRE(shown.has_value());
        }
        REQUIRE(session->end_frame(*ctx).has_value());
    }

    // presented(): two eyes x two frames, call-ordered, tagged with the open
    // frame's id (frames scripted from 1). Slots rotate 0 then 1 per eye —
    // the round-robin through the REAL images.
    const auto& rec = session->presented();
    REQUIRE(rec.size() == 4u);
    CHECK((rec[0].slot == 0u && rec[0].frame_id == 1u));
    CHECK((rec[1].slot == 0u && rec[1].frame_id == 1u));
    CHECK((rec[2].slot == 1u && rec[2].frame_id == 2u));
    CHECK((rec[3].slot == 1u && rec[3].frame_id == 2u));

    // Capture = what the display last showed (frame 2's slot 1, per eye).
    // Exact byte pins: clears of 0.0/1.0 UNORM8 are byte-exact (2.6's rule).
    const auto lpx = left->capture_rgba8();
    REQUIRE(lpx.size() == static_cast<std::size_t>(lw) * lh * 4u);
    CHECK(lpx[0] == 0u);
    CHECK(lpx[1] == 0u);
    CHECK(lpx[2] == 255u);
    CHECK(lpx[3] == 255u);
    const std::size_t llast = (static_cast<std::size_t>(lw) * lh - 1u) * 4u;
    CHECK(lpx[llast + 2] == 255u);  // pitch/extent sanity at the far corner

    const auto rpx = right->capture_rgba8();
    REQUIRE(rpx.size() == static_cast<std::size_t>(rw) * rh * 4u);
    CHECK(rpx[0] == 0u);
    CHECK(rpx[1] == 255u);
    CHECK(rpx[2] == 0u);
    CHECK(rpx[3] == 255u);

    // Non-vacuity: the two eyes saw different things at byte 1.
    CHECK(lpx[1] != rpx[1]);

    for (std::size_t i = 0; i < kSlotCount; ++i) {
        vkDestroyImage(dev->handle(), left_imgs[i], nullptr);
        vkFreeMemory(dev->handle(), left_mem[i], nullptr);
        vkDestroyImage(dev->handle(), right_imgs[i], nullptr);
        vkFreeMemory(dev->handle(), right_mem[i], nullptr);
    }
    vkDestroyCommandPool(dev->handle(), cmds.pool, nullptr);

    // Presenters and protocols destroyed with the device still alive
    // (scope order), and validation stayed silent for every barrier,
    // acquire-capture chain, and the per-eye protocol above.
    gfx_test::check_clean_validation(*inst);
}
