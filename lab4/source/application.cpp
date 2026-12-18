#include "application.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include <imgui.h>

#include "graphics.hpp"
#include "shadow_map.hpp"
#include "math.hpp"

namespace application {

namespace {

using graphics::internal::context;
using math::vec3;
using math::mat4;

constexpr uint32_t max_models = 64;

struct Vertex {
	vec3 position;
	vec3 normal;
	float uv[2];
};

struct alignas(16) SceneUniforms {
	mat4 view_projection;
	mat4 light_view_projection;
	float camera_position[4];
	float light_direction[4];
	float light_color[4];
	float ambient[4];
};

struct alignas(16) ModelUniforms {
	mat4 model;
	mat4 normal_matrix;
	float specular[4];
	float uv_transform[4];
};
static_assert(sizeof(ModelUniforms) == 160, "ModelUniforms must match std140 layout");

struct PushConstants {
	uint32_t effect;
	float time;
};

struct Mesh {
	uint32_t first_index;
	uint32_t index_count;
	int32_t vertex_offset;
};

enum MeshId { MeshIcosahedron = 0, MeshPlane = 1 };

const char* const texture_files[] = {
	"textures/marble.png",
	"textures/bricks.png",
	"textures/wood.png",
	"textures/checker.png",
};
const char* const texture_names[] = {"Мрамор", "Кирпич", "Дерево", "Шахматка"};
constexpr uint32_t texture_count = sizeof(texture_files) / sizeof(texture_files[0]);

struct Model {
	std::string name;
	MeshId mesh = MeshIcosahedron;
	int texture = 0;
	vec3 position{};
	vec3 rotation{};
	vec3 scale{1.0f, 1.0f, 1.0f};
	float spin_speed = 0.0f;
	float uv_scale = 1.0f;
	vec3 specular_color{0.5f, 0.5f, 0.5f};
	float shininess = 32.0f;
	bool fancy_sampling = false;
};

graphics::Buffer vertex_buffer;
graphics::Buffer index_buffer;
graphics::Buffer scene_buffer;
graphics::Buffer models_buffer;
VkDeviceSize model_stride = 0;

graphics::Texture textures[texture_count];
VkSampler sampler = VK_NULL_HANDLE;

VkDescriptorSetLayout scene_set_layout = VK_NULL_HANDLE;
VkDescriptorSetLayout material_set_layout = VK_NULL_HANDLE;
VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
VkDescriptorSet scene_set = VK_NULL_HANDLE;
VkDescriptorSet material_sets[texture_count] = {};
VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
VkPipeline pipeline = VK_NULL_HANDLE;
VkPipeline shadow_pipeline = VK_NULL_HANDLE;
shadows::Map shadow_map;
float shadow_width = 18.0f;
float depth_bias = 1.5f;

Mesh meshes[2];

struct Camera {
	vec3 position{0.0f, 3.4f, 8.0f};
	float yaw = 0.0f, pitch = -23.0f, fov = 60.0f, speed = 3.0f;
	vec3 forward() const {
		const float y = math::radians(yaw), p = math::radians(pitch);
		return {std::cos(p) * std::sin(y), std::sin(p), -std::cos(p) * std::cos(y)};
	}
} camera;

struct Light {
	vec3 direction{-0.8f, -1.0f, 0.6f};
	vec3 color{1.0f, 0.97f, 0.9f};
	float intensity = 1.3f;
	vec3 ambient_color{0.7f, 0.8f, 1.0f};
	float ambient_intensity = 0.25f;
} light;

std::vector<Model> models;
float effect_time = 0.0f;
bool effect_paused = false;
double last_time = 0.0;

SceneUniforms scene_uniforms{};
std::vector<ModelUniforms> model_uniforms;

void copy4(float dst[4], vec3 v, float w) {
	dst[0] = v.x; dst[1] = v.y; dst[2] = v.z; dst[3] = w;
}

void appendIcosahedron(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices) {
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

	const float uv_top[2] = {0.5f, 0.067f};
	const float uv_left[2] = {0.0f, 0.933f};
	const float uv_right[2] = {1.0f, 0.933f};

	const uint32_t base = uint32_t(vertices.size());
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
				vertices.push_back({a, n, {uv_top[0], uv_top[1]}});
				vertices.push_back({b, n, {uv_left[0], uv_left[1]}});
				vertices.push_back({c, n, {uv_right[0], uv_right[1]}});
			}

