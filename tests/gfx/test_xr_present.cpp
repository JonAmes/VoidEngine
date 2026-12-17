// Phase 10.5 — Tier-2 proof of the XR presenter: mock swapchain images are
// REAL VkImages (script_slot_images) and capture_rgba8 matches the Tier-2
// contract through the full acquire->begin->render->end->release protocol,
// per eye. Rig-of-eyes law (VR rule): two presenters, two protocols,
// different per-eye sizes — identical pins per eye would be the vacuous
// version of this test.
#include <doctest/doctest.h>
#include <ve/core/math/mat4.h>
#include <ve/gfx/camera.h>
#include <ve/gfx/descriptor.h>
#include <ve/gfx/presenter.h>
#include <ve/gfx/shader.h>

#include "gfx_test_env.h"

#include <ve/cook/cook.h>
#include <ve/platform/xr_presenter.h>
#include <ve/xr_mock/xr_mock.h>

#include <atomic>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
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

// ---------------------------------------------------------------------------
// 10.5b helpers: the converged-stereo raster pass (same optics shape as
// 3.9's gfx_instanced_eyes, delivered through xr_presenter instead of an
// offscreen RT).
// ---------------------------------------------------------------------------

// Exaggerated ipd on purpose (mirrors 3.9): this test pins the XR DRAW PATH,
// not the optics (realistic converged frustums are pinned in 3.2). A big ipd
// makes the between-eye parallax un-hideable by pixel rounding.
constexpr float kIpd = 0.2f, kFocal = 2.0f;

std::string tmp_root(const char* name) {
    static std::atomic<int> n{0};
    auto p = std::filesystem::temp_directory_path() /
             ("ve_xrpass_" + std::string(name) + "_" + std::to_string(++n));
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p.string();
}
void write_src(const std::filesystem::path& p, const std::string& contents) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << contents;
}

// One white quad, WORLD-space baked: center (0,0,-1) — deliberately IN FRONT
// of the focal plane (z=-kFocal). A quad ON the focal plane converges to the
// same retinal position in both eyes (vacuous parallax); at z=-1 it carries
// real crossed disparity through the off-axis frustums.
const char* kQuadVert = R"GLSL(#version 450
layout(set = 0, binding = 0, std140) uniform Eye {
    mat4 mvp;  // this eye's proj*view from the camera_rig
} u;
void main() {
    vec2 q[6] = vec2[6](
        vec2(-0.1, -0.1), vec2(0.1, -0.1), vec2(0.1, 0.1),
        vec2(-0.1, -0.1), vec2(0.1, 0.1), vec2(-0.1, 0.1));
    gl_Position = u.mvp * vec4(q[gl_VertexIndex], -1.0, 1.0);
}
)GLSL";

const char* kQuadFrag = R"GLSL(#version 450
layout(location = 0) out vec4 outColor;
void main() { outColor = vec4(1.0, 1.0, 1.0, 1.0); }
)GLSL";

