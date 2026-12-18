//

#include "application.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <vector>

#include <imgui.h>

#include "graphics.hpp"
#include "math.hpp"

namespace application {

namespace {

using graphics::internal::context;
using math::vec3;
using math::mat4;

struct Vertex {
	vec3 position;
	vec3 color;
};

struct alignas(16) Uniforms {
	mat4 model;
	mat4 view;
	mat4 projection;
};
static_assert(sizeof(Uniforms) == 192, "Uniforms must match std140 layout");

graphics::Buffer vertex_buffer;
graphics::Buffer index_buffer;
graphics::Buffer uniform_buffer;
uint32_t index_count = 0;

VkDescriptorSetLayout descriptor_set_layout = VK_NULL_HANDLE;
VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
VkPipeline pipeline = VK_NULL_HANDLE;

enum class Projection { Perspective = 0, Orthographic = 1 };

struct State {
	Projection projection = Projection::Perspective;
	float fov_degrees = 60.0f;
	float ortho_height = 3.0f;
	float near_plane = 0.1f;
	float far_plane = 100.0f;
	float camera_distance = 4.0f;

	vec3 position{0.0f, 0.0f, 0.0f};
	vec3 rotation_degrees{20.0f, 0.0f, 0.0f};
	vec3 scale{1.0f, 1.0f, 1.0f};

