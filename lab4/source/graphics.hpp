#pragma once

#include <cstdint>
#include <functional>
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

Buffer createGpuBuffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage);

void immediateSubmit(const std::function<void(VkCommandBuffer)>& record);

struct Texture {
	VkImage image = VK_NULL_HANDLE;
	VmaAllocation allocation = VK_NULL_HANDLE;
	VkImageView view = VK_NULL_HANDLE;
	uint32_t width = 0;
	uint32_t height = 0;
};

bool loadTexture(const char* path, Texture& texture);
void destroyTexture(Texture& texture);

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

	VkFormat shadow_depth_format = VK_FORMAT_UNDEFINED;
	VkPipelineLayout layout = VK_NULL_HANDLE;
};

VkPipeline createGraphicsPipeline(const PipelineDescription& desc);

void loadCyrillicFont();

} // namespace graphics