// Same pipeline shape as 3.9's (depth/blend off, cull none, dynamic
// viewport+scissor, dynamic-rendering color format), one viewport variant.
VkPipeline build_quad_pipeline(const ve::gfx::device& dev, VkPipelineLayout layout,
                               VkShaderModule vert, VkShaderModule frag) {
    const VkPipelineShaderStageCreateInfo stages[2]{
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .pNext = nullptr,
         .flags = 0, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vert, .pName = "main",
         .pSpecializationInfo = nullptr},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .pNext = nullptr,
         .flags = 0, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = frag, .pName = "main",
         .pSpecializationInfo = nullptr},
    };
    const VkPipelineVertexInputStateCreateInfo vi{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .vertexBindingDescriptionCount = 0, .pVertexBindingDescriptions = nullptr,
        .vertexAttributeDescriptionCount = 0, .pVertexAttributeDescriptions = nullptr,
    };
    const VkPipelineInputAssemblyStateCreateInfo ia{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .primitiveRestartEnable = VK_FALSE,
    };
    const VkPipelineViewportStateCreateInfo vp{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .viewportCount = 1, .pViewports = nullptr, // dynamic
        .scissorCount = 1, .pScissors = nullptr,               // dynamic
    };
    const VkPipelineRasterizationStateCreateInfo rs{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .depthClampEnable = VK_FALSE, .rasterizerDiscardEnable = VK_FALSE,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .depthBiasEnable = VK_FALSE,
        .depthBiasConstantFactor = 0.0f, .depthBiasClamp = 0.0f, .depthBiasSlopeFactor = 0.0f,
        .lineWidth = 1.0f,
    };
    const VkPipelineMultisampleStateCreateInfo ms{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
        .sampleShadingEnable = VK_FALSE, .minSampleShading = 1.0f, .pSampleMask = nullptr,
        .alphaToCoverageEnable = VK_FALSE, .alphaToOneEnable = VK_FALSE,
    };
    const VkPipelineDepthStencilStateCreateInfo ds{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .depthTestEnable = VK_FALSE, .depthWriteEnable = VK_FALSE,
        .depthCompareOp = VK_COMPARE_OP_ALWAYS, .depthBoundsTestEnable = VK_FALSE,
        .stencilTestEnable = VK_FALSE, .front = {}, .back = {},
        .minDepthBounds = 0.0f, .maxDepthBounds = 1.0f,
    };
    const VkPipelineColorBlendAttachmentState blend{
        .blendEnable = VK_FALSE, .srcColorBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ZERO, .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
        .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
    };
    const VkPipelineColorBlendStateCreateInfo cb{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .logicOpEnable = VK_FALSE, .logicOp = VK_LOGIC_OP_COPY,
        .attachmentCount = 1, .pAttachments = &blend, .blendConstants = {0, 0, 0, 0},
    };
    const VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dsy{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .pNext = nullptr,
        .flags = 0, .dynamicStateCount = 2, .pDynamicStates = dyn,
    };
    const VkFormat color_format = VK_FORMAT_B8G8R8A8_UNORM;  // the XR slot format
    const VkPipelineRenderingCreateInfo rendering{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .pNext = nullptr,
        .viewMask = 0, .colorAttachmentCount = 1, .pColorAttachmentFormats = &color_format,
        .depthAttachmentFormat = VK_FORMAT_UNDEFINED, .stencilAttachmentFormat = VK_FORMAT_UNDEFINED,
    };
    const VkGraphicsPipelineCreateInfo pci{
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &rendering, .flags = 0,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &vi, .pInputAssemblyState = &ia,
        .pTessellationState = nullptr, .pViewportState = &vp, .pRasterizationState = &rs,
        .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &cb,
        .pDynamicState = &dsy, .layout = layout, .renderPass = VK_NULL_HANDLE, .subpass = 0,
        .basePipelineHandle = VK_NULL_HANDLE, .basePipelineIndex = -1,
    };
    VkPipeline pipe = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(dev.handle(), VK_NULL_HANDLE, 1, &pci, nullptr, &pipe) !=
        VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return pipe;
}

// CPU reference: the quad center (world 0,0,-1) in target pixels for this
// eye's mvp, with the engine's y-down NDC convention (3.9's helper, reduced
// to the single quad — model is baked into the shader).
struct Px {
    int x, y;
};
Px expected_px(const ve::core::math::mat4f& mvp, std::uint32_t w, std::uint32_t h) {
    const ve::core::math::vec4f clip =
        mvp * ve::core::math::vec4f{0.0f, 0.0f, -1.0f, 1.0f};
    const float ndc_x = clip.x / clip.w, ndc_y = clip.y / clip.w;
    return {static_cast<int>(std::lround((ndc_x + 1.0f) * 0.5f * static_cast<float>(w))),
            static_cast<int>(std::lround((ndc_y + 1.0f) * 0.5f * static_cast<float>(h)))};
}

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