	bool auto_rotate = true;
	float rotate_speed = 30.0f;
} state;

Uniforms uniforms{};
double last_time = 0.0;

//
void buildIcosahedron(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices) {
	const float phi = (1.0f + std::sqrt(5.0f)) * 0.5f;

	const vec3 raw[12] = {
		{0, -1, -phi}, {0, -1, phi}, {0, 1, -phi}, {0, 1, phi},
		{-1, -phi, 0}, {-1, phi, 0}, {1, -phi, 0}, {1, phi, 0},
		{-phi, 0, -1}, {phi, 0, -1}, {-phi, 0, 1}, {phi, 0, 1},
	};

	const float radius = std::sqrt(1.0f + phi * phi);
	for (const vec3& p : raw) {
		const vec3 pos = p / radius;
		vertices.push_back({pos, pos * 0.5f + vec3{0.5f, 0.5f, 0.5f}});
	}

	const float edge = 2.0f / radius;
	auto isEdge = [&](uint32_t a, uint32_t b) {
		return std::fabs(math::length(vertices[a].position - vertices[b].position) - edge) < 1e-3f;
	};

	for (uint32_t i = 0; i < 12; ++i)
		for (uint32_t j = i + 1; j < 12; ++j)
			for (uint32_t k = j + 1; k < 12; ++k) {
				if (!isEdge(i, j) || !isEdge(j, k) || !isEdge(i, k)) continue;

				const vec3 a = vertices[i].position;
				const vec3 b = vertices[j].position;
				const vec3 c = vertices[k].position;
				const vec3 n = math::cross(b - a, c - a);
				if (math::dot(n, a + b + c) > 0.0f) {
					indices.insert(indices.end(), {i, j, k});
				} else {
					indices.insert(indices.end(), {i, k, j});
				}
			}
}

//
void computeMatrices() {
	const float aspect = float(context.swapchain_extent.width) /
	                     float(context.swapchain_extent.height);

	const vec3 rotation{math::radians(state.rotation_degrees.x),
	                    math::radians(state.rotation_degrees.y),
	                    math::radians(state.rotation_degrees.z)};
	uniforms.model = math::modelMatrix(state.position, rotation, state.scale);

	uniforms.view = math::lookAt({0.0f, 0.0f, state.camera_distance},
	                             {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

	if (state.projection == Projection::Perspective) {
		uniforms.projection = math::perspective(math::radians(state.fov_degrees), aspect,
		                                        state.near_plane, state.far_plane);
	} else {
		const float h = state.ortho_height * 0.5f;
		const float w = h * aspect;
		uniforms.projection = math::orthographic(-w, w, -h, h,
		                                         state.near_plane, state.far_plane);
	}
}

} // namespace

bool initialize() {
	graphics::loadCyrillicFont();

	std::vector<Vertex> vertices;
	std::vector<uint32_t> indices;
	buildIcosahedron(vertices, indices);
	index_count = uint32_t(indices.size());

	vertex_buffer = graphics::createBuffer(vertices.size() * sizeof(Vertex),
	                                       VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
	index_buffer = graphics::createBuffer(indices.size() * sizeof(uint32_t),
	                                      VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
	if (!vertex_buffer.buffer || !index_buffer.buffer) return false;

	graphics::uploadToBuffer(vertex_buffer, vertices.data(), vertex_buffer.size);
	graphics::uploadToBuffer(index_buffer, indices.data(), index_buffer.size);

	uniform_buffer = graphics::createBuffer(sizeof(Uniforms),
	                                        VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
	if (!uniform_buffer.buffer) return false;

	const VkDescriptorSetLayoutBinding binding = {
		.binding = 0,
		.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.descriptorCount = 1,
		.stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
	};

	const VkDescriptorSetLayoutCreateInfo set_layout_info = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = 1,
		.pBindings = &binding,
	};

	if (vkCreateDescriptorSetLayout(context.device, &set_layout_info, nullptr,
	                                &descriptor_set_layout) != VK_SUCCESS) {
		std::cerr << "Failed to create descriptor set layout\n";
		return false;
	}

	const VkDescriptorPoolSize pool_size = {
		.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.descriptorCount = 1,
	};

	const VkDescriptorPoolCreateInfo pool_info = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.maxSets = 1,
		.poolSizeCount = 1,
		.pPoolSizes = &pool_size,
	};

	if (vkCreateDescriptorPool(context.device, &pool_info, nullptr,
	                           &descriptor_pool) != VK_SUCCESS) {
		std::cerr << "Failed to create descriptor pool\n";
		return false;
	}

	const VkDescriptorSetAllocateInfo alloc_info = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = descriptor_pool,
		.descriptorSetCount = 1,
		.pSetLayouts = &descriptor_set_layout,
	};

	if (vkAllocateDescriptorSets(context.device, &alloc_info, &descriptor_set) != VK_SUCCESS) {
		std::cerr << "Failed to allocate descriptor set\n";
		return false;
	}

	const VkDescriptorBufferInfo buffer_info = {
		.buffer = uniform_buffer.buffer,
		.offset = 0,
		.range = sizeof(Uniforms),
	};

	const VkWriteDescriptorSet write = {
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.dstSet = descriptor_set,
		.dstBinding = 0,
		.dstArrayElement = 0,
		.descriptorCount = 1,
		.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.pBufferInfo = &buffer_info,
	};

	vkUpdateDescriptorSets(context.device, 1, &write, 0, nullptr);

	const VkPipelineLayoutCreateInfo layout_info = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount = 1,
		.pSetLayouts = &descriptor_set_layout,
	};

	if (vkCreatePipelineLayout(context.device, &layout_info, nullptr,
	                           &pipeline_layout) != VK_SUCCESS) {
		std::cerr << "Failed to create pipeline layout\n";
		return false;
	}

	graphics::PipelineDescription desc{
		.vertex_shader_path = "shaders/lab1.vert.spv",
		.fragment_shader_path = "shaders/lab1.frag.spv",
		.vertex_bindings = {
			{.binding = 0, .stride = sizeof(Vertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX},
		},
		.vertex_attributes = {
			{.location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,
			 .offset = offsetof(Vertex, position)},
			{.location = 1, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,
			 .offset = offsetof(Vertex, color)},
		},
		.layout = pipeline_layout,
	};

	pipeline = graphics::createGraphicsPipeline(desc);
	return pipeline != VK_NULL_HANDLE;
}

void shutdown() {
	vkQueueWaitIdle(context.graphics_queue);

	vkDestroyPipeline(context.device, pipeline, nullptr);
	vkDestroyPipelineLayout(context.device, pipeline_layout, nullptr);
	vkDestroyDescriptorPool(context.device, descriptor_pool, nullptr);
	vkDestroyDescriptorSetLayout(context.device, descriptor_set_layout, nullptr);

	graphics::destroyBuffer(uniform_buffer);
	graphics::destroyBuffer(index_buffer);
	graphics::destroyBuffer(vertex_buffer);
}

void update(double time) {
	const float dt = float(time - last_time);
	last_time = time;

	ImGui::SetNextWindowPos({10, 10}, ImGuiCond_FirstUseEver);
	ImGui::Begin("ЛР1: Икосаэдр (вариант 11)");

	ImGui::SeparatorText("Проекция");
	int projection = int(state.projection);
	ImGui::RadioButton("Перспективная", &projection, 0);
	ImGui::SameLine();
	ImGui::RadioButton("Ортографическая", &projection, 1);
	state.projection = Projection(projection);

	if (state.projection == Projection::Perspective) {
		ImGui::SliderFloat("Угол обзора (FOV)", &state.fov_degrees, 10.0f, 150.0f, "%.0f°");
	} else {
		ImGui::SliderFloat("Высота области", &state.ortho_height, 0.5f, 20.0f);
	}
	ImGui::SliderFloat("Дистанция камеры", &state.camera_distance, 1.5f, 20.0f);

	ImGui::SeparatorText("Трансформация");
	ImGui::DragFloat3("Позиция", &state.position.x, 0.01f);
	ImGui::SliderFloat3("Поворот (°)", &state.rotation_degrees.x, -180.0f, 180.0f);
	ImGui::DragFloat3("Масштаб", &state.scale.x, 0.01f, 0.05f, 10.0f);
	ImGui::Checkbox("Автоповорот вокруг Y", &state.auto_rotate);
	ImGui::SliderFloat("Скорость (°/с)", &state.rotate_speed, -180.0f, 180.0f);

	if (ImGui::Button("Сбросить")) state = State{};

	ImGui::End();

	if (state.auto_rotate) {
		state.rotation_degrees.y += state.rotate_speed * dt;
		if (state.rotation_degrees.y > 180.0f) state.rotation_degrees.y -= 360.0f;
		if (state.rotation_degrees.y < -180.0f) state.rotation_degrees.y += 360.0f;
	}

	computeMatrices();
}

void render(const graphics::internal::FrameData& fd) {
	VkCommandBuffer cmd = fd.command_buffer;
	if (cmd == VK_NULL_HANDLE) return;

	graphics::uploadToBuffer(uniform_buffer, &uniforms, sizeof(Uniforms));

	vkResetCommandBuffer(cmd, 0);

	const VkCommandBufferBeginInfo begin_info = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};
	vkBeginCommandBuffer(cmd, &begin_info);

	VkClearValue clear_values[2];
	clear_values[0].color = {{0.08f, 0.09f, 0.12f, 1.0f}};
	clear_values[1].depthStencil = {1.0f, 0};

	const VkRenderPassBeginInfo pass_info = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
		.renderPass = context.render_pass,
		.framebuffer = fd.framebuffer,
		.renderArea = {.offset = {0, 0}, .extent = context.swapchain_extent},
		.clearValueCount = 2,
		.pClearValues = clear_values,
	};
	vkCmdBeginRenderPass(cmd, &pass_info, VK_SUBPASS_CONTENTS_INLINE);

	const VkViewport viewport = {
		.x = 0.0f,
		.y = 0.0f,
		.width = float(context.swapchain_extent.width),
		.height = float(context.swapchain_extent.height),
		.minDepth = 0.0f,
		.maxDepth = 1.0f,
	};
	const VkRect2D scissor = {.offset = {0, 0}, .extent = context.swapchain_extent};
	vkCmdSetViewport(cmd, 0, 1, &viewport);
	vkCmdSetScissor(cmd, 0, 1, &scissor);

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout,
	                        0, 1, &descriptor_set, 0, nullptr);

	const VkDeviceSize offset = 0;
	vkCmdBindVertexBuffers(cmd, 0, 1, &vertex_buffer.buffer, &offset);
	vkCmdBindIndexBuffer(cmd, index_buffer.buffer, 0, VK_INDEX_TYPE_UINT32);

	vkCmdDrawIndexed(cmd, index_count, 1, 0, 0, 0);

	vkCmdEndRenderPass(cmd);
	vkEndCommandBuffer(cmd);
}

} // namespace application
