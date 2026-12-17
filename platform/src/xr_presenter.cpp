#include <ve/platform/xr_presenter.h>
#include <ve/gfx/device.h>

#include <optional>
#include <string>
#include <utility>

namespace ve::platform {

namespace {

// Mirrors gfx/src/presenter.cpp's file-local helpers on purpose: they are
// anonymous-namespace there (gfx exports no Vulkan-plumbing surface), and
// duplicating three small helpers beats widening gfx's public API for an
// internal need. WHY they exist: one-shot ops (capture) allocate, begin,
// submit, wait, free in one place — the frame path (begin_pass/end_pass)
// records onto a caller-owned buffer instead.

std::optional<std::uint32_t> find_memory_type(const ve::gfx::device& dev,
                                              std::uint32_t type_bits,
                                              VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(dev.physical(), &props);
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i) {
        if ((type_bits & (1u << i)) &&
            (props.memoryTypes[i].propertyFlags & want) == want) {
            return i;
        }
    }
    return std::nullopt;
}

VkCommandBuffer alloc_one_shot(VkDevice device, VkCommandPool pool) {
    const VkCommandBufferAllocateInfo ai{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .pNext = nullptr,
        .commandPool = pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(device, &ai, &cmd) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    const VkCommandBufferBeginInfo bi{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .pNext = nullptr,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
        .pInheritanceInfo = nullptr,
    };
    if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) {
        vkFreeCommandBuffers(device, pool, 1, &cmd);
        return VK_NULL_HANDLE;
    }
    return cmd;
}

void submit_and_wait(VkQueue queue, VkCommandBuffer cmd) {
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
    vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(queue);
}

VkImageMemoryBarrier color_barrier(VkImage image, VkImageLayout from, VkImageLayout to,
                                   VkAccessFlags src, VkAccessFlags dst) {
    return VkImageMemoryBarrier{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = src,
        .dstAccessMask = dst,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
}

} // namespace

std::expected<xr_presenter, std::string> xr_presenter::create(
    const ve::gfx::device& dev, xr_image_protocol& protocol) {
    xr_presenter p;
    p.device_ = dev.handle();
    p.queue_ = dev.graphics_queue();
    p.protocol_ = &protocol;

    const std::uint32_t count = protocol.image_count();
    if (count == 0) {
        return std::unexpected("xr_presenter::create: protocol has no slots");
    }
    const auto s0 = protocol.slot(0);
    p.width_ = s0.width;
    p.height_ = s0.height;
    p.format_ = s0.format;

    p.views_.assign(count, VK_NULL_HANDLE);
    p.layouts_.assign(count, VK_IMAGE_LAYOUT_UNDEFINED);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto slot = protocol.slot(i);
        const VkImageViewCreateInfo vi{
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .image = slot.image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = slot.format,
            .components = {},
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
        };
        if (const VkResult r = vkCreateImageView(p.device_, &vi, nullptr, &p.views_[i]);
            r != VK_SUCCESS) {
            p.teardown();
            return std::unexpected("xr_presenter::create: vkCreateImageView VkResult(" +
                                   std::to_string(static_cast<int>(r)) + ")");
        }
    }

    const VkBufferCreateInfo readback_ci{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .size = static_cast<VkDeviceSize>(p.width_) * p.height_ * 4u,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .queueFamilyIndexCount = 0,
        .pQueueFamilyIndices = nullptr,
    };
    if (vkCreateBuffer(p.device_, &readback_ci, nullptr, &p.readback_) != VK_SUCCESS) {
        p.teardown();
        return std::unexpected("xr_presenter::create: vkCreateBuffer failed");
    }
    VkMemoryRequirements reqs{};
    vkGetBufferMemoryRequirements(p.device_, p.readback_, &reqs);
    const auto mt = find_memory_type(dev, reqs.memoryTypeBits,
                                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!mt) {
        p.teardown();
        return std::unexpected("xr_presenter::create: no host-visible memory type");
    }
    const VkMemoryAllocateInfo alloc{
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = nullptr,
        .allocationSize = reqs.size,
        .memoryTypeIndex = *mt,
    };
    if (vkAllocateMemory(p.device_, &alloc, nullptr, &p.readback_memory_) != VK_SUCCESS) {
        p.teardown();
        return std::unexpected("xr_presenter::create: vkAllocateMemory failed");
    }
    if (vkBindBufferMemory(p.device_, p.readback_, p.readback_memory_, 0) != VK_SUCCESS) {
        p.teardown();
        return std::unexpected("xr_presenter::create: vkBindBufferMemory failed");
    }

    const VkCommandPoolCreateInfo pool_ci{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .pNext = nullptr,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = dev.graphics_queue_family(),
    };
    if (vkCreateCommandPool(p.device_, &pool_ci, nullptr, &p.pool_) != VK_SUCCESS) {
        p.teardown();
        return std::unexpected("xr_presenter::create: vkCreateCommandPool failed");
    }
    return p;
}

xr_presenter::~xr_presenter() { teardown(); }

xr_presenter::xr_presenter(xr_presenter&& other) noexcept { *this = std::move(other); }

