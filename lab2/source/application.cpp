//

#include "application.hpp"

#include <algorithm>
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
	vec3 normal;
};

struct alignas(16) Uniforms {
	mat4 model;
	mat4 view_projection;
	mat4 normal_matrix;
	float camera_position[4];
	float light_direction[4];
	float light_color[4];
	float ambient[4];
	float albedo[4];
	float specular[4];
};
static_assert(sizeof(Uniforms) == 3 * 64 + 6 * 16, "Uniforms must match std140 layout");

graphics::Buffer vertex_buffer;
graphics::Buffer uniform_buffer;
uint32_t vertex_count = 0;

VkDescriptorSetLayout descriptor_set_layout = VK_NULL_HANDLE;
VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
VkPipeline pipeline = VK_NULL_HANDLE;

struct Camera {
	vec3 position{0.0f, 0.5f, 4.0f};
	float yaw = 0.0f;
	float pitch = -7.0f;
	float fov = 60.0f;
	float speed = 3.0f;

	vec3 forward() const {
		const float y = math::radians(yaw), p = math::radians(pitch);
		return {std::cos(p) * std::sin(y), std::sin(p), -std::cos(p) * std::cos(y)};
	}
} camera;

struct Scene {
	vec3 light_direction{-0.5f, -1.0f, -0.6f};
	vec3 light_color{1.0f, 0.95f, 0.85f};
	float light_intensity = 1.2f;

	vec3 ambient_color{0.6f, 0.7f, 1.0f};
	float ambient_intensity = 0.15f;

	vec3 albedo{0.85f, 0.35f, 0.25f};
	vec3 specular_color{1.0f, 1.0f, 1.0f};
	float shininess = 32.0f;

	vec3 position{0.0f, 0.0f, 0.0f};
	vec3 rotation{0.0f, 0.0f, 0.0f};
	vec3 scale{1.0f, 1.0f, 1.0f};
	bool auto_rotate = true;
} scene;

Uniforms uniforms{};
double last_time = 0.0;

void copy4(float dst[4], vec3 v, float w) {
	dst[0] = v.x; dst[1] = v.y; dst[2] = v.z; dst[3] = w;
}

//
std::vector<Vertex> buildIcosahedron() {
	const float phi = (1.0f + std::sqrt(5.0f)) * 0.5f;
	const float r = std::sqrt(1.0f + phi * phi);
	const vec3 raw[12] = {
		{0, -1, -phi}, {0, -1, phi}, {0, 1, -phi}, {0, 1, phi},
		{-1, -phi, 0}, {-1, phi, 0}, {1, -phi, 0}, {1, phi, 0},
		{-phi, 0, -1}, {phi, 0, -1}, {-phi, 0, 1}, {phi, 0, 1},
	};
	vec3 p[12];
	for (int i = 0; i < 12; ++i) p[i] = raw[i] / r;

	const float edge = 2.0f / r;
	auto isEdge = [&](int a, int b) {
		return std::fabs(math::length(p[a] - p[b]) - edge) < 1e-3f;
	};

	std::vector<Vertex> vertices;
	for (int i = 0; i < 12; ++i)
		for (int j = i + 1; j < 12; ++j)
			for (int k = j + 1; k < 12; ++k) {
				if (!isEdge(i, j) || !isEdge(j, k) || !isEdge(i, k)) continue;

				vec3 a = p[i], b = p[j], c = p[k];
				vec3 n = math::cross(b - a, c - a);
				if (math::dot(n, a + b + c) < 0.0f) {
					std::swap(b, c);
					n = -n;
				}
				n = math::normalize(n);

				vertices.push_back({a, n});
				vertices.push_back({b, n});
				vertices.push_back({c, n});
			}
	return vertices;
}

//
void controlCamera(float dt) {
	ImGuiIO& io = ImGui::GetIO();

	if (!io.WantCaptureMouse && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
		camera.yaw += io.MouseDelta.x * 0.2f;
		camera.pitch -= io.MouseDelta.y * 0.2f;
	}
	camera.pitch = std::clamp(camera.pitch, -89.0f, 89.0f);

	if (io.WantCaptureKeyboard) return;

	const vec3 fwd = camera.forward();
	const vec3 right = math::normalize(math::cross(fwd, {0, 1, 0}));
	vec3 move{};
	if (ImGui::IsKeyDown(ImGuiKey_W)) move += fwd;
	if (ImGui::IsKeyDown(ImGuiKey_S)) move -= fwd;
	if (ImGui::IsKeyDown(ImGuiKey_D)) move += right;
	if (ImGui::IsKeyDown(ImGuiKey_A)) move -= right;
	if (ImGui::IsKeyDown(ImGuiKey_E)) move += vec3{0, 1, 0};
	if (ImGui::IsKeyDown(ImGuiKey_Q)) move -= vec3{0, 1, 0};
	camera.position += move * (camera.speed * dt);
}