	for (uint32_t i = base; i < uint32_t(vertices.size()); ++i) indices.push_back(i - base);
}

void appendPlane(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices) {
	const vec3 up{0.0f, 1.0f, 0.0f};
	vertices.push_back({{-0.5f, 0.0f, -0.5f}, up, {0.0f, 0.0f}});
	vertices.push_back({{-0.5f, 0.0f, 0.5f}, up, {0.0f, 1.0f}});
	vertices.push_back({{0.5f, 0.0f, 0.5f}, up, {1.0f, 1.0f}});
	vertices.push_back({{0.5f, 0.0f, -0.5f}, up, {1.0f, 0.0f}});
	indices.insert(indices.end(), {0, 1, 2, 0, 2, 3});
}

void createScene() {
	Model floor;
	floor.name = "Пол";
	floor.mesh = MeshPlane;
	floor.texture = 3;
	floor.position = {0.0f, -1.2f, 0.0f};
	floor.scale = {14.0f, 1.0f, 14.0f};
	floor.uv_scale = 7.0f;
	floor.shininess = 8.0f;
	floor.specular_color = {0.3f, 0.3f, 0.3f};
	models.push_back(floor);

	Model main;
	main.name = "Икосаэдр в центре";
	main.texture = 0;
	main.spin_speed = 20.0f;
	main.fancy_sampling = false;
	models.push_back(main);

	Model left;
	left.name = "Икосаэдр слева";
	left.texture = 1;
	left.position = {-2.6f, -0.4f, -0.8f};
	left.scale = {0.8f, 0.8f, 0.8f};
	left.spin_speed = -15.0f;
	left.shininess = 16.0f;
	models.push_back(left);

	Model right;
	right.name = "Икосаэдр справа";
	right.texture = 2;
	right.position = {2.6f, -0.4f, -0.8f};
	right.scale = {0.8f, 0.8f, 0.8f};
	right.spin_speed = 30.0f;
	right.shininess = 64.0f;
	models.push_back(right);
}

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
	ImGui::SetNextWindowSize({345, 405}, ImGuiCond_FirstUseEver);
	ImGui::Begin("ЛР4: Карта теней");
	ImGui::SeparatorText("Тень от солнца");
	ImGui::SliderFloat("Ширина области", &shadow_width, 3.0f, 40.0f, "%.1f");
	ImGui::SliderFloat("Сдвиг глубины", &depth_bias, 0.0f, 8.0f, "%.2f");

	if (ImGui::CollapsingHeader("Камера")) {
		ImGui::DragFloat3("Позиция камеры", &camera.position.x, 0.02f);
		ImGui::SliderFloat("Рысканье", &camera.yaw, -180.0f, 180.0f, "%.0f°");
		ImGui::SliderFloat("Тангаж", &camera.pitch, -89.0f, 89.0f, "%.0f°");
		ImGui::SliderFloat("Угол обзора", &camera.fov, 10.0f, 120.0f, "%.0f°");
		ImGui::TextDisabled("WASD/QE — движение, ПКМ + мышь — поворот");
	}

	if (ImGui::CollapsingHeader("Свет")) {
		ImGui::DragFloat3("Направление", &light.direction.x, 0.01f, -1.0f, 1.0f);
		ImGui::ColorEdit3("Цвет света", &light.color.x);
		ImGui::SliderFloat("Интенсивность", &light.intensity, 0.0f, 5.0f);
		ImGui::ColorEdit3("Ambient", &light.ambient_color.x);
		ImGui::SliderFloat("Сила ambient", &light.ambient_intensity, 0.0f, 1.0f);
	}