// 10.5b: the SAME converged-stereo raster pass 3.9 pinned on a desktop RT,
// delivered into BOTH per-eye XR swapchain slots through xr_presenter.
// Goldens differ per eye (real crossed parallax + different target sizes) —
// the non-vacuous rig-of-eyes frame: two presenters, two protocols, one
// logical scene.
TEST_CASE("xr_present_converged_stereo") {
    if (!gfx_test::force_lvp_icd()) {
        MESSAGE("no lavapipe ICD on this box — Tier-2 xr presenter test skipped");
        return;
    }

    // 1. Cooked quad shader pair.
    const auto src = tmp_root("src");
    write_src(std::filesystem::path(src) / "quad.vert", kQuadVert);
    write_src(std::filesystem::path(src) / "quad.frag", kQuadFrag);
    const auto out = tmp_root("out");
    REQUIRE(ve::cook::cook_incremental(src, out).ok);
    ve::cook::Unit vu, fu;
    std::string err;
    REQUIRE(ve::cook::read_unit_file(out + "/units/quad.vert.ck", vu, &err));
    REQUIRE(ve::cook::read_unit_file(out + "/units/quad.frag.ck", fu, &err));

    auto inst = ve::gfx::instance::create("ve-tests");
    REQUIRE(inst.has_value());
    auto dev = ve::gfx::device::create(*inst);
    REQUIRE(dev.has_value());
    auto vert = ve::gfx::shader_module::create(*dev, vu.payload);
    auto frag = ve::gfx::shader_module::create(*dev, fu.payload);
    REQUIRE(vert.has_value());
    REQUIRE(frag.has_value());

    auto uset_layout = ve::gfx::uniform_set_layout::create(*dev, 0, VK_SHADER_STAGE_VERTEX_BIT);
    REQUIRE(uset_layout.has_value());
    const VkDescriptorSetLayout set_layouts[1] = {uset_layout->handle()};
    const VkPipelineLayoutCreateInfo lci{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .pNext = nullptr, .flags = 0,
        .setLayoutCount = 1, .pSetLayouts = set_layouts,
        .pushConstantRangeCount = 0, .pPushConstantRanges = nullptr,
    };
    VkPipelineLayout layout = VK_NULL_HANDLE;
    REQUIRE(vkCreatePipelineLayout(dev->handle(), &lci, nullptr, &layout) == VK_SUCCESS);
    auto pool = ve::gfx::descriptor_pool::create(*dev, 0, 4);
    REQUIRE(pool.has_value());
    VkPipeline pipe = build_quad_pipeline(*dev, layout, vert->handle(), frag->handle());
    REQUIRE(pipe != VK_NULL_HANDLE);

    // 2. Mock session with ASYMMETRIC per-eye recommendations (#6 law: every
    // target size below flows from these values, never from window math).
    ve::xr_mock::mock_eye_script script{};
    script.left.kind = ve::platform::xr_view_kind::left_eye;
    script.left.recommended_width = 160;
    script.left.recommended_height = 120;
    script.right.kind = ve::platform::xr_view_kind::right_eye;
    script.right.recommended_width = 80;
    script.right.recommended_height = 64;
    auto session = ve::xr_mock::create_mock_session(script);
    using ve::platform::xr_session_state;
    REQUIRE(session->script_state(xr_session_state::synchronized).has_value());
    REQUIRE(session->script_state(xr_session_state::visible).has_value());
    REQUIRE(session->script_state(xr_session_state::focused).has_value());

    // 3. Sizing frame: views come from begin_frame; xr_target_size scales the
    // recommendations; the protocols get exactly those sizes.
    auto ctx0 = session->wait_frame();
    REQUIRE(ctx0.has_value());
    auto views0 = session->begin_frame(*ctx0);
    REQUIRE(views0.has_value());
    REQUIRE(views0->size() == 2u);
    const auto lsz = ve::platform::xr_target_size((*views0)[0]);
    const auto rsz = ve::platform::xr_target_size((*views0)[1]);
    REQUIRE((lsz.width == 160 && lsz.height == 120));
    REQUIRE((rsz.width == 80 && rsz.height == 64));
    REQUIRE(session->end_frame(*ctx0).has_value());
    const std::uint32_t lw = 160, lh = 120, rw = 80, rh = 64;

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
    auto left = ve::platform::xr_presenter::create(*dev, **left_proto);
    auto right = ve::platform::xr_presenter::create(*dev, **right_proto);
    REQUIRE(left.has_value());
    REQUIRE(right.has_value());

    // 4. The scene rig: frustums from the Phase 1 converged builder (off-axis
    // from birth — VR rule), per-eye view rects = each eye's TARGET size.
    const auto stereo = ve::gfx::converged_stereo_frustums(
        ve::core::math::deg_to_rad(60.0f), static_cast<float>(lw) / static_cast<float>(lh),
        0.1f, 100.0f, kIpd, kFocal);
    ve::gfx::camera_rig rig;
    ve::gfx::eye_def le{}, re{};
    le.rig_local.position = {-kIpd / 2.0f, 0.0f, 0.0f};
    le.frust = stereo.first;
    le.view = {0, 0, lw, lh};
    re.rig_local.position = {kIpd / 2.0f, 0.0f, 0.0f};
    re.frust = stereo.second;
    re.view = {0, 0, rw, rh};
    rig.add_eye(le);
    rig.add_eye(re);
    const auto frames = rig.compute();
    REQUIRE(frames.size() == 2);
    ve::core::math::mat4f mvp[2];
    for (int e = 0; e < 2; ++e) mvp[e] = frames[e].proj * frames[e].view;

    // Per-eye UBO (one mat4) + descriptor set; the CPU reference below reads
    // the SAME matrices, which is what makes the center pins load-bearing.
    std::array<float, 16> ubo_l{}, ubo_r{};
    for (int i = 0; i < 16; ++i) {
        ubo_l[i] = mvp[0].m[i];
        ubo_r[i] = mvp[1].m[i];
    }
    auto ub_l = ve::gfx::uniform_buffer::create(*dev, sizeof(float) * 16);
    auto ub_r = ve::gfx::uniform_buffer::create(*dev, sizeof(float) * 16);
    REQUIRE(ub_l.has_value());
    REQUIRE(ub_r.has_value());
    ub_l->write(ubo_l.data(), sizeof(float) * 16);
    ub_r->write(ubo_r.data(), sizeof(float) * 16);
    auto dset_l = pool->allocate(uset_layout->handle());
    auto dset_r = pool->allocate(uset_layout->handle());
    REQUIRE(dset_l.has_value());
    REQUIRE(dset_r.has_value());
    pool->write_uniform(*dset_l, 0, ub_l->handle(), ub_l->size());
    pool->write_uniform(*dset_r, 0, ub_r->handle(), ub_r->size());

    const VkCommandPoolCreateInfo pool_ci{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .pNext = nullptr,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = dev->graphics_queue_family(),
    };
    test_cmds cmds;
    REQUIRE(vkCreateCommandPool(dev->handle(), &pool_ci, nullptr, &cmds.pool) == VK_SUCCESS);

    // 5. Two DRAW frames (the sizing frame drew nothing). Frame loop per eye:
    // acquire -> begin_pass -> dynamic-render pass (CLEAR magenta + quad
    // draw) -> end_pass -> submit -> present (protocol release) -> end_frame.
    struct eye {
        ve::platform::xr_presenter* pres;
        VkDescriptorSet set;
        std::uint32_t w, h;
    };
    const eye eyes[2]{{&*left, *dset_l, lw, lh}, {&*right, *dset_r, rw, rh}};
    for (int frame = 0; frame < 2; ++frame) {
        auto ctx = session->wait_frame();
        REQUIRE(ctx.has_value());
        CHECK(ctx->frame_id == static_cast<std::uint64_t>(frame + 2));
        auto views = session->begin_frame(*ctx);
        REQUIRE(views.has_value());
        for (const eye& e : eyes) {
            auto got = e.pres->acquire_and_wait(0);
            REQUIRE(got.has_value());
            VkCommandBuffer cmd = cmds.alloc(dev->handle());
            REQUIRE(e.pres->begin_pass(cmd));
            // Logical RGBA clear MAGENTA {1,0,1,1}; B8G8R8A8 memory bytes are
            // then {255,0,255,255} (clearValue is logical, NOT byte order —
            // the rule this file's first case pinned).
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
                .clearValue = VkClearColorValue{1.0f, 0.0f, 1.0f, 1.0f},
            };
            const VkRenderingInfo ri{
                .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
                .pNext = nullptr,
                .flags = 0,
                .renderArea = {{0, 0}, {e.w, e.h}},
                .layerCount = 1,
                .viewMask = 0,
                .colorAttachmentCount = 1,
                .pColorAttachments = &att,
                .pDepthAttachment = nullptr,
                .pStencilAttachment = nullptr,
            };
            vkCmdBeginRendering(cmd, &ri);
            const VkViewport vpt{0.0f, 0.0f, static_cast<float>(e.w), static_cast<float>(e.h),
                                 0.0f, 1.0f};
            const VkRect2D scis{{0, 0}, {e.w, e.h}};
            vkCmdSetViewport(cmd, 0, 1, &vpt);
            vkCmdSetScissor(cmd, 0, 1, &scis);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &e.set,
                                    0, nullptr);
            vkCmdDraw(cmd, 6, 1, 0, 0);
            vkCmdEndRendering(cmd);
            REQUIRE(e.pres->end_pass(cmd));
            cmds.submit_wait(dev->graphics_queue(), cmd);
            vkFreeCommandBuffers(dev->handle(), cmds.pool, 1, &cmd);
            REQUIRE(e.pres->present().has_value());
        }
        REQUIRE(session->end_frame(*ctx).has_value());
    }

    // presented(): the sizing frame recorded NOTHING (no releases); two draw
    // frames x two eyes recorded, tagged with the DRAW frame ids (2, 3).
    const auto& rec = session->presented();
    REQUIRE(rec.size() == 4u);
    CHECK((rec[0].slot == 0u && rec[0].frame_id == 2u));
    CHECK((rec[1].slot == 0u && rec[1].frame_id == 2u));
    CHECK((rec[2].slot == 1u && rec[2].frame_id == 3u));
    CHECK((rec[3].slot == 1u && rec[3].frame_id == 3u));

    // 6. Goldens. Capture reads each presenter's LAST PRESENTED slot (frame
    // 3's). Corners are exact clear; quad center lands on the CPU reference
    // for THAT eye's mvp; and the centers sit off each eye's mid-column in
    // OPPOSITE directions — real crossed parallax, goldens differ per eye.
    const auto lpx = left->capture_rgba8();
    REQUIRE(lpx.size() == static_cast<std::size_t>(lw) * lh * 4u);
    const auto rpx = right->capture_rgba8();
    REQUIRE(rpx.size() == static_cast<std::size_t>(rw) * rh * 4u);
    const auto at = [](const std::vector<std::uint8_t>& px, std::uint32_t w, int x, int y) {
        const std::size_t o = (static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x)) * 4u;
        return std::array<std::uint8_t, 4>{px[o], px[o + 1], px[o + 2], px[o + 3]};
    };
    constexpr std::array<std::uint8_t, 4> kMagenta{255, 0, 255, 255};
    constexpr std::array<std::uint8_t, 4> kWhite{255, 255, 255, 255};
    CHECK(at(lpx, lw, 0, 0) == kMagenta);
    CHECK(at(lpx, lw, static_cast<int>(lw) - 1, static_cast<int>(lh) - 1) == kMagenta);
    CHECK(at(rpx, rw, 0, 0) == kMagenta);
    CHECK(at(rpx, rw, static_cast<int>(rw) - 1, static_cast<int>(rh) - 1) == kMagenta);

    const Px lc = expected_px(mvp[0], lw, lh);
    const Px rc = expected_px(mvp[1], rw, rh);
    CHECK_MESSAGE(at(lpx, lw, lc.x, lc.y) == kWhite,
                  "left eye quad center (" << lc.x << "," << lc.y << ") got "
                                           << int(at(lpx, lw, lc.x, lc.y)[0]) << ","
                                           << int(at(lpx, lw, lc.x, lc.y)[1]) << ","
                                           << int(at(lpx, lw, lc.x, lc.y)[2]));
    CHECK_MESSAGE(at(rpx, rw, rc.x, rc.y) == kWhite,
                  "right eye quad center (" << rc.x << "," << rc.y << ")");

    // Parallax through the converged off-axis frustums: the quad (z=-1, in
    // front of the focal plane z=-kFocal) sits off each eye's mid-column by
    // >= 2 px (exaggerated kIpd makes rounding irrelevant), in OPPOSITE
    // directions, with zero vertical disparity.
    const int l_off = lc.x - static_cast<int>(lw / 2);
    const int r_off = rc.x - static_cast<int>(rw / 2);
    CHECK(std::abs(l_off) >= 2);
    CHECK(std::abs(r_off) >= 2);
    CHECK_MESSAGE((l_off > 0) != (r_off > 0),
                  "no crossed parallax: left off " << l_off << ", right off " << r_off);
    CHECK(lc.y == static_cast<int>(lh / 2));  // eyes are y-symmetric: no disparity
    CHECK(rc.y == static_cast<int>(rh / 2));
    // Deep interior outside the quad stays exact clear (left quad half-width
    // ~10 px at 160 wide; +30 px from center is safely outside).
    CHECK(at(lpx, lw, lc.x + 30, lc.y) == kMagenta);
    CHECK(at(rpx, rw, rc.x - 15, rc.y) == kMagenta);

    for (std::size_t i = 0; i < kSlotCount; ++i) {
        vkDestroyImage(dev->handle(), left_imgs[i], nullptr);
        vkFreeMemory(dev->handle(), left_mem[i], nullptr);
        vkDestroyImage(dev->handle(), right_imgs[i], nullptr);
        vkFreeMemory(dev->handle(), right_mem[i], nullptr);
    }
    // gfx wrappers are RAII; the raw pipeline/layout need explicit destroys
    // (LeakSanitizer is part of the gate — the instanced-eyes case does the
    // same).
    vkDestroyPipeline(dev->handle(), pipe, nullptr);
    vkDestroyPipelineLayout(dev->handle(), layout, nullptr);
    vkDestroyCommandPool(dev->handle(), cmds.pool, nullptr);
    gfx_test::check_clean_validation(*inst);
}