void drawInterface() {
	ImGui::SetNextWindowPos({10, 10}, ImGuiCond_FirstUseEver);
	ImGui::Begin("ЛР2: Камера и освещение");

	ImGui::SeparatorText("Камера");
	ImGui::DragFloat3("Позиция камеры", &camera.position.x, 0.02f);
	ImGui::SliderFloat("Рысканье (yaw)", &camera.yaw, -180.0f, 180.0f, "%.0f°");
	ImGui::SliderFloat("Тангаж (pitch)", &camera.pitch, -89.0f, 89.0f, "%.0f°");
	ImGui::SliderFloat("Угол обзора", &camera.fov, 10.0f, 120.0f, "%.0f°");
	ImGui::SliderFloat("Скорость", &camera.speed, 0.5f, 10.0f);
	ImGui::TextDisabled("WASD/QE — движение, ПКМ + мышь — поворот");

	ImGui::SeparatorText("Направленный свет");
	ImGui::DragFloat3("Направление", &scene.light_direction.x, 0.01f, -1.0f, 1.0f);
	ImGui::ColorEdit3("Цвет света", &scene.light_color.x);
	ImGui::SliderFloat("Интенсивность", &scene.light_intensity, 0.0f, 5.0f);

	ImGui::SeparatorText("Рассеянный свет (ambient)");
	ImGui::ColorEdit3("Цвет ambient", &scene.ambient_color.x);
	ImGui::SliderFloat("Интенсивность ambient", &scene.ambient_intensity, 0.0f, 1.0f);

	ImGui::SeparatorText("Материал (Блинн-Фонг)");
	ImGui::ColorEdit3("Альбедо", &scene.albedo.x);
	ImGui::ColorEdit3("Цвет блика", &scene.specular_color.x);
	ImGui::SliderFloat("Блеск (shininess)", &scene.shininess, 1.0f, 256.0f, "%.0f",
	                   ImGuiSliderFlags_Logarithmic);

	ImGui::SeparatorText("Объект");
	ImGui::DragFloat3("Позиция", &scene.position.x, 0.01f);
	ImGui::SliderFloat3("Поворот (°)", &scene.rotation.x, -180.0f, 180.0f);
	ImGui::DragFloat3("Масштаб", &scene.scale.x, 0.01f, 0.05f, 10.0f);
	ImGui::Checkbox("Автоповорот", &scene.auto_rotate);

	ImGui::End();
}

//
void computeUniforms() {
	const float aspect = float(context.swapchain_extent.width) /
	                     float(context.swapchain_extent.height);

	const vec3 rot{math::radians(scene.rotation.x), math::radians(scene.rotation.y),
	               math::radians(scene.rotation.z)};
	const mat4 R = math::rotateEuler(rot);
	uniforms.model = math::translate(scene.position) * R * math::scale(scene.scale);

	const vec3 inv_scale{1.0f / scene.scale.x, 1.0f / scene.scale.y, 1.0f / scene.scale.z};
	uniforms.normal_matrix = R * math::scale(inv_scale);

	const mat4 view = math::lookAt(camera.position, camera.position + camera.forward(),
	                               {0.0f, 1.0f, 0.0f});
	const mat4 proj = math::perspective(math::radians(camera.fov), aspect, 0.05f, 200.0f);
	uniforms.view_projection = proj * view;

	copy4(uniforms.camera_position, camera.position, 1.0f);
	copy4(uniforms.light_direction, math::normalize(scene.light_direction), 0.0f);
	copy4(uniforms.light_color, scene.light_color, scene.light_intensity);
	copy4(uniforms.ambient, scene.ambient_color, scene.ambient_intensity);
	copy4(uniforms.albedo, scene.albedo, 1.0f);
	copy4(uniforms.specular, scene.specular_color, scene.shininess);
}

} // namespace

bool initialize() {
	graphics::loadCyrillicFont();

	const std::vector<Vertex> vertices = buildIcosahedron();
	vertex_count = uint32_t(vertices.size());
	vertex_buffer = graphics::createBuffer(vertices.size() * sizeof(Vertex),
	                                       VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
	if (!vertex_buffer.buffer) return false;
	graphics::uploadToBuffer(vertex_buffer, vertices.data(), vertex_buffer.size);

	uniform_buffer = graphics::createBuffer(sizeof(Uniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
	if (!uniform_buffer.buffer) return false;

	const VkDescriptorSetLayoutBinding binding = {
		.binding = 0,
		.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.descriptorCount = 1,
		.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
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
	if (vkCreateDescriptorPool(context.device, &pool_info, nullptr, &descriptor_pool) != VK_SUCCESS) {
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
	if (vkCreatePipelineLayout(context.device, &layout_info, nullptr, &pipeline_layout) != VK_SUCCESS) {
		std::cerr << "Failed to create pipeline layout\n";
		return false;
	}

	graphics::PipelineDescription desc{
		.vertex_shader_path = "shaders/lab2.vert.spv",
		.fragment_shader_path = "shaders/lab2.frag.spv",
		.vertex_bindings = {
			{.binding = 0, .stride = sizeof(Vertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX},
		},
		.vertex_attributes = {
			{.location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,
			 .offset = offsetof(Vertex, position)},
			{.location = 1, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,
			 .offset = offsetof(Vertex, normal)},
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
	graphics::destroyBuffer(vertex_buffer);
}

void update(double time) {
	const float dt = float(time - last_time);
	last_time = time;

	drawInterface();
	controlCamera(dt);

	if (scene.auto_rotate) {
		scene.rotation.y += 25.0f * dt;
		if (scene.rotation.y > 180.0f) scene.rotation.y -= 360.0f;
	}

	computeUniforms();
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
	clear_values[0].color = {{0.02f, 0.02f, 0.03f, 1.0f}};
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
		.x = 0.0f, .y = 0.0f,
		.width = float(context.swapchain_extent.width),
		.height = float(context.swapchain_extent.height),
		.minDepth = 0.0f, .maxDepth = 1.0f,
	};
	const VkRect2D scissor = {.offset = {0, 0}, .extent = context.swapchain_extent};
	vkCmdSetViewport(cmd, 0, 1, &viewport);
	vkCmdSetScissor(cmd, 0, 1, &scissor);

	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout,
	                        0, 1, &descriptor_set, 0, nullptr);
	const VkDeviceSize offset = 0;
	vkCmdBindVertexBuffers(cmd, 0, 1, &vertex_buffer.buffer, &offset);

	vkCmdDraw(cmd, vertex_count, 1, 0, 0);

	vkCmdEndRenderPass(cmd);
	vkEndCommandBuffer(cmd);
}

} // namespace application
