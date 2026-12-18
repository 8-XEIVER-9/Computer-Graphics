#include "shadow_map.hpp"

#include <iostream>

namespace shadows {
using graphics::internal::context;

namespace {
constexpr VkImageSubresourceRange depth_range{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
constexpr VkPipelineStageFlags depth_stages =
	VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;

VkFormat selectFormat() {
	constexpr auto required = VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT |
	                          VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT |
	                          VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT;
	for (VkFormat format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM}) {
		VkFormatProperties3 caps{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
		VkFormatProperties2 info{VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, &caps};
		vkGetPhysicalDeviceFormatProperties2(context.physical_device, format, &info);
		if ((caps.optimalTilingFeatures & required) == required) return format;
	}
	return VK_FORMAT_UNDEFINED;
}
} // namespace

bool create(Map& map) {
	map.format = selectFormat();
	if (map.format == VK_FORMAT_UNDEFINED) {
		std::cerr << "No depth format supports shadow comparison\n";
		return false;
	}
	const VkImageCreateInfo image_info{
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D,
		.format = map.format,
		.extent = {resolution, resolution, 1},
		.mipLevels = 1,
		.arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = VK_IMAGE_TILING_OPTIMAL,
		.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
	};
	const VmaAllocationCreateInfo alloc{.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
	if (vmaCreateImage(context.allocator, &image_info, &alloc, &map.depth.image,
	                   &map.depth.allocation, nullptr) != VK_SUCCESS) return false;

	const VkImageViewCreateInfo view{
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = map.depth.image,
		.viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = map.format,
		.subresourceRange = depth_range,
	};
	if (vkCreateImageView(context.device, &view, nullptr, &map.depth.view) != VK_SUCCESS) return false;

	const VkSamplerCreateInfo sampler{
		.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter = VK_FILTER_NEAREST,
		.minFilter = VK_FILTER_NEAREST,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
		.compareEnable = VK_TRUE,
		.compareOp = VK_COMPARE_OP_LESS,
		.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE,
	};
	return vkCreateSampler(context.device, &sampler, nullptr, &map.sampler) == VK_SUCCESS;
}

void beginPass(VkCommandBuffer cmd, const Map& map, float depth_bias) {
	// The entire map is cleared each frame, so its previous contents can be discarded.
	const VkImageMemoryBarrier to_depth{
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
		.srcAccessMask = VK_ACCESS_SHADER_READ_BIT,
		.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
		.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = map.depth.image,
		.subresourceRange = depth_range,
	};
	vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, depth_stages,
	                     0, 0, nullptr, 0, nullptr, 1, &to_depth);
	const VkRenderingAttachmentInfo depth{
		.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
		.imageView = map.depth.view,
		.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
		.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
		.clearValue = {.depthStencil = {1.0f, 0}},
	};
	const VkRect2D area{{0, 0}, {resolution, resolution}};
	const VkRenderingInfo rendering{
		.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
		.renderArea = area,
		.layerCount = 1,
		.pDepthAttachment = &depth,
	};
	vkCmdBeginRendering(cmd, &rendering);
	const VkViewport viewport{0, 0, float(resolution), float(resolution), 0, 1};
	vkCmdSetViewport(cmd, 0, 1, &viewport);
	vkCmdSetScissor(cmd, 0, 1, &area);
	vkCmdSetDepthBias(cmd, depth_bias, 0.0f, depth_bias);
}

void endPass(VkCommandBuffer cmd, const Map& map) {
	vkCmdEndRendering(cmd);
	const VkImageMemoryBarrier to_sampler{
		.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
		.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
		.dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
		.oldLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
		.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = map.depth.image,
		.subresourceRange = depth_range,
	};
	vkCmdPipelineBarrier(cmd, depth_stages, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
	                     0, 0, nullptr, 0, nullptr, 1, &to_sampler);
}

void destroy(Map& map) {
	vkDestroySampler(context.device, map.sampler, nullptr);
	graphics::destroyTexture(map.depth);
	map = {};
}
} // namespace shadows