	ImGui::SeparatorText("Нетривиальное сэмплирование");
	ImGui::Checkbox("Пауза эффекта", &effect_paused);
	ImGui::SameLine();
	ImGui::Text("t = %.1f с", effect_time);

	ImGui::SeparatorText("Модели");
	int remove_index = -1;
	for (size_t i = 0; i < models.size(); ++i) {
		Model& m = models[i];
		ImGui::PushID(int(i));
		if (ImGui::TreeNode("model", "%s", m.name.c_str())) {
			ImGui::Combo("Текстура", &m.texture, texture_names, int(texture_count));
			ImGui::Checkbox("Нетривиальное сэмплирование", &m.fancy_sampling);
			ImGui::DragFloat3("Позиция", &m.position.x, 0.01f);
			ImGui::SliderFloat3("Поворот (°)", &m.rotation.x, -180.0f, 180.0f);
			ImGui::DragFloat3("Масштаб", &m.scale.x, 0.01f, 0.05f, 50.0f);
			ImGui::SliderFloat("Вращение (°/с)", &m.spin_speed, -180.0f, 180.0f);
			ImGui::SliderFloat("Повтор текстуры", &m.uv_scale, 0.25f, 16.0f);
			ImGui::ColorEdit3("Цвет блика", &m.specular_color.x);
			ImGui::SliderFloat("Блеск", &m.shininess, 1.0f, 256.0f, "%.0f",
			                   ImGuiSliderFlags_Logarithmic);
			if (ImGui::Button("Удалить")) remove_index = int(i);
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	if (remove_index >= 0) models.erase(models.begin() + remove_index);

	if (models.size() < max_models && ImGui::Button("Добавить икосаэдр")) {
		Model m;
		m.name = "Икосаэдр #" + std::to_string(models.size());
		m.texture = int(models.size() % texture_count);
		m.position = {0.0f, 0.0f, -2.5f};
		m.scale = {0.6f, 0.6f, 0.6f};
		models.push_back(m);
	}

	ImGui::End();
}

void computeUniforms() {
	const float aspect = float(context.swapchain_extent.width) /
	                     float(context.swapchain_extent.height);
	const mat4 view = math::lookAt(camera.position, camera.position + camera.forward(),
	                               {0.0f, 1.0f, 0.0f});
	const mat4 proj = math::perspective(math::radians(camera.fov), aspect, 0.05f, 200.0f);

	scene_uniforms.view_projection = proj * view;
	copy4(scene_uniforms.camera_position, camera.position, 1.0f);
	const vec3 sun_direction = math::length(light.direction) > 0.0001f
		? math::normalize(light.direction) : vec3{0.0f, -1.0f, 0.0f};
	const vec3 up = std::fabs(sun_direction.y) > 0.99f ? vec3{0, 0, 1} : vec3{0, 1, 0};
	const mat4 light_view = math::lookAt(-sun_direction * 24.0f, {0, 0, 0}, up);
	const float half = shadow_width * 0.5f;
	const mat4 light_projection = math::orthographic(-half, half, -half, half, 0.1f, 60.0f);
	scene_uniforms.light_view_projection = light_projection * light_view;
	copy4(scene_uniforms.light_direction, sun_direction, 0.0f);
	copy4(scene_uniforms.light_color, light.color, light.intensity);
	copy4(scene_uniforms.ambient, light.ambient_color, light.ambient_intensity);

	model_uniforms.resize(models.size());
	for (size_t i = 0; i < models.size(); ++i) {
		const Model& m = models[i];
		const vec3 rot{math::radians(m.rotation.x), math::radians(m.rotation.y),
		               math::radians(m.rotation.z)};
		const mat4 R = math::rotateEuler(rot);
		ModelUniforms& u = model_uniforms[i];
		u.model = math::translate(m.position) * R * math::scale(m.scale);
		u.normal_matrix = R * math::scale({1.0f / m.scale.x, 1.0f / m.scale.y, 1.0f / m.scale.z});
		copy4(u.specular, m.specular_color, m.shininess);
		u.uv_transform[0] = m.uv_scale;
		u.uv_transform[1] = m.uv_scale;
		u.uv_transform[2] = 0.0f;
		u.uv_transform[3] = 0.0f;
	}
}

void drawScene(VkCommandBuffer cmd, VkPipeline draw_pipeline) {
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, draw_pipeline);

	vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout,
	                        0, 1, &scene_set, 0, nullptr);

