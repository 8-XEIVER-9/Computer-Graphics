#pragma once

#include "graphics.hpp"

namespace shadows {

constexpr uint32_t resolution = 2048;

struct Map {
	graphics::Texture depth{};
	VkFormat format = VK_FORMAT_UNDEFINED;
	VkSampler sampler = VK_NULL_HANDLE;
};

bool create(Map& map);
void destroy(Map& map);
void beginPass(VkCommandBuffer cmd, const Map& map, float depth_bias);
void endPass(VkCommandBuffer cmd, const Map& map);

} // namespace shadows
