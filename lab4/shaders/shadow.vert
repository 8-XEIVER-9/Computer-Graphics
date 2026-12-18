#version 450

layout(location = 0) in vec3 in_position;
layout(set = 0, binding = 0, std140) uniform SceneUniforms {
	mat4 view_projection;
	mat4 light_view_projection;
} scene;
layout(set = 1, binding = 0, std140) uniform ModelUniforms {
	mat4 model;
} object;

void main() {
	gl_Position = scene.light_view_projection * object.model * vec4(in_position, 1.0);
}
