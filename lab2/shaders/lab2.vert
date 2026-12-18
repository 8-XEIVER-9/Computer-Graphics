#version 450
//

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;

layout(set = 0, binding = 0, std140) uniform Uniforms {
	mat4 model;
	mat4 view_projection;
	mat4 normal_matrix;
	vec4 camera_position;
	vec4 light_direction;
	vec4 light_color;
	vec4 ambient;
	vec4 albedo;
	vec4 specular;
} u;

layout(location = 0) out vec3 out_world_position;
layout(location = 1) out vec3 out_world_normal;

void main() {
	vec4 world = u.model * vec4(in_position, 1.0);
	out_world_position = world.xyz;

	out_world_normal = (u.normal_matrix * vec4(in_normal, 0.0)).xyz;

	gl_Position = u.view_projection * world;
}
