#version 450
//

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;

layout(set = 0, binding = 0, std140) uniform SceneUniforms {
	mat4 view_projection;
	mat4 light_view_projection;  // P · V
	vec4 camera_position;
	vec4 light_direction;
	vec4 light_color;
	vec4 ambient;
} scene;

layout(set = 1, binding = 0, std140) uniform ModelUniforms {
	mat4 model;
	mat4 normal_matrix;
	vec4 specular;
	vec4 uv_transform;
} object;

layout(location = 0) out vec3 out_world_position;
layout(location = 1) out vec3 out_world_normal;
layout(location = 2) out vec2 out_uv;

layout(location = 3) out vec4 out_light_position;

void main() {
	vec4 world = object.model * vec4(in_position, 1.0);
	out_world_position = world.xyz;
	out_light_position = scene.light_view_projection * world;
	out_world_normal = (object.normal_matrix * vec4(in_normal, 0.0)).xyz;

	out_uv = in_uv * object.uv_transform.xy + object.uv_transform.zw;

	gl_Position = scene.view_projection * world;
}