xr_presenter& xr_presenter::operator=(xr_presenter&& other) noexcept {
    if (this != &other) {
        teardown();
        device_ = other.device_;
        queue_ = other.queue_;
        protocol_ = other.protocol_;
        width_ = other.width_;
        height_ = other.height_;
        format_ = other.format_;
        views_ = std::move(other.views_);
        layouts_ = std::move(other.layouts_);
        current_slot_ = other.current_slot_;
        readback_ = other.readback_;
        readback_memory_ = other.readback_memory_;
        pool_ = other.pool_;
        other.device_ = VK_NULL_HANDLE;
        other.protocol_ = nullptr;
        other.readback_ = VK_NULL_HANDLE;
        other.readback_memory_ = VK_NULL_HANDLE;
        other.pool_ = VK_NULL_HANDLE;
        other.current_slot_ = kNoSlot;
    }
    return *this;
}

void xr_presenter::teardown() {
    if (device_ == VK_NULL_HANDLE) {
        return;
    }
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyCommandPool(device_, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
    }
    if (readback_memory_ != VK_NULL_HANDLE) {
        vkFreeMemory(device_, readback_memory_, nullptr);
        readback_memory_ = VK_NULL_HANDLE;
    }
    if (readback_ != VK_NULL_HANDLE) {
        vkDestroyBuffer(device_, readback_, nullptr);
        readback_ = VK_NULL_HANDLE;
    }
    for (VkImageView v : views_) {
        if (v != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, v, nullptr);
        }
    }
    views_.clear();
    device_ = VK_NULL_HANDLE;
    queue_ = VK_NULL_HANDLE;
}

std::expected<void, std::string> xr_presenter::acquire_and_wait(std::int64_t timeout_ns) {
    auto slot = protocol_->acquire(timeout_ns);
    if (!slot) {
        return std::unexpected(slot.error());
    }
    current_slot_ = *slot;
    current_view_ = views_[*slot];
    if (auto ready = protocol_->wait_ready(timeout_ns); !ready) {
        return std::unexpected(ready.error());
    }
    return {};
}

bool xr_presenter::begin_pass(VkCommandBuffer cmd) {
    if (current_slot_ == kNoSlot) {
        return false;  // no slot held: a pass may not render anywhere
    }
    auto& from = layouts_[current_slot_];
    if (from == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        return true;
    }
    const VkAccessFlags src_access =
        from == VK_IMAGE_LAYOUT_UNDEFINED
            ? VkAccessFlags{0}
            : VkAccessFlags{VK_ACCESS_TRANSFER_READ_BIT};  // last writer was capture
    const VkImageMemoryBarrier b = color_barrier(
        protocol_->slot(current_slot_).image, from,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, src_access,
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    if (from == VK_IMAGE_LAYOUT_UNDEFINED) {
        // Content discard: valid only because a fresh slot is fully written
        // (cleared or rendered) before being read.
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr,
                             0, nullptr, 1, &b);
    } else {
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr,
                             0, nullptr, 1, &b);
    }
    from = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    return true;
}

bool xr_presenter::end_pass(VkCommandBuffer cmd) {
    if (current_slot_ == kNoSlot ||
        layouts_[current_slot_] != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
        return false;
    }
    const VkImageMemoryBarrier b = color_barrier(
        protocol_->slot(current_slot_).image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        VK_ACCESS_TRANSFER_READ_BIT);
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    layouts_[current_slot_] = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    return true;
}

std::expected<void, std::string> xr_presenter::present() {
    if (current_slot_ == kNoSlot) {
        return std::unexpected("xr_presenter::present: no slot held (acquire first)");
    }
    auto done = protocol_->release(current_slot_);
    if (!done) {
        return done;
    }
    last_shown_ = current_slot_;  // the compositor holds it now
    current_slot_ = kNoSlot;
    current_view_ = VK_NULL_HANDLE;
    return {};
}

std::vector<std::uint8_t> xr_presenter::capture_rgba8() {
    std::vector<std::uint8_t> out;
    const std::uint32_t shown = last_shown_;  // "what the display shows"
    if (shown == kNoSlot) {
        return out;
    }
    const std::size_t byte_size = static_cast<std::size_t>(width_) * height_ * 4u;
    VkCommandBuffer cmd = alloc_one_shot(device_, pool_);
    if (cmd == VK_NULL_HANDLE) {
        return out;
    }
    if (layouts_[shown] != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        // The contract path parks the slot TRANSFER_SRC at end_pass, so
        // this normally no-ops; never guess the layout, barrier from the
        // tracked one if anything else moved it.
        const VkImageMemoryBarrier b = color_barrier(
            protocol_->slot(shown).image, layouts_[shown],
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_ACCESS_TRANSFER_READ_BIT);
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        layouts_[shown] = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    }
    const VkBufferImageCopy region{
        .bufferOffset = 0,
        .bufferRowLength = 0,   // 0 = tightly packed rows (exact 4B/px)
        .bufferImageHeight = 0,
        .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageOffset = {0, 0, 0},
        .imageExtent = {width_, height_, 1},
    };
    vkCmdCopyImageToBuffer(cmd, protocol_->slot(shown).image,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_, 1, &region);
    const VkBufferMemoryBarrier to_host{
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .pNext = nullptr,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = readback_,
        .offset = 0,
        .size = VK_WHOLE_SIZE,
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                         0, nullptr, 1, &to_host, 0, nullptr);
    submit_and_wait(queue_, cmd);
    vkFreeCommandBuffers(device_, pool_, 1, &cmd);

    void* mapped = nullptr;
    if (vkMapMemory(device_, readback_memory_, 0, byte_size, 0, &mapped) != VK_SUCCESS) {
        return {};
    }
    out.assign(static_cast<std::uint8_t*>(mapped),
               static_cast<std::uint8_t*>(mapped) + byte_size);
    vkUnmapMemory(device_, readback_memory_);
    return out;
}

} // namespace ve::platform
