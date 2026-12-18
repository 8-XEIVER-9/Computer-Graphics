#pragma once

#include <cstdint>
#include <vector>

#include "graphics_internal.hpp"

namespace graphics {

struct Buffer {
	VkBuffer buffer = VK_NULL_HANDLE;
	VmaAllocation allocation = VK_NULL_HANDLE;
	void* mapped = nullptr;
	VkDeviceSize size = 0;
};

Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage);
void destroyBuffer(Buffer& buffer);

void uploadToBuffer(const Buffer& buffer, const void* data, VkDeviceSize size,
                    VkDeviceSize offset = 0);

VkShaderModule loadShaderModule(const char* path);

struct PipelineDescription {
	const char* vertex_shader_path;
	const char* fragment_shader_path;

	std::vector<VkVertexInputBindingDescription> vertex_bindings;
	std::vector<VkVertexInputAttributeDescription> vertex_attributes;

	VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	VkPolygonMode polygon_mode = VK_POLYGON_MODE_FILL;
	VkCullModeFlags cull_mode = VK_CULL_MODE_BACK_BIT;
	bool depth_test = true;

	VkPipelineLayout layout = VK_NULL_HANDLE;
};

VkPipeline createGraphicsPipeline(const PipelineDescription& desc);

void loadCyrillicFont();

} // namespace graphics