	const VkDeviceSize vb_offset = 0;
	vkCmdBindVertexBuffers(cmd, 0, 1, &vertex_buffer.buffer, &vb_offset);
	vkCmdBindIndexBuffer(cmd, index_buffer.buffer, 0, VK_INDEX_TYPE_UINT32);

	for (size_t i = 0; i < models.size(); ++i) {
		const Model& m = models[i];

		const uint32_t dynamic_offset = uint32_t(i * model_stride);
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout,
		                        1, 1, &material_sets[m.texture], 1, &dynamic_offset);

		if (draw_pipeline == pipeline) {
			const PushConstants pc = {m.fancy_sampling ? 1u : 0u, effect_time};
			vkCmdPushConstants(cmd, pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0,
			                   sizeof(PushConstants), &pc);
		}

		const Mesh& mesh = meshes[m.mesh];
		vkCmdDrawIndexed(cmd, mesh.index_count, 1, mesh.first_index, mesh.vertex_offset, 0);
	}
}

} // namespace

bool initialize() {
	graphics::loadCyrillicFont();
	createScene();

	std::vector<Vertex> vertices;
	std::vector<uint32_t> indices;

	meshes[MeshIcosahedron] = {uint32_t(indices.size()), 0, int32_t(vertices.size())};
	appendIcosahedron(vertices, indices);
	meshes[MeshIcosahedron].index_count = uint32_t(indices.size()) - meshes[MeshIcosahedron].first_index;

	meshes[MeshPlane] = {uint32_t(indices.size()), 0, int32_t(vertices.size())};
	appendPlane(vertices, indices);
	meshes[MeshPlane].index_count = uint32_t(indices.size()) - meshes[MeshPlane].first_index;

	vertex_buffer = graphics::createGpuBuffer(vertices.data(), vertices.size() * sizeof(Vertex),
	                                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
	index_buffer = graphics::createGpuBuffer(indices.data(), indices.size() * sizeof(uint32_t),
	                                         VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
	if (!vertex_buffer.buffer || !index_buffer.buffer) return false;

	scene_buffer = graphics::createBuffer(sizeof(SceneUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);

	VkPhysicalDeviceProperties props;
	vkGetPhysicalDeviceProperties(context.physical_device, &props);
	const VkDeviceSize align = props.limits.minUniformBufferOffsetAlignment;
	model_stride = (sizeof(ModelUniforms) + align - 1) & ~(align - 1);
	models_buffer = graphics::createBuffer(model_stride * max_models,
	                                       VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
	if (!scene_buffer.buffer || !models_buffer.buffer) return false;

	for (uint32_t i = 0; i < texture_count; ++i) {
		if (!graphics::loadTexture(texture_files[i], textures[i])) return false;
	}

	const VkSamplerCreateInfo sampler_info = {
		.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter = VK_FILTER_LINEAR,
		.minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
		.maxLod = 0.0f,
	};
	if (vkCreateSampler(context.device, &sampler_info, nullptr, &sampler) != VK_SUCCESS) {
		std::cerr << "Failed to create sampler\n";
		return false;
	}

	if (!shadows::create(shadow_map)) return false;
	const VkDescriptorSetLayoutBinding scene_bindings[] = {
		{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
		{1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
	};
	const VkDescriptorSetLayoutCreateInfo scene_layout_info = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = 2,
		.pBindings = scene_bindings,
	};

	const VkDescriptorSetLayoutBinding material_bindings[] = {
		{
			.binding = 0,
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
		},
		{
			.binding = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		},
	};
	const VkDescriptorSetLayoutCreateInfo material_layout_info = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = 2,
		.pBindings = material_bindings,
	};

	if (vkCreateDescriptorSetLayout(context.device, &scene_layout_info, nullptr,
	                                &scene_set_layout) != VK_SUCCESS ||
	    vkCreateDescriptorSetLayout(context.device, &material_layout_info, nullptr,
	                                &material_set_layout) != VK_SUCCESS) {
		std::cerr << "Failed to create descriptor set layouts\n";
		return false;
	}

	const VkDescriptorPoolSize pool_sizes[] = {
		{.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .descriptorCount = 1},
		{.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .descriptorCount = texture_count},
		{.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = texture_count + 1},
	};
	const VkDescriptorPoolCreateInfo pool_info = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.maxSets = 1 + texture_count,
		.poolSizeCount = 3,
		.pPoolSizes = pool_sizes,
	};
	if (vkCreateDescriptorPool(context.device, &pool_info, nullptr, &descriptor_pool) != VK_SUCCESS) {
		std::cerr << "Failed to create descriptor pool\n";
		return false;
	}

	const VkDescriptorSetAllocateInfo scene_alloc = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = descriptor_pool,
		.descriptorSetCount = 1,
		.pSetLayouts = &scene_set_layout,
	};
	if (vkAllocateDescriptorSets(context.device, &scene_alloc, &scene_set) != VK_SUCCESS) return false;

	VkDescriptorSetLayout material_layouts[texture_count];
	std::fill(std::begin(material_layouts), std::end(material_layouts), material_set_layout);
	const VkDescriptorSetAllocateInfo material_alloc = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = descriptor_pool,
		.descriptorSetCount = texture_count,
		.pSetLayouts = material_layouts,
	};
	if (vkAllocateDescriptorSets(context.device, &material_alloc, material_sets) != VK_SUCCESS) return false;

	const VkDescriptorBufferInfo scene_info = {
		.buffer = scene_buffer.buffer, .offset = 0, .range = sizeof(SceneUniforms),
	};
	const VkDescriptorBufferInfo models_info = {
		.buffer = models_buffer.buffer, .offset = 0, .range = sizeof(ModelUniforms),
	};

	std::vector<VkDescriptorImageInfo> image_infos(texture_count);
	std::vector<VkWriteDescriptorSet> writes;

	writes.push_back({
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.dstSet = scene_set,
		.dstBinding = 0,
		.descriptorCount = 1,
		.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.pBufferInfo = &scene_info,
	});

	const VkDescriptorImageInfo shadow_info{
		.sampler = shadow_map.sampler,
		.imageView = shadow_map.depth.view,
		.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
	};
	writes.push_back({
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.dstSet = scene_set,
		.dstBinding = 1,
		.descriptorCount = 1,
		.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
		.pImageInfo = &shadow_info,
	});

	for (uint32_t i = 0; i < texture_count; ++i) {
		image_infos[i] = {
			.sampler = sampler,
			.imageView = textures[i].view,
			.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		};
		writes.push_back({
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = material_sets[i],
			.dstBinding = 0,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
			.pBufferInfo = &models_info,
		});
		writes.push_back({
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = material_sets[i],
			.dstBinding = 1,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.pImageInfo = &image_infos[i],
		});
	}
	vkUpdateDescriptorSets(context.device, uint32_t(writes.size()), writes.data(), 0, nullptr);

	const VkDescriptorSetLayout set_layouts[] = {scene_set_layout, material_set_layout};
	const VkPushConstantRange push_range = {
		.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		.offset = 0,
		.size = sizeof(PushConstants),
	};
	const VkPipelineLayoutCreateInfo layout_info = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount = 2,
		.pSetLayouts = set_layouts,
		.pushConstantRangeCount = 1,
		.pPushConstantRanges = &push_range,
	};
	if (vkCreatePipelineLayout(context.device, &layout_info, nullptr, &pipeline_layout) != VK_SUCCESS) {
		std::cerr << "Failed to create pipeline layout\n";
		return false;
	}

	graphics::PipelineDescription desc{
		.vertex_shader_path = "shaders/lab4.vert.spv",
		.fragment_shader_path = "shaders/lab4.frag.spv",
		.vertex_bindings = {
			{.binding = 0, .stride = sizeof(Vertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX},
		},
		.vertex_attributes = {
			{.location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,
			 .offset = offsetof(Vertex, position)},
			{.location = 1, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT,
			 .offset = offsetof(Vertex, normal)},
			{.location = 2, .binding = 0, .format = VK_FORMAT_R32G32_SFLOAT,
			 .offset = offsetof(Vertex, uv)},
		},
		.layout = pipeline_layout,
	};
	pipeline = graphics::createGraphicsPipeline(desc);
	if (!pipeline) return false;

	const graphics::PipelineDescription shadow_desc{
		.vertex_shader_path = "shaders/shadow.vert.spv",
		.fragment_shader_path = nullptr,
		.vertex_bindings = desc.vertex_bindings,
		.vertex_attributes = {desc.vertex_attributes.front()},
		.cull_mode = VK_CULL_MODE_NONE,
		.shadow_depth_format = shadow_map.format,
		.layout = pipeline_layout,
	};
	shadow_pipeline = graphics::createGraphicsPipeline(shadow_desc);
	return shadow_pipeline != VK_NULL_HANDLE;
}

void shutdown() {
	vkQueueWaitIdle(context.graphics_queue);

	vkDestroyPipeline(context.device, shadow_pipeline, nullptr);
	vkDestroyPipeline(context.device, pipeline, nullptr);
	vkDestroyPipelineLayout(context.device, pipeline_layout, nullptr);
	vkDestroyDescriptorPool(context.device, descriptor_pool, nullptr);
	vkDestroyDescriptorSetLayout(context.device, material_set_layout, nullptr);
	vkDestroyDescriptorSetLayout(context.device, scene_set_layout, nullptr);
	shadows::destroy(shadow_map);
	vkDestroySampler(context.device, sampler, nullptr);
	for (graphics::Texture& t : textures) graphics::destroyTexture(t);

	graphics::destroyBuffer(models_buffer);
	graphics::destroyBuffer(scene_buffer);
	graphics::destroyBuffer(index_buffer);
	graphics::destroyBuffer(vertex_buffer);
}

void update(double time) {
	const float dt = float(time - last_time);
	last_time = time;

	drawInterface();
	controlCamera(dt);

	if (!effect_paused) effect_time += dt;

	for (Model& m : models) {
		m.rotation.y += m.spin_speed * dt;
		if (m.rotation.y > 180.0f) m.rotation.y -= 360.0f;
		if (m.rotation.y < -180.0f) m.rotation.y += 360.0f;
	}

	computeUniforms();
}

void render(const graphics::internal::FrameData& fd) {
	VkCommandBuffer cmd = fd.command_buffer;
	if (cmd == VK_NULL_HANDLE) return;

	graphics::uploadToBuffer(scene_buffer, &scene_uniforms, sizeof(SceneUniforms));
	for (size_t i = 0; i < model_uniforms.size(); ++i) {
		std::memcpy(static_cast<char*>(models_buffer.mapped) + i * model_stride,
		            &model_uniforms[i], sizeof(ModelUniforms));
	}
	vmaFlushAllocation(context.allocator, models_buffer.allocation, 0, VK_WHOLE_SIZE);

	vkResetCommandBuffer(cmd, 0);
	const VkCommandBufferBeginInfo begin_info = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};
	vkBeginCommandBuffer(cmd, &begin_info);

	shadows::beginPass(cmd, shadow_map, depth_bias);
	drawScene(cmd, shadow_pipeline);
	shadows::endPass(cmd, shadow_map);

	VkClearValue clear_values[2];
	clear_values[0].color = {{0.05f, 0.06f, 0.09f, 1.0f}};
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

	drawScene(cmd, pipeline);

	vkCmdEndRenderPass(cmd);
	vkEndCommandBuffer(cmd);
}

} // namespace application
