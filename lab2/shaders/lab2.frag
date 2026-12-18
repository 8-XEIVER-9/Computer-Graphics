#version 450
//

layout(location = 0) in vec3 in_world_position;
layout(location = 1) in vec3 in_world_normal;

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

layout(location = 0) out vec4 out_color;

void main() {

	vec3 N = normalize(in_world_normal);

	vec3 V = normalize(u.camera_position.xyz - in_world_position);

	vec3 L = normalize(-u.light_direction.xyz);

	vec3 H = normalize(L + V);

	vec3 radiance = u.light_color.rgb * u.light_color.w;

	float n_dot_l = max(dot(N, L), 0.0);
	vec3 diffuse = u.albedo.rgb * n_dot_l * radiance;

	float shininess = u.specular.w;
	float spec = (n_dot_l > 0.0) ? pow(max(dot(N, H), 0.0), shininess) : 0.0;
	vec3 specular = u.specular.rgb * spec * radiance;

	// --- Ambient ---
	vec3 ambient = u.albedo.rgb * u.ambient.rgb * u.ambient.w;

	out_color = vec4(ambient + diffuse + specular, 1.0);
}
