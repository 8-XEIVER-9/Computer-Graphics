#version 450
//

layout(location = 0) in vec3 in_world_position;
layout(location = 1) in vec3 in_world_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec4 in_light_position;
layout(set = 0, binding = 1) uniform sampler2DShadow shadow_map;

layout(set = 0, binding = 0, std140) uniform SceneUniforms {
	mat4 view_projection;
	mat4 light_view_projection;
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

layout(set = 1, binding = 1) uniform sampler2D albedo_texture;

layout(push_constant) uniform PushConstants {
	uint effect;
	float time;
} pc;

layout(location = 0) out vec4 out_color;

vec2 rotate2d(vec2 v, float a) {
	float c = cos(a), s = sin(a);
	return vec2(c * v.x - s * v.y, s * v.x + c * v.y);
}

vec3 animatedSample(vec2 uv, float t) {
	vec2 wave = 0.03 * vec2(sin(uv.y * 25.0 + t * 3.0), cos(uv.x * 25.0 + t * 2.0));

	vec2 uv_a = uv + vec2(t * 0.15, t * 0.05) + wave;

	vec2 uv_b = rotate2d(uv - 0.5, t * 0.6) * (1.5 + 0.5 * sin(t)) + 0.5;

	vec3 a = texture(albedo_texture, uv_a).rgb;
	vec3 b = texture(albedo_texture, uv_b).rgb;

	vec3 mixed = mix(a, b, 0.5 + 0.5 * sin(t * 0.8));

	vec3 rainbow = 0.5 + 0.5 * cos(t + uv.xyx * 3.0 + vec3(0.0, 2.094, 4.188));

	return mixed * mix(vec3(1.0), rainbow, 0.6);
}

float sunVisibility(vec4 light_position) {
	vec3 projected = light_position.xyz / light_position.w;
	vec2 uv = projected.xy * 0.5 + 0.5;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))) ||
	    projected.z < 0.0 || projected.z >= 1.0)
		return 1.0;
	return texture(shadow_map, vec3(uv, projected.z));
}

void main() {
	vec3 albedo = (pc.effect == 1u) ? animatedSample(in_uv, pc.time)
	                                : texture(albedo_texture, in_uv).rgb;

	vec3 N = normalize(in_world_normal);
	vec3 V = normalize(scene.camera_position.xyz - in_world_position);
	vec3 L = normalize(-scene.light_direction.xyz);
	vec3 H = normalize(L + V);
	vec3 radiance = scene.light_color.rgb * scene.light_color.w;

	float n_dot_l = max(dot(N, L), 0.0);
	float spec = (n_dot_l > 0.0) ? pow(max(dot(N, H), 0.0), object.specular.w) : 0.0;

	float visibility = sunVisibility(in_light_position);
	vec3 ambient = albedo * scene.ambient.rgb * scene.ambient.w;
	vec3 direct = (albedo * n_dot_l + object.specular.rgb * spec) * radiance;
	vec3 color = ambient + visibility * direct;

	out_color = vec4(color, 1.0);
}
